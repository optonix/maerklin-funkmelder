#pragma once

#include "funkmelder/air_rx_queue.hpp"
#include "funkmelder/config.hpp"
#include "funkmelder/mac.hpp"
#include "funkmelder/ports.hpp"
#include "funkmelder/protocol.hpp"

#include <Arduino.h>
#if !defined(FUNKMELDER_GATEWAY_WIFI)
#include <SPI.h>
#include <ETH.h>
#endif
#include <LittleFS.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_now.h>
#include <esp_wifi.h>

#include <cstdio>
#include <cstring>

namespace funkmelder {

class ArduinoClock : public IClock {
public:
  uint32_t millis() const override { return ::millis(); }
};

class GatewayStore final : public IConfigStore {
public:
  bool begin() { return LittleFS.begin(true); }

  bool loadText(const char* path, char* buffer, std::size_t cap) {
    if (!LittleFS.exists(path)) {
      return false;
    }
    File file = LittleFS.open(path, "r");
    if (!file) {
      return false;
    }
    const std::size_t n = file.read(reinterpret_cast<uint8_t*>(buffer), cap - 1);
    buffer[n] = '\0';
    file.close();
    return true;
  }

  bool saveText(const char* path, const char* text) {
    File file = LittleFS.open(path, "w");
    if (!file) {
      return false;
    }
    file.print(text);
    file.close();
    return true;
  }

  bool loadBlob(const char* key, uint8_t* buffer, std::size_t capacity,
                std::size_t* out_length) override {
    char path[32];
    std::snprintf(path, sizeof(path), "/%s", key);
    if (!LittleFS.exists(path)) {
      return false;
    }
    File file = LittleFS.open(path, "r");
    if (!file) {
      return false;
    }
    *out_length = file.read(buffer, capacity);
    file.close();
    return true;
  }

  bool saveBlob(const char* key, const uint8_t* data, std::size_t length) override {
    char path[32];
    std::snprintf(path, sizeof(path), "/%s", key);
    File file = LittleFS.open(path, "w");
    if (!file) {
      return false;
    }
    const std::size_t wrote = file.write(data, length);
    file.close();
    return wrote == length;
  }
};

class EthUdp final : public IDatagramPort {
public:
  bool begin(uint16_t port) { return udp_.begin(port) == 1; }

  bool sendTo(uint32_t ipv4, uint16_t port, const uint8_t* data, std::size_t length) override {
    IPAddress ip(ipv4);
    if (!udp_.beginPacket(ip, port)) {
      return false;
    }
    udp_.write(data, length);
    return udp_.endPacket() == 1;
  }

  int recvFrom(uint8_t* buffer, std::size_t capacity, uint32_t* ipv4, uint16_t* port) override {
    const int packet = udp_.parsePacket();
    if (packet <= 0) {
      return 0;
    }
    const int n = udp_.read(buffer, capacity);
    if (n <= 0) {
      return 0;
    }
    *ipv4 = udp_.remoteIP();
    *port = udp_.remotePort();
    return n;
  }

private:
  WiFiUDP udp_;
};

class GatewayRadio final : public IRadioLink {
public:
  struct SendStatus {
    MacAddress dest{};
    bool ok = false;
  };
  // lock_channel is for the Ethernet build, which has no STA. On WiFi the
  // radio must stay on the router channel, so peers use channel 0.
  bool begin(uint8_t channel, bool lock_channel) {
    channel_ = channel;
    lock_channel_ = lock_channel;
    if (esp_now_init() != ESP_OK) {
      return false;
    }
    if (lock_channel_) {
      esp_wifi_set_channel(channel_, WIFI_SECOND_CHAN_NONE);
    }
    // Promiscuous mode stays off so the MAC layer ACKs ESP-NOW unicasts.
    // Per-packet RSSI comes from esp_now_recv_info_t::rx_ctrl (Arduino-ESP32 3.x).
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_ps(WIFI_PS_NONE);
    WiFi.setSleep(false);
    esp_now_register_recv_cb(&GatewayRadio::onReceive);
    esp_now_register_send_cb(&GatewayRadio::onSend);
    instance_ = this;
    ready_ = true;
    return true;
  }

