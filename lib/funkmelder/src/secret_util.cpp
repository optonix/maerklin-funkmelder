#include "funkmelder/secret_util.hpp"

#include <cstring>

namespace funkmelder {
namespace {

constexpr char kAlphabet[] =
    "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";

}  // namespace

bool generatePrintableSecret(char* out, std::size_t cap, uint32_t (*rng)()) {
  if (out == nullptr || cap <= kGeneratedSecretLen || rng == nullptr) {
    return false;
  }
  const std::size_t alpha_len = sizeof(kAlphabet) - 1;
  for (std::size_t i = 0; i < kGeneratedSecretLen; ++i) {
    const uint32_t r = rng();
    out[i] = kAlphabet[r % alpha_len];
  }
  out[kGeneratedSecretLen] = '\0';
  return true;
}

bool secretIsEmpty(const char* secret) {
  return secret == nullptr || secret[0] == '\0';
}

bool secretIsLegacyDefault(const char* secret) {
  if (secretIsEmpty(secret)) {
    return true;
  }
  return std::strcmp(secret, kLegacyDefaultSecret) == 0;
}

}  // namespace funkmelder