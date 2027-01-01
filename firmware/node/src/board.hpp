#pragma once

#include "funkmelder/config.hpp"
#include "funkmelder/node_application.hpp"
#include "funkmelder/ports.hpp"
#include "funkmelder/protocol.hpp"

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <LittleFS.h>

#include <cstdio>
#include <cstring>

#include "funkmelder/node_air_log.hpp"

extern "C" {
#include <espnow.h>
#include <gpio.h>
#include <user_interface.h>
}

namespace funkmelder {

class CompensatingClock : public IClock {
public:
  uint32_t millis() const override { return ::millis() + extra_; }
  void noteSleep(uint32_t requested_ms, uint32_t before_ms, uint32_t after_ms) {
    const uint32_t delta = after_ms - before_ms;
    if (delta + 2 < requested_ms) {
      extra_ += requested_ms - delta;
    }
  }

private:
  uint32_t extra_ = 0;
};

class GpioSampler : public IInputSampler {
public:
  void begin() {
    for (int gpio : kContactGpios) {
      pinMode(gpio, INPUT);
    }
  }
  void read(bool level_high[kMaxChannels]) override {
    for (uint8_t i = 0; i < kMaxChannels; ++i) {
      // Light-sleep GPIO wakeup can leave the pad in a state where the next
      // read stays low. Re-assert INPUT before every sample.
      pinMode(kContactGpios[i], INPUT);
      level_high[i] = digitalRead(kContactGpios[i]) == HIGH;
    }
  }
};

class EspVcc : public ISupplyMonitor {
public:
  uint16_t millivolts() const override { return static_cast<uint16_t>(ESP.getVcc()); }
};

class EspPower final : public IPowerManager {
public:
  explicit EspPower(CompensatingClock& clock) : clock_(clock) {}

  void lightSleep(uint32_t duration_ms, int wakeup_gpio, bool wakeup_level_high) override {
    if (duration_ms < kMinSleepMs) {
      return;
    }
    if (duration_ms > 268000) {
      duration_ms = 268000;
    }
    WiFi.mode(WIFI_OFF);
    wifi_set_opmode_current(NULL_MODE);
    wifi_fpm_set_sleep_type(LIGHT_SLEEP_T);
    const bool armed_gpio = wakeup_gpio >= 0 && wakeup_gpio <= 15;
    if (armed_gpio) {
      pinMode(wakeup_gpio, INPUT);
      const bool high = digitalRead(wakeup_gpio) == HIGH;
      const bool already = high == wakeup_level_high;
      if (!already) {
        gpio_pin_wakeup_enable(GPIO_ID_PIN(wakeup_gpio),
                               wakeup_level_high ? GPIO_PIN_INTR_HILEVEL : GPIO_PIN_INTR_LOLEVEL);
      }
    }
    const uint32_t before = ::millis();
    wifi_fpm_open();
    wifi_fpm_do_sleep(duration_ms * 1000UL);
    delay(duration_ms + 1);
    wifi_fpm_close();
    if (armed_gpio) {
      gpio_pin_wakeup_disable();
      pinMode(wakeup_gpio, INPUT);
    }
    clock_.noteSleep(duration_ms, before, ::millis());
  }

private:
  CompensatingClock& clock_;
};

class EspNowLink final : public IRadioLink {
public:
  bool start(uint8_t wifi_channel, bool listen) override {
    channel_ = wifi_channel;
    WiFi.persistent(false);
    if (WiFi.getMode() != WIFI_STA) {
      WiFi.mode(WIFI_STA);
      WiFi.disconnect();
    }
    WiFi.setSleepMode(WIFI_NONE_SLEEP);
    wifi_set_channel(channel_);
    if (!ready_) {
      if (esp_now_init() != 0) {
        return false;
      }
      ready_ = true;
      esp_now_register_recv_cb(&EspNowLink::onReceive);
      esp_now_register_send_cb(&EspNowLink::onSend);
    }
    wifi_set_channel(channel_);
    listening_ = listen;
    // CONTROLLER + SLAVE peer matches the ESP8266 NONOS pairing that worked in v0.1.2.
    esp_now_set_self_role(listen ? ESP_NOW_ROLE_COMBO : ESP_NOW_ROLE_CONTROLLER);
    instance_ = this;
    return true;
  }

  void stop() override {
    if (ready_) {
      esp_now_deinit();
      ready_ = false;
      rx_head_ = 0;
      rx_tail_ = 0;
    }
    send_done_ = true;
    WiFi.mode(WIFI_OFF);
  }