  bool popSendStatus(SendStatus& out) {
    portENTER_CRITICAL(&mux_);
    if (tx_tail_ == tx_head_) {
      portEXIT_CRITICAL(&mux_);
      return false;
    }
    out = tx_queue_[tx_tail_];
    tx_tail_ = static_cast<uint8_t>((tx_tail_ + 1) % kTxStatusSlots);
    portEXIT_CRITICAL(&mux_);
    return true;
  }

  uint32_t rxOverflowCount() const { return rx_.overflowCount(); }

  void followChannel(uint8_t channel) { channel_ = channel; }

  bool start(uint8_t wifi_channel, bool) override {
    channel_ = wifi_channel;
    return ready_ || begin(wifi_channel, true);
  }

  void stop() override {}

  bool send(const MacAddress& dest, const uint8_t* data, std::size_t length) override {
    if (!ready_ || data == nullptr) {
      return false;
    }
    esp_now_peer_info_t peer{};
    std::memcpy(peer.peer_addr, dest.bytes, 6);
    peer.channel = lock_channel_ ? channel_ : 0;
    peer.ifidx = WIFI_IF_STA;
    peer.encrypt = false;
    if (!esp_now_is_peer_exist(dest.bytes)) {
      if (esp_now_add_peer(&peer) != ESP_OK) {
        return false;
      }
    }
    return esp_now_send(dest.bytes, data, length) == ESP_OK;
  }

  bool receive(uint8_t* buffer, std::size_t capacity, std::size_t* out_length, MacAddress* from,
               int8_t* rssi) override {
    portENTER_CRITICAL(&mux_);
    const bool ok = rx_.pop(buffer, capacity, out_length, from, rssi);
    portEXIT_CRITICAL(&mux_);
    return ok;
  }

  uint8_t channel() const { return channel_; }

private:
  static void onReceive(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
    if (instance_ == nullptr || info == nullptr || info->src_addr == nullptr || data == nullptr ||
        len <= 0 || static_cast<std::size_t>(len) > kAirCapacity) {
      return;
    }
    int8_t rx_rssi = 0;
    if (info->rx_ctrl != nullptr) {
      rx_rssi = info->rx_ctrl->rssi;
    }
    portENTER_CRITICAL(&instance_->mux_);
    instance_->rx_.push(info->src_addr, data, static_cast<std::size_t>(len), rx_rssi);
    portEXIT_CRITICAL(&instance_->mux_);
  }

  static void onSend(const esp_now_send_info_t* tx_info, esp_now_send_status_t status) {
    if (instance_ == nullptr || tx_info == nullptr || tx_info->des_addr == nullptr) {
      return;
    }
    portENTER_CRITICAL(&instance_->mux_);
    const uint8_t next = static_cast<uint8_t>((instance_->tx_head_ + 1) % kTxStatusSlots);
    if (next != instance_->tx_tail_) {
      std::memcpy(instance_->tx_queue_[instance_->tx_head_].dest.bytes, tx_info->des_addr, 6);
      instance_->tx_queue_[instance_->tx_head_].ok = status == ESP_NOW_SEND_SUCCESS;
      instance_->tx_head_ = next;
    }
    portEXIT_CRITICAL(&instance_->mux_);
  }

  static constexpr uint8_t kTxStatusSlots = 8;
  static GatewayRadio* instance_;
  portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  uint8_t channel_ = kDefaultWifiChannel;
  bool lock_channel_ = true;
  bool ready_ = false;
  AirRxQueue rx_{};
  uint8_t tx_head_ = 0;
  uint8_t tx_tail_ = 0;
  SendStatus tx_queue_[kTxStatusSlots]{};
};

// Brings up LAN8720 on the WT32-ETH01. Returns false when the link stays down.
bool startEthernet(uint8_t& espnow_channel, const GatewayConfig& config);

// One-line radio identity for diagnosing ESP-NOW MAC / mode issues at boot.
void logRadioBootState(const MacAddress& beacon_mac, uint8_t channel);

}  // namespace funkmelder