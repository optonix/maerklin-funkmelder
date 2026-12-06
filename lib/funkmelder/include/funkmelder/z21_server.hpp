#pragma once

#include "funkmelder/feedback_model.hpp"
#include "funkmelder/z21_codec.hpp"

#include <cstddef>
#include <cstdint>

namespace funkmelder {

constexpr uint32_t kZ21ClientTimeoutMs = 60000;
constexpr std::size_t kZ21MaxClients = 8;
constexpr std::size_t kZ21MaxOutbound = 12;

struct Z21Outbound {
  uint32_t ipv4 = 0;
  uint16_t port = 0;
  uint8_t data[160]{};
  uint8_t length = 0;
};

// Feedback-only Z21 LAN server. Locomotive and accessory commands are rejected
// with LAN_X_UNKNOWN_COMMAND. Track-power flags are local to this emulator.
class Z21Server {
public:
  void handleDatagram(uint32_t ipv4, uint16_t port, const uint8_t* data, std::size_t length,
                      uint32_t now_ms, const FeedbackModel& feedback);
  void broadcastGroups(uint8_t group_mask, const FeedbackModel& feedback);
  void expire(uint32_t now_ms);
  bool popOutbound(Z21Outbound& out);

  uint8_t centralState() const { return central_state_; }
  std::size_t clientCount() const;

private:
  struct Client {
    bool used = false;
    uint32_t ipv4 = 0;
    uint16_t port = 0;
    uint32_t flags = 0;
    uint32_t last_ms = 0;
  };

  Client* touch(uint32_t ipv4, uint16_t port, uint32_t now_ms);
  void drop(Client& client);
  bool enqueue(uint32_t ipv4, uint16_t port, const uint8_t* data, std::size_t length);
  void replyX(uint32_t ipv4, uint16_t port, const uint8_t* payload, std::size_t payload_len);
  void broadcastX(uint32_t flag, const uint8_t* payload, std::size_t payload_len, uint32_t also_ip,
                  uint16_t also_port);

  Client clients_[kZ21MaxClients]{};
  Z21Outbound outbound_[kZ21MaxOutbound]{};
  uint8_t out_head_ = 0;
  uint8_t out_tail_ = 0;
  uint8_t central_state_ = 0;
};

}  // namespace funkmelder
