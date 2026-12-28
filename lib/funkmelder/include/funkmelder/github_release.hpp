#pragma once

#include <cstddef>
#include <cstdint>

namespace funkmelder {

enum class GithubReleaseAssetKind : uint8_t {
  GatewayEsp32DevOta,
  GatewayWt32Eth01Ota,
  NodeFirmware,
};

// Only https://github.com/optonix/maerklin-funkmelder/releases/download/<tag>/<file>
bool isAllowedGithubReleaseAssetUrl(const char* url);

bool githubReleaseAssetMatches(const char* url, GithubReleaseAssetKind kind);

// Last path segment of a validated release asset URL (points into url buffer).
const char* githubReleaseAssetFileName(const char* url);

}  // namespace funkmelder