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

// Tag between releases/download/ and the asset file name (e.g. v0.2.2).
bool githubReleaseTagFromUrl(const char* url, char* tag_out, std::size_t tag_cap);

// Release downloads redirect to release-assets.githubusercontent.com; HTTPClient
// follows redirects — the allowlist applies only to the initial URL from the UI.
bool isAllowedGithubRedirectHost(const char* host);

}  // namespace funkmelder