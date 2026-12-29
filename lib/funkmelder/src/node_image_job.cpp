#include "funkmelder/node_image_job.hpp"

#include <cstdio>
#include <cstring>

namespace funkmelder {
namespace {

bool appendRaw(char* out, std::size_t cap, std::size_t& pos, const char* piece) {
  if (piece == nullptr) {
    return true;
  }
  const std::size_t len = std::strlen(piece);
  if (pos + len >= cap) {
    return false;
  }
  std::memcpy(out + pos, piece, len);
  pos += len;
  out[pos] = '\0';
  return true;
}

bool appendEscaped(char* out, std::size_t cap, std::size_t& pos, const char* value) {
  if (!appendRaw(out, cap, pos, "\"")) {
    return false;
  }
  for (const char* p = value != nullptr ? value : ""; *p != '\0'; ++p) {
    if (*p == '"' || *p == '\\') {
      if (pos + 2 >= cap) {
        return false;
      }
      out[pos++] = '\\';
    }
    if (pos + 1 >= cap) {
      return false;
    }
    out[pos++] = *p;
  }
  return appendRaw(out, cap, pos, "\"");
}

}  // namespace

void NodeImageJob::reset() {
  phase_[0] = '\0';
  std::snprintf(phase_, sizeof(phase_), "%s", "idle");
  bytes_ = 0;
  total_ = 0;
  error_[0] = '\0';
  version_[0] = '\0';
  active_ = false;
  can_retry_ = false;
}

void NodeImageJob::beginGithub(const char* version) {
  reset();
  active_ = true;
  if (version != nullptr && version[0] != '\0') {
    std::snprintf(version_, sizeof(version_), "%s", version);
  }
  setPhase("checking");
}

void NodeImageJob::beginUpload(const char* version) {
  reset();
  active_ = true;
  if (version != nullptr && version[0] != '\0') {
    std::snprintf(version_, sizeof(version_), "%s", version);
  }
  setPhase("downloading");
}

void NodeImageJob::setPhase(const char* phase) {
  if (phase == nullptr || phase[0] == '\0') {
    return;
  }
  std::snprintf(phase_, sizeof(phase_), "%s", phase);
  if (std::strcmp(phase, "error") != 0) {
    error_[0] = '\0';
  }
}

void NodeImageJob::setProgress(int64_t bytes, int64_t total) {
  bytes_ = bytes;
  total_ = total;
}

void NodeImageJob::setError(const char* message) {
  active_ = false;
  can_retry_ = true;
  setPhase("error");
  if (message != nullptr) {
    std::snprintf(error_, sizeof(error_), "%s", message);
  } else {
    error_[0] = '\0';
  }
}

void NodeImageJob::finishOk(const char* version) {
  active_ = false;
  can_retry_ = false;
  if (version != nullptr && version[0] != '\0') {
    std::snprintf(version_, sizeof(version_), "%s", version);
  }
  setPhase("done");
  if (total_ > 0) {
    bytes_ = total_;
  }
}

void NodeImageJob::view(NodeImageJobView& out) const {
  out.phase = phase_;
  out.bytes = bytes_;
  out.total = total_;
  out.error = error_[0] != '\0' ? error_ : nullptr;
  out.version = version_[0] != '\0' ? version_ : nullptr;
  out.active = active_;
  out.can_retry = can_retry_;
}

std::size_t NodeImageJob::appendJson(char* out, std::size_t cap, std::size_t pos) const {
  if (out == nullptr || cap < 32 || std::strcmp(phase_, "idle") == 0) {
    return pos;
  }
  char num[48];
  if (!appendRaw(out, cap, pos, ",\"node_image\":{\"phase\":") ||
      !appendEscaped(out, cap, pos, phase_)) {
    return 0;
  }
  if (total_ > 0) {
    std::snprintf(num, sizeof(num), ",\"bytes\":%lld,\"total\":%lld",
                  static_cast<long long>(bytes_), static_cast<long long>(total_));
    if (!appendRaw(out, cap, pos, num)) {
      return 0;
    }
  }
  if (version_[0] != '\0') {
    if (!appendRaw(out, cap, pos, ",\"version\":") || !appendEscaped(out, cap, pos, version_)) {
      return 0;
    }
  }
  if (error_[0] != '\0') {
    if (!appendRaw(out, cap, pos, ",\"error\":") || !appendEscaped(out, cap, pos, error_)) {
      return 0;
    }
  }
  std::snprintf(num, sizeof(num), ",\"active\":%s,\"can_retry\":%s}",
                active_ ? "true" : "false", can_retry_ ? "true" : "false");
  if (!appendRaw(out, cap, pos, num)) {
    return 0;
  }
  return pos;
}

}  // namespace funkmelder