#include "funkmelder/channel_agent.hpp"

#include "funkmelder/mac.hpp"

namespace funkmelder {
namespace {

bool validChannel(uint8_t channel) {
  return channel >= kWifiChannelMin && channel <= kWifiChannelMax;
}

}  // namespace

ChannelAgent::ChannelAgent(uint8_t initial_channel, ChannelPolicy policy, bool start_scanning)
    : policy_(policy) {
  channel_ = validChannel(initial_channel) ? initial_channel : kWifiChannelMin;
  backoff_ms_ = policy_.scan_backoff_ms == 0 ? 5000 : policy_.scan_backoff_ms;
  if (policy_.ack_miss_limit == 0) {
    policy_.ack_miss_limit = 3;
  }
  if (start_scanning) {
    beginScan();
  }
}

void ChannelAgent::lock(uint8_t channel, bool from_scan) {
  (void)from_scan;
  if (channel_ != channel) {
    persist_pending_ = true;
  }
  channel_ = channel;
  mode_ = ChannelMode::Locked;
  misses_ = 0;
  have_pending_ = false;
  backoff_ms_ = policy_.scan_backoff_ms == 0 ? 5000 : policy_.scan_backoff_ms;
}

void ChannelAgent::beginScan() {
  mode_ = ChannelMode::ScanSend;
  scan_pos_ = 0;
  have_pending_ = false;
}

void ChannelAgent::advanceScan(uint32_t now_ms) {
  if (scan_pos_ + 1 >= kWifiChannelCount) {
    if (failed_scans_ < 255) {
      ++failed_scans_;
    }
    mode_ = ChannelMode::ScanBackoff;
    wait_since_ms_ = now_ms;
    return;
  }
  ++scan_pos_;
  mode_ = ChannelMode::ScanSend;
}

uint8_t ChannelAgent::scanChannel() const {
  // First probe the last good channel, then 1..13 skipping that one.
  if (scan_pos_ == 0) {
    return channel_;
  }
  uint8_t seen = 0;
  for (uint8_t ch = kWifiChannelMin; ch <= kWifiChannelMax; ++ch) {
    if (ch == channel_) {
      continue;
    }
    ++seen;
    if (seen == scan_pos_) {
      return ch;
    }
  }
  return channel_;
}

void ChannelAgent::noteDataSent(uint16_t sequence, uint32_t now_ms) {
  if (mode_ != ChannelMode::Locked && mode_ != ChannelMode::WaitAck) {
    return;
  }
  pending_sequence_ = sequence;
  have_pending_ = true;
  mode_ = ChannelMode::WaitAck;
  wait_since_ms_ = now_ms;
}

void ChannelAgent::noteSendFailed(uint32_t now_ms) {
  (void)now_ms;
  if (mode_ != ChannelMode::Locked && mode_ != ChannelMode::WaitAck) {
    return;
  }
  have_pending_ = false;
  if (misses_ < 255) {
    ++misses_;
  }
  if (misses_ >= policy_.ack_miss_limit) {
    beginScan();
  } else {
    mode_ = ChannelMode::Locked;
  }
}

bool ChannelAgent::noteAck(uint16_t sequence, uint8_t channel, uint32_t now_ms) {
  (void)now_ms;
  if (!validChannel(channel) || !have_pending_ || sequence != pending_sequence_) {
    return false;
  }
  lock(channel, mode_ != ChannelMode::WaitAck);
  return true;
}

bool ChannelAgent::noteBeacon(uint8_t channel, uint32_t now_ms) {
  (void)now_ms;
  if (!validChannel(channel)) {
    return false;
  }
  if (mode_ == ChannelMode::ScanSend || mode_ == ChannelMode::ScanListen ||
      mode_ == ChannelMode::ScanBackoff) {
    lock(channel, true);
    return true;
  }
  if (channel != channel_) {
    channel_ = channel;
    persist_pending_ = true;
    return true;
  }
  return false;
}

ChannelStep ChannelAgent::poll(uint32_t now_ms) {
  ChannelStep step;
  step.channel = channel_;
  if (mode_ == ChannelMode::WaitAck &&
      static_cast<uint32_t>(now_ms - wait_since_ms_) >= policy_.ack_wait_ms) {
    if (misses_ < 255) {
      ++misses_;
    }
    have_pending_ = false;
    if (misses_ >= policy_.ack_miss_limit) {
      beginScan();
    } else {
      mode_ = ChannelMode::Locked;
    }
  }
  if (mode_ == ChannelMode::ScanListen &&
      static_cast<uint32_t>(now_ms - wait_since_ms_) >= policy_.probe_wait_ms) {
    advanceScan(now_ms);
  }
  if (mode_ == ChannelMode::ScanBackoff) {
    const uint32_t elapsed = static_cast<uint32_t>(now_ms - wait_since_ms_);
    if (elapsed < backoff_ms_) {
      step.mode = ChannelMode::ScanBackoff;
      step.wait_ms = backoff_ms_ - elapsed;
      return step;
    }
    uint32_t next = backoff_ms_ * 2u;
    if (next < backoff_ms_ || next > policy_.scan_backoff_max_ms) {
      next = policy_.scan_backoff_max_ms;
    }
    backoff_ms_ = next;
    beginScan();
  }
  if (mode_ == ChannelMode::ScanSend) {
    step.mode = ChannelMode::ScanSend;
    step.channel = scanChannel();
    step.send_probe = true;
    step.wait_ms = policy_.probe_wait_ms;
    mode_ = ChannelMode::ScanListen;
    wait_since_ms_ = now_ms;
    return step;
  }
  step.mode = mode_;
  step.channel = channel_;
  step.persist = consumePersist();
  return step;
}

BeaconScheduler::BeaconScheduler(uint32_t period_ms)
    : period_ms_(period_ms == 0 ? 2000 : period_ms) {}

void BeaconScheduler::setChannel(uint8_t channel, uint32_t now_ms) {
  (void)now_ms;
  if (!validChannel(channel)) {
    return;
  }
  if (channel_ != channel) {
    channel_ = channel;
    channel_dirty_ = true;
  }
}

bool BeaconScheduler::due(uint32_t now_ms) const {
  if (channel_dirty_ || !ever_sent_) {
    return true;
  }
  return static_cast<uint32_t>(now_ms - last_sent_ms_) >= period_ms_;
}

bool acceptGatewayBeacon(const MacAddress& known_gateway, uint32_t known_installation,
                         const MacAddress& seen_gateway, uint32_t seen_installation) {
  if (seen_gateway.isZero()) {
    return false;
  }
  if (known_gateway.isZero()) {
    return true;
  }
  if (known_installation != 0) {
    return seen_installation == known_installation;
  }
  return seen_gateway == known_gateway;
}

void BeaconScheduler::noteSent(uint32_t now_ms) {
  last_sent_ms_ = now_ms;
  ever_sent_ = true;
  channel_dirty_ = false;
}

}  // namespace funkmelder
