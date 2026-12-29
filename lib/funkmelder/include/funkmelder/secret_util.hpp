#pragma once

#include <cstddef>
#include <cstdint>

namespace funkmelder {

constexpr std::size_t kGeneratedSecretLen = 16;
constexpr char kLegacyDefaultSecret[] = "funkmelder";

// Printable alphabet without ambiguous glyphs (no 0/O, 1/l/I).
bool generatePrintableSecret(char* out, std::size_t cap, uint32_t (*rng)());

bool secretIsLegacyDefault(const char* secret);
bool secretIsEmpty(const char* secret);

}  // namespace funkmelder