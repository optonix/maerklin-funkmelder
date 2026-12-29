#pragma once

#include <cstddef>
#include <cstdint>

namespace funkmelder {

// SHA-256 and HMAC-SHA256. Used for the installation secret so host tests do
// not need a platform crypto library.
void sha256(const uint8_t* data, std::size_t length, uint8_t out[32]);

class Sha256Hasher {
public:
  Sha256Hasher();
  void reset();
  void update(const uint8_t* data, std::size_t length);
  void finish(uint8_t out[32]);

private:
  uint32_t state_[8]{};
  uint64_t total_bytes_ = 0;
  uint8_t block_[64]{};
  std::size_t block_len_ = 0;
};
void hmacSha256(const uint8_t* key, std::size_t key_length, const uint8_t* data,
                std::size_t data_length, uint8_t out[32]);

// First four bytes of SHA-256(secret), little endian. Empty secret is 0.
uint32_t installationId(const char* secret);

}  // namespace funkmelder
