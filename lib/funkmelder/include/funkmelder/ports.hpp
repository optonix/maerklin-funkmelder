#pragma once

#include "funkmelder/mac.hpp"
#include "funkmelder/occupancy.hpp"

#include <cstddef>
#include <cstdint>

namespace funkmelder {

class IClock {
public:
  virtual ~IClock() = default;
  virtual uint32_t millis() const = 0;
};

// Electrical levels, true = HIGH. Occupied is the inverse (active low).
class IInputSampler {
public:
  virtual ~IInputSampler() = default;
  virtual void read(bool level_high[kMaxChannels]) = 0;
};

class ISupplyMonitor {
public:
  virtual ~ISupplyMonitor() = default;
  virtual uint16_t millivolts() const = 0;
};

class IRadioLink {
public:
  virtual ~IRadioLink() = default;
  virtual bool start(uint8_t wifi_channel, bool listen) = 0;
  virtual void stop() = 0;
  virtual bool send(const MacAddress& dest, const uint8_t* data, std::size_t length) = 0;
  // One queued frame, if any. Returns false when the queue is empty.
  virtual bool receive(uint8_t* buffer, std::size_t capacity, std::size_t* out_length,
                       MacAddress* from, int8_t* rssi) = 0;
};

class IPowerManager {
public:
  virtual ~IPowerManager() = default;
  // Forced light sleep. wakeup_gpio < 0 means timer only. The implementation
  // must make IClock::millis() advance by approximately duration_ms.
  virtual void lightSleep(uint32_t duration_ms, int wakeup_gpio, bool wakeup_level_high) = 0;
};

class IDatagramPort {
public:
  virtual ~IDatagramPort() = default;
  virtual bool sendTo(uint32_t ipv4, uint16_t port, const uint8_t* data, std::size_t length) = 0;
  // Returns the payload length, or 0 if nothing is waiting.
  virtual int recvFrom(uint8_t* buffer, std::size_t capacity, uint32_t* ipv4, uint16_t* port) = 0;
};

class IConfigStore {
public:
  virtual ~IConfigStore() = default;
  virtual bool loadBlob(const char* key, uint8_t* buffer, std::size_t capacity,
                        std::size_t* out_length) = 0;
  virtual bool saveBlob(const char* key, const uint8_t* data, std::size_t length) = 0;
};

}  // namespace funkmelder
