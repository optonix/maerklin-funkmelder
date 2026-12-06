#include "funkmelder/admin_gate.hpp"

#include <cstring>

namespace funkmelder {

void AdminGate::setPassword(const char* password) {
  password_[0] = '\0';
  token_[0] = '\0';
  if (password == nullptr) {
    return;
  }
  std::size_t n = std::strlen(password);
  if (n >= sizeof(password_)) {
    n = sizeof(password_) - 1;
  }
  std::memcpy(password_, password, n);
  password_[n] = '\0';
}

bool AdminGate::login(const char* password, char token_out[17]) {
  if (!hasPassword() || password == nullptr || token_out == nullptr) {
    return false;
  }
  const std::size_t a = std::strlen(password_);
  const std::size_t b = std::strlen(password);
  unsigned diff = a == b ? 0 : 1;
  const std::size_t n = a < b ? a : b;
  for (std::size_t i = 0; i < n; ++i) {
    diff |= static_cast<unsigned>(password_[i] ^ password[i]);
  }
  if (diff != 0) {
    return false;
  }
  salt_ = salt_ * 1664525u + 1013904223u;
  uint32_t x = salt_ ^ 0x9E3779B9u;
  for (int i = 0; i < 16; ++i) {
    x = x * 1664525u + 1013904223u;
    const uint8_t nibble = static_cast<uint8_t>(x >> 28);
    token_[i] = static_cast<char>(nibble < 10 ? '0' + nibble : 'a' + (nibble - 10));
  }
  token_[16] = '\0';
  std::memcpy(token_out, token_, 17);
  return true;
}

bool AdminGate::authorized(const char* token) const {
  if (token == nullptr || token_[0] == '\0') {
    return false;
  }
  return std::strcmp(token, token_) == 0;
}

}  // namespace funkmelder
