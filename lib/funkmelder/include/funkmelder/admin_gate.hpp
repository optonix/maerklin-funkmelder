#pragma once

#include <cstddef>
#include <cstdint>

namespace funkmelder {

// One admin password and one session token. The password is compared as stored.
// A token is 16 hex characters and lives only until the gateway reboots.
class AdminGate {
 public:
  void setPassword(const char* password);
  bool hasPassword() const { return password_[0] != '\0'; }
  bool login(const char* password, char token_out[17]);
  bool authorized(const char* token) const;

 private:
  char password_[64]{};
  char token_[17]{};
  uint32_t salt_ = 0xA5C31E11u;
};

}  // namespace funkmelder
