#include "funkmelder/z21_server.hpp"

#include <cstring>

namespace funkmelder {
namespace {

uint32_t readLe32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

std::size_t Z21Server::clientCount() const {
  std::size_t n = 0;
  for (const Client& client : clients_) {
    if (client.used) {
      ++n;
    }
  }
  return n;
}

Z21Server::Client* Z21Server::touch(uint32_t ipv4, uint16_t port, uint32_t now_ms) {
  Client* free_slot = nullptr;
  Client* oldest = nullptr;
  for (Client& client : clients_) {
    if (client.used && client.ipv4 == ipv4 && client.port == port) {
      client.last_ms = now_ms;
      return &client;
    }
    if (!client.used && free_slot == nullptr) {
      free_slot = &client;
    }
    if (client.used && (oldest == nullptr || static_cast<uint32_t>(now_ms - client.last_ms) >
                                                 static_cast<uint32_t>(now_ms - oldest->last_ms))) {
      oldest = &client;
    }
  }
  Client* slot = free_slot != nullptr ? free_slot : oldest;
  if (slot == nullptr) {
    return nullptr;
  }
  *slot = Client{};
  slot->used = true;
  slot->ipv4 = ipv4;
  slot->port = port;
  slot->last_ms = now_ms;
  return slot;
}

void Z21Server::drop(Client& client) {
  client = Client{};
}

bool Z21Server::enqueue(uint32_t ipv4, uint16_t port, const uint8_t* data, std::size_t length) {
  if (data == nullptr || length == 0 || length > sizeof(Z21Outbound::data)) {
    return false;
  }
  const uint8_t next = static_cast<uint8_t>((out_head_ + 1) % kZ21MaxOutbound);
  if (next == out_tail_) {
    return false;
  }
  Z21Outbound& slot = outbound_[out_head_];
  slot.ipv4 = ipv4;
  slot.port = port;
  slot.length = static_cast<uint8_t>(length);
  std::memcpy(slot.data, data, length);
  out_head_ = next;
  return true;
}

bool Z21Server::popOutbound(Z21Outbound& out) {
  if (out_tail_ == out_head_) {
    return false;
  }
  out = outbound_[out_tail_];
  out_tail_ = static_cast<uint8_t>((out_tail_ + 1) % kZ21MaxOutbound);
  return true;
}

void Z21Server::replyX(uint32_t ipv4, uint16_t port, const uint8_t* payload,
                       std::size_t payload_len) {
  uint8_t buffer[32];
  const std::size_t n = z21AppendXbus(buffer, sizeof(buffer), 0, payload, payload_len);
  if (n > 0) {
    enqueue(ipv4, port, buffer, n);
  }
}

void Z21Server::broadcastX(uint32_t flag, const uint8_t* payload, std::size_t payload_len,
                           uint32_t also_ip, uint16_t also_port) {
  uint8_t buffer[32];
  const std::size_t n = z21AppendXbus(buffer, sizeof(buffer), 0, payload, payload_len);
  if (n == 0) {
    return;
  }
  bool sent_also = false;
  for (const Client& client : clients_) {
    if (!client.used) {
      continue;
    }
    const bool is_also = client.ipv4 == also_ip && client.port == also_port;
    if (is_also || (client.flags & flag) != 0) {
      enqueue(client.ipv4, client.port, buffer, n);
      if (is_also) {
        sent_also = true;
      }
    }
  }
  if (!sent_also && also_ip != 0) {
    enqueue(also_ip, also_port, buffer, n);
  }
}

void Z21Server::expire(uint32_t now_ms) {
  for (Client& client : clients_) {
    if (client.used && static_cast<uint32_t>(now_ms - client.last_ms) > kZ21ClientTimeoutMs) {
      drop(client);
    }
  }
}

void Z21Server::broadcastGroups(uint8_t group_mask, const FeedbackModel& feedback) {
  if (group_mask == 0) {
    return;
  }
  uint8_t buffer[40];
  std::size_t length = 0;
  for (uint8_t group = 0; group < FeedbackModel::kGroupCount; ++group) {
    if ((group_mask & (1u << group)) == 0) {
      continue;
    }
    uint8_t status[10];
    feedback.writeGroup(group, status);
    const std::size_t wrote = z21AppendRmBus(buffer, sizeof(buffer), length, group, status);
    if (wrote == 0) {
      return;
    }
    length += wrote;
  }
  for (const Client& client : clients_) {
    if (client.used && (client.flags & kZ21FlagRbus) != 0) {
      enqueue(client.ipv4, client.port, buffer, length);
    }
  }
}

void Z21Server::handleDatagram(uint32_t ipv4, uint16_t port, const uint8_t* data,
                               std::size_t length, uint32_t now_ms, const FeedbackModel& feedback) {
  Client* client = touch(ipv4, port, now_ms);
  if (client == nullptr || data == nullptr) {
    return;
  }

  uint8_t reply[160];
  std::size_t reply_len = 0;
  Z21Cursor cursor(data, length);
  Z21View view;
  while (cursor.next(view)) {
    switch (view.header) {
      case kZ21HeaderLogoff:
        drop(*client);
        return;
      case kZ21HeaderSerial: {
        const std::size_t n = z21AppendSerial(reply, sizeof(reply), reply_len);
        reply_len += n;
        break;
      }
      case kZ21HeaderHwInfo: {
        const std::size_t n = z21AppendHwInfo(reply, sizeof(reply), reply_len);
        reply_len += n;
        break;
      }
      case kZ21HeaderSetFlags:
        if (view.data_len >= 4) {
          client->flags = readLe32(view.data);
        }
        break;
      case kZ21HeaderGetFlags: {
        const std::size_t n = z21AppendFlags(reply, sizeof(reply), reply_len, client->flags);
        reply_len += n;
        break;
      }
      case kZ21HeaderRmBusGet:
        if (view.data_len >= 1 && view.data[0] < FeedbackModel::kGroupCount) {
          uint8_t status[10];
          feedback.writeGroup(view.data[0], status);
          const std::size_t n =
              z21AppendRmBus(reply, sizeof(reply), reply_len, view.data[0], status);
          reply_len += n;
        }
        break;
      case kZ21HeaderRmBusProgram:
        break;
      case kZ21HeaderSystemGet: {
        const std::size_t n = z21AppendSystemState(reply, sizeof(reply), reply_len, central_state_);
        reply_len += n;
        break;
      }
      case kZ21HeaderX: {
        if (!z21XbusXorOk(view.data, view.data_len)) {
          break;
        }
        const uint8_t xheader = view.data[0];
        const uint8_t db0 = view.data_len >= 2 ? view.data[1] : 0;
        if (xheader == 0x21 && db0 == 0x21) {
          const uint8_t payload[] = {0x63, 0x21, 0x30, 0x12};
          replyX(ipv4, port, payload, sizeof(payload));
        } else if (xheader == 0x21 && db0 == 0x24) {
          const uint8_t payload[] = {0x62, 0x22, central_state_};
          replyX(ipv4, port, payload, sizeof(payload));
        } else if (xheader == 0x21 && db0 == 0x80) {
          central_state_ = static_cast<uint8_t>(central_state_ | kZ21CentralTrackOff);
          const uint8_t payload[] = {0x61, 0x00};
          broadcastX(kZ21FlagDrive, payload, sizeof(payload), ipv4, port);
        } else if (xheader == 0x21 && db0 == 0x81) {
          central_state_ =
              static_cast<uint8_t>(central_state_ & static_cast<uint8_t>(~kZ21CentralTrackOff));
          central_state_ =
              static_cast<uint8_t>(central_state_ & static_cast<uint8_t>(~kZ21CentralEmergency));
          const uint8_t payload[] = {0x61, 0x01};
          broadcastX(kZ21FlagDrive, payload, sizeof(payload), ipv4, port);
        } else if (xheader == 0x80) {
          central_state_ = static_cast<uint8_t>(central_state_ | kZ21CentralEmergency);
          const uint8_t payload[] = {0x81, 0x00};
          broadcastX(kZ21FlagDrive, payload, sizeof(payload), ipv4, port);
        } else if (xheader == 0xF1 && db0 == 0x0A) {
          const uint8_t payload[] = {0xF3, 0x0A, 0x01, 0x40};
          replyX(ipv4, port, payload, sizeof(payload));
        } else {
          const uint8_t payload[] = {0x61, 0x82};
          replyX(ipv4, port, payload, sizeof(payload));
        }
        break;
      }
      default:
        break;
    }
  }
  if (reply_len > 0) {
    enqueue(ipv4, port, reply, reply_len);
  }
}

}  // namespace funkmelder
