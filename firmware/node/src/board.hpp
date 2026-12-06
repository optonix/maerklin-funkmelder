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
    if (wakeup_gpio >= 0 && wakeup_gpio <= 15) {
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
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    wifi_set_channel(channel_);
    if (!ready_) {
      if (esp_now_init() != 0) {
        return false;
      }
      ready_ = true;
    }
    esp_now_set_self_role(listen ? ESP_NOW_ROLE_COMBO : ESP_NOW_ROLE_CONTROLLER);
    esp_now_register_recv_cb(&EspNowLink::onReceive);
    instance_ = this;
    return true;
  }

  void stop() override {
    if (ready_) {
      esp_now_deinit();
      ready_ = false;
    }
    WiFi.mode(WIFI_OFF);
  }

  bool send(const MacAddress& dest, const uint8_t* data, std::size_t length) override {
    if (!ready_ || data == nullptr || length == 0 || length > 250) {
      return false;
    }
    uint8_t mac[6];
    std::memcpy(mac, dest.bytes, 6);
    esp_now_del_peer(mac);
    if (esp_now_add_peer(mac, ESP_NOW_ROLE_SLAVE, channel_, nullptr, 0) != 0) {
      return false;
    }
    return esp_now_send(mac, const_cast<uint8_t*>(data), static_cast<uint8_t>(length)) == 0;
  }

  bool receive(uint8_t* buffer, std::size_t capacity, std::size_t* out_length, MacAddress* from,
               int8_t* rssi) override {
    if (buffer == nullptr || out_length == nullptr || !pending_) {
      return false;
    }
    noInterrupts();
    const uint8_t length = pending_len_;
    if (length > capacity) {
      interrupts();
      return false;
    }
    std::memcpy(buffer, rx_frame_, length);
    if (from != nullptr) {
      std::memcpy(from->bytes, pending_mac_, 6);
    }
    pending_ = false;
    interrupts();
    *out_length = length;
    if (rssi != nullptr) {
      *rssi = 0;
    }
    return true;
  }

private:
  static void onReceive(uint8_t* mac, uint8_t* data, uint8_t len) {
    if (instance_ == nullptr || mac == nullptr || data == nullptr || len > kAirCapacity) {
      return;
    }
    noInterrupts();
    std::memcpy(instance_->pending_mac_, mac, 6);
    std::memcpy(instance_->rx_frame_, data, len);
    instance_->pending_len_ = len;
    instance_->pending_ = true;
    interrupts();
  }

  static EspNowLink* instance_;
  uint8_t channel_ = kDefaultWifiChannel;
  bool ready_ = false;
  volatile bool pending_ = false;
  volatile uint8_t pending_len_ = 0;
  uint8_t rx_frame_[kAirCapacity]{};
  uint8_t pending_mac_[6]{};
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
