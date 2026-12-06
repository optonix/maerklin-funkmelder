#pragma once

#include <cstddef>
#include <cstdint>

namespace funkmelder {

// SHA-256 and HMAC-SHA256. Used for the installation secret so host tests do
// not need a platform crypto library.
void sha256(const uint8_t* data, std::size_t length, uint8_t out[32]);
void hmacSha256(const uint8_t* key, std::size_t key_length, const uint8_t* data,
                std::size_t data_length, uint8_t out[32]);

// First four bytes of SHA-256(secret), little endian. Empty secret is 0.
uint32_t installationId(const char* secret);

}  // namespace funkmelder
