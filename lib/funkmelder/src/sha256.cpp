#include "funkmelder/sha256.hpp"

#include <cstring>

namespace funkmelder {
namespace {

constexpr uint32_t kK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

uint32_t rotr(uint32_t x, uint32_t n) {
  return (x >> n) | (x << (32 - n));
}

void compress(uint32_t state[8], const uint8_t block[64]) {
  uint32_t w[64];
  for (int i = 0; i < 16; ++i) {
    w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
           (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
           (static_cast<uint32_t>(block[i * 4 + 2]) << 8) | block[i * 4 + 3];
  }
  for (int i = 16; i < 64; ++i) {
    const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
    const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
  uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
  for (int i = 0; i < 64; ++i) {
    const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
    const uint32_t ch = (e & f) ^ ((~e) & g);
    const uint32_t t1 = h + S1 + ch + kK[i] + w[i];
    const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
    const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
    const uint32_t t2 = S0 + maj;
    h = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }
  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
  state[4] += e;
  state[5] += f;
  state[6] += g;
  state[7] += h;
}

}  // namespace

Sha256Hasher::Sha256Hasher() { reset(); }

void Sha256Hasher::reset() {
  state_[0] = 0x6a09e667;
  state_[1] = 0xbb67ae85;
  state_[2] = 0x3c6ef372;
  state_[3] = 0xa54ff53a;
  state_[4] = 0x510e527f;
  state_[5] = 0x9b05688c;
  state_[6] = 0x1f83d9ab;
  state_[7] = 0x5be0cd19;
  total_bytes_ = 0;
  block_len_ = 0;
  std::memset(block_, 0, sizeof(block_));
}

void Sha256Hasher::update(const uint8_t* data, std::size_t length) {
  if (data == nullptr || length == 0) {
    return;
  }
  total_bytes_ += length;
  std::size_t offset = 0;
  if (block_len_ > 0) {
    const std::size_t need = 64 - block_len_;
    const std::size_t take = length < need ? length : need;
    std::memcpy(block_ + block_len_, data, take);
    block_len_ += take;
    offset += take;
    if (block_len_ < 64) {
      return;
    }
    compress(state_, block_);
    block_len_ = 0;
  }
  while (offset + 64 <= length) {
    compress(state_, data + offset);
    offset += 64;
  }
  if (offset < length) {
    block_len_ = length - offset;
    std::memcpy(block_, data + offset, block_len_);
  }
}

void Sha256Hasher::finish(uint8_t out[32]) {
  uint8_t pad[64];
  std::memset(pad, 0, sizeof(pad));
  std::size_t remain = block_len_;
  if (remain > 0) {
    std::memcpy(pad, block_, remain);
  }
  pad[remain++] = 0x80;
  if (remain > 56) {
    compress(state_, pad);
    std::memset(pad, 0, sizeof(pad));
    remain = 0;
  }
  const uint64_t bits = total_bytes_ * 8u;
  for (int i = 0; i < 8; ++i) {
    pad[63 - i] = static_cast<uint8_t>(bits >> (8 * i));
  }
  compress(state_, pad);
  for (int i = 0; i < 8; ++i) {
    out[i * 4] = static_cast<uint8_t>(state_[i] >> 24);
    out[i * 4 + 1] = static_cast<uint8_t>(state_[i] >> 16);
    out[i * 4 + 2] = static_cast<uint8_t>(state_[i] >> 8);
    out[i * 4 + 3] = static_cast<uint8_t>(state_[i]);
  }
}

void sha256(const uint8_t* data, std::size_t length, uint8_t out[32]) {
  uint32_t state[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                       0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  uint8_t block[64];
  std::size_t offset = 0;
  while (length - offset >= 64) {
    compress(state, data + offset);
    offset += 64;
  }
  const std::size_t remain = length - offset;
  std::memset(block, 0, sizeof(block));
  if (remain > 0 && data != nullptr) {
    std::memcpy(block, data + offset, remain);
  }
  block[remain] = 0x80;
  if (remain >= 56) {
    compress(state, block);
    std::memset(block, 0, sizeof(block));
  }
  const uint64_t bits = static_cast<uint64_t>(length) * 8u;
  for (int i = 0; i < 8; ++i) {
    block[63 - i] = static_cast<uint8_t>(bits >> (8 * i));
  }
  compress(state, block);
  for (int i = 0; i < 8; ++i) {
    out[i * 4] = static_cast<uint8_t>(state[i] >> 24);
    out[i * 4 + 1] = static_cast<uint8_t>(state[i] >> 16);
    out[i * 4 + 2] = static_cast<uint8_t>(state[i] >> 8);
    out[i * 4 + 3] = static_cast<uint8_t>(state[i]);
  }
}

void hmacSha256(const uint8_t* key, std::size_t key_length, const uint8_t* data,
                std::size_t data_length, uint8_t out[32]) {
  uint8_t key_block[64];
  std::memset(key_block, 0, sizeof(key_block));
  if (key_length > 64) {
    sha256(key, key_length, key_block);
  } else if (key_length > 0 && key != nullptr) {
    std::memcpy(key_block, key, key_length);
  }
  uint8_t ipad[64];
  uint8_t opad[64];
  for (int i = 0; i < 64; ++i) {
    ipad[i] = static_cast<uint8_t>(key_block[i] ^ 0x36);
    opad[i] = static_cast<uint8_t>(key_block[i] ^ 0x5c);
  }
  uint8_t inner[32];
  // Hash ipad || data without a large allocation: two-block streaming is not
  // exposed, so build a bounded buffer. Commands are short; cap the input.
  constexpr std::size_t kMax = 128;
  uint8_t buf[64 + kMax];
  if (data_length > kMax) {
    std::memset(out, 0, 32);
    return;
  }
  std::memcpy(buf, ipad, 64);
  if (data_length > 0 && data != nullptr) {
    std::memcpy(buf + 64, data, data_length);
  }
  sha256(buf, 64 + data_length, inner);
  std::memcpy(buf, opad, 64);
  std::memcpy(buf + 64, inner, 32);
  sha256(buf, 96, out);
}

uint32_t installationId(const char* secret) {
  if (secret == nullptr || secret[0] == '\0') {
    return 0;
  }
  uint8_t digest[32];
  sha256(reinterpret_cast<const uint8_t*>(secret), std::strlen(secret), digest);
  return static_cast<uint32_t>(digest[0]) | (static_cast<uint32_t>(digest[1]) << 8) |
         (static_cast<uint32_t>(digest[2]) << 16) | (static_cast<uint32_t>(digest[3]) << 24);
}

}  // namespace funkmelder