  bool send(const MacAddress& dest, const uint8_t* data, std::size_t length) override {
    if (!ready_ || data == nullptr || length == 0 || length > 250) {
      NODE_AIR_LOG("send skip ready=%d len=%u", ready_ ? 1 : 0, static_cast<unsigned>(length));
      return false;
    }
    uint8_t mac[6];
    std::memcpy(mac, dest.bytes, 6);
    const bool broadcast = dest.bytes[0] == 0xFF && dest.bytes[1] == 0xFF &&
                           dest.bytes[2] == 0xFF && dest.bytes[3] == 0xFF &&
                           dest.bytes[4] == 0xFF && dest.bytes[5] == 0xFF;
    wifi_set_channel(channel_);
    if (!refreshPeer(mac)) {
      NODE_AIR_LOG("send %s peer add fail ch=%u", broadcast ? "bcast" : "ucast", channel_);
      return false;
    }
    send_ok_ = false;
    send_done_ = false;
    last_cb_status_ = 0xFF;
    const int rc = esp_now_send(mac, const_cast<uint8_t*>(data), static_cast<int>(length));
    if (rc != 0) {
      send_done_ = true;
      NODE_AIR_LOG("send %s esp_now_send rc=%d ch=%u role=%s", broadcast ? "bcast" : "ucast", rc,
                   channel_, listening_ ? "combo" : "ctl");
      return false;
    }
    const uint32_t started = ::millis();
    while (!send_done_ && static_cast<uint32_t>(::millis() - started) < 80) {
      delay(1);
    }
    const bool ok = send_done_ && send_ok_;
    NODE_AIR_LOG("send %s cb=%s st=%u ch=%u role=%s", broadcast ? "bcast" : "ucast",
                 send_done_ ? (send_ok_ ? "ok" : "fail") : "timeout", last_cb_status_, channel_,
                 listening_ ? "combo" : "ctl");
    return ok;
  }

  bool receive(uint8_t* buffer, std::size_t capacity, std::size_t* out_length, MacAddress* from,
               int8_t* rssi) override {
    if (buffer == nullptr || out_length == nullptr) {
      return false;
    }
    noInterrupts();
    if (rx_tail_ == rx_head_) {
      interrupts();
      return false;
    }
    const uint8_t slot = rx_tail_;
    const uint8_t length = rx_len_[slot];
    if (length > capacity) {
      rx_tail_ = static_cast<uint8_t>((rx_tail_ + 1) % kRxSlots);
      interrupts();
      return false;
    }
    std::memcpy(buffer, rx_slot_[slot], length);
    if (from != nullptr) {
      std::memcpy(from->bytes, rx_mac_[slot], 6);
    }
    rx_tail_ = static_cast<uint8_t>((rx_tail_ + 1) % kRxSlots);
    interrupts();
    *out_length = length;
    if (rssi != nullptr) {
      *rssi = 0;
    }
    return true;
  }

private:
  bool refreshPeer(uint8_t* mac) {
    if (esp_now_is_peer_exist(mac)) {
      esp_now_del_peer(mac);
    }
    return esp_now_add_peer(mac, ESP_NOW_ROLE_SLAVE, channel_, nullptr, 0) == 0;
  }

  static void onReceive(uint8_t* mac, uint8_t* data, uint8_t len) {
    if (instance_ == nullptr || mac == nullptr || data == nullptr || len > kAirCapacity) {
      return;
    }
    noInterrupts();
    const uint8_t slot = instance_->rx_head_;
    const uint8_t next = static_cast<uint8_t>((slot + 1) % kRxSlots);
    if (next != instance_->rx_tail_) {
      std::memcpy(instance_->rx_mac_[slot], mac, 6);
      std::memcpy(instance_->rx_slot_[slot], data, len);
      instance_->rx_len_[slot] = len;
      instance_->rx_head_ = next;
    }
    interrupts();
  }

  static void onSend(uint8_t*, uint8_t status) {
    if (instance_ == nullptr) {
      return;
    }
    instance_->last_cb_status_ = status;
    instance_->send_ok_ = status == 0;
    instance_->send_done_ = true;
  }

  static constexpr uint8_t kRxSlots = 4;
  static EspNowLink* instance_;
  uint8_t channel_ = kDefaultWifiChannel;
  bool ready_ = false;
  bool listening_ = true;
  volatile uint8_t rx_head_ = 0;
  volatile uint8_t rx_tail_ = 0;
  volatile uint8_t rx_len_[kRxSlots]{};
  volatile bool send_done_ = true;
  volatile bool send_ok_ = false;
  volatile uint8_t last_cb_status_ = 0xFF;
  uint8_t rx_slot_[kRxSlots][kAirCapacity]{};
  uint8_t rx_mac_[kRxSlots][6]{};
};

class NodeStore final : public IConfigStore {
public:
  bool begin() {
    if (!LittleFS.begin()) {
      LittleFS.format();
      return LittleFS.begin();
    }
    return true;
  }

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
    file.write(data, length);
    file.close();
    return true;
  }
};

}  // namespace funkmelder
