#pragma once

#include "funkmelder/air_rx_queue.hpp"
#include "funkmelder/config.hpp"
#include "funkmelder/ports.hpp"
#include "funkmelder/protocol.hpp"

#include <Arduino.h>
#include <ETH.h>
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
      esp_wifi_set_promiscuous(true);
      esp_wifi_set_channel(channel_, WIFI_SECOND_CHAN_NONE);
    }
    // Arduino-ESP32 2.x ESP-NOW recv callbacks carry no RSSI. Promiscuous MGMT
    // frames include rx_ctrl.rssi for the same ESP-NOW action packets.
    wifi_promiscuous_filter_t filter{};
    filter.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT;
    esp_wifi_set_promiscuous_filter(&filter);
    esp_wifi_set_promiscuous_rx_cb(&GatewayRadio::onPromiscuous);
    esp_wifi_set_promiscuous(true);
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
  static void onPromiscuous(void* buf, wifi_promiscuous_pkt_type_t type) {
    if (instance_ == nullptr || buf == nullptr || type == WIFI_PKT_MISC) {
      return;
    }
    const auto* packet = static_cast<const wifi_promiscuous_pkt_t*>(buf);
    if (packet->rx_ctrl.sig_len < 16) {
      return;
    }
    // 802.11 header: addr2 (transmitter) starts at byte 10.
    const uint8_t* source = packet->payload + 10;
    portENTER_CRITICAL(&instance_->mux_);
    std::memcpy(instance_->rssi_mac_[instance_->rssi_slot_], source, 6);
    instance_->rssi_dbm_[instance_->rssi_slot_] = packet->rx_ctrl.rssi;
    instance_->rssi_slot_ = static_cast<uint8_t>((instance_->rssi_slot_ + 1) % kRssiSlots);
    portEXIT_CRITICAL(&instance_->mux_);
  }

  int8_t lookupRssi(const uint8_t* mac) const {
    if (mac == nullptr) {
      return 0;
    }
    for (uint8_t i = 0; i < kRssiSlots; ++i) {
      if (std::memcmp(rssi_mac_[i], mac, 6) == 0) {
        return rssi_dbm_[i];
      }
    }
    return rssi_dbm_[static_cast<uint8_t>((rssi_slot_ + kRssiSlots - 1) % kRssiSlots)];
  }

  static void onReceive(const uint8_t* mac, const uint8_t* data, int len) {
    if (instance_ == nullptr || mac == nullptr || data == nullptr || len <= 0 ||
        static_cast<std::size_t>(len) > kAirCapacity) {
      return;
    }
    portENTER_CRITICAL(&instance_->mux_);
    const int8_t seen = instance_->lookupRssi(mac);
    instance_->rx_.push(mac, data, static_cast<std::size_t>(len), seen);
    portEXIT_CRITICAL(&instance_->mux_);
  }

  static void onSend(const uint8_t* mac, esp_now_send_status_t status) {
    if (instance_ == nullptr || mac == nullptr) {
      return;
    }
    portENTER_CRITICAL(&instance_->mux_);
    const uint8_t next = static_cast<uint8_t>((instance_->tx_head_ + 1) % kTxStatusSlots);
    if (next != instance_->tx_tail_) {
      std::memcpy(instance_->tx_queue_[instance_->tx_head_].dest.bytes, mac, 6);
      instance_->tx_queue_[instance_->tx_head_].ok = status == ESP_NOW_SEND_SUCCESS;
      instance_->tx_head_ = next;
    }
    portEXIT_CRITICAL(&instance_->mux_);
  }

  static constexpr uint8_t kRssiSlots = 8;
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
  uint8_t rssi_mac_[kRssiSlots][6]{};
  int8_t rssi_dbm_[kRssiSlots]{};
  uint8_t rssi_slot_ = 0;
};

// Brings up LAN8720 on the WT32-ETH01. Returns false when the link stays down.
bool startEthernet(uint8_t& espnow_channel, const GatewayConfig& config);

}  // namespace funkmelder
