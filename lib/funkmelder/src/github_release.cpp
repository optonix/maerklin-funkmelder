#include "funkmelder/github_release.hpp"

#include <cstring>

namespace funkmelder {
namespace {

constexpr char kPrefix[] = "https://github.com/optonix/maerklin-funkmelder/releases/download/";
constexpr std::size_t kPrefixLen = sizeof(kPrefix) - 1;

bool hasDotDot(const char* text) {
  return text != nullptr && std::strstr(text, "..") != nullptr;
}

bool endsWith(const char* name, const char* suffix) {
  if (name == nullptr || suffix == nullptr) {
    return false;
  }
  const std::size_t nlen = std::strlen(name);
  const std::size_t slen = std::strlen(suffix);
  if (nlen < slen) {
    return false;
  }
  return std::strcmp(name + nlen - slen, suffix) == 0;
}

bool startsWith(const char* name, const char* prefix) {
  if (name == nullptr || prefix == nullptr) {
    return false;
  }
  const std::size_t nlen = std::strlen(name);
  const std::size_t plen = std::strlen(prefix);
  if (nlen < plen) {
    return false;
  }
  return std::strncmp(name, prefix, plen) == 0;
}

bool contains(const char* name, const char* needle) {
  return name != nullptr && needle != nullptr && std::strstr(name, needle) != nullptr;
}

}  // namespace

bool isAllowedGithubReleaseAssetUrl(const char* url) {
  if (url == nullptr || url[0] == '\0') {
    return false;
  }
  if (std::strncmp(url, kPrefix, kPrefixLen) != 0) {
    return false;
  }
  if (hasDotDot(url)) {
    return false;
  }
  const char* rest = url + kPrefixLen;
  const char* slash = std::strchr(rest, '/');
  if (slash == nullptr || slash[1] == '\0') {
    return false;
  }
  const char* file = slash + 1;
  if (std::strchr(file, '/') != nullptr || std::strchr(file, '?') != nullptr ||
      std::strchr(file, '#') != nullptr) {
    return false;
  }
  return true;
}

const char* githubReleaseAssetFileName(const char* url) {
  if (!isAllowedGithubReleaseAssetUrl(url)) {
    return nullptr;
  }
  const char* slash = std::strrchr(url, '/');
  return slash != nullptr ? slash + 1 : nullptr;
}

bool githubReleaseTagFromUrl(const char* url, char* tag_out, std::size_t tag_cap) {
  if (tag_out == nullptr || tag_cap == 0 || !isAllowedGithubReleaseAssetUrl(url)) {
    return false;
  }
  const char* rest = url + kPrefixLen;
  const char* slash = std::strchr(rest, '/');
  if (slash == nullptr) {
    return false;
  }
  const std::size_t len = static_cast<std::size_t>(slash - rest);
  if (len == 0 || len + 1 >= tag_cap) {
    return false;
  }
  std::memcpy(tag_out, rest, len);
  tag_out[len] = '\0';
  return true;
}

bool isAllowedGithubRedirectHost(const char* host) {
  if (host == nullptr || host[0] == '\0') {
    return false;
  }
  static const char* kHosts[] = {
      "objects.githubusercontent.com",
      "release-assets.githubusercontent.com",
      "github.com",
  };
  for (const char* allowed : kHosts) {
    if (std::strcmp(host, allowed) == 0) {
      return true;
    }
  }
  return false;
}

bool githubReleaseAssetMatches(const char* url, GithubReleaseAssetKind kind) {
  const char* name = githubReleaseAssetFileName(url);
  if (name == nullptr) {
    return false;
  }
  switch (kind) {
    case GithubReleaseAssetKind::GatewayEsp32DevOta:
      return contains(name, "gateway-esp32dev") && endsWith(name, "-ota.bin");
    case GithubReleaseAssetKind::GatewayWt32Eth01Ota:
      return startsWith(name, "funkmelder-gateway-") && !contains(name, "esp32dev") &&
             endsWith(name, "-ota.bin");
    case GithubReleaseAssetKind::NodeFirmware:
      return startsWith(name, "funkmelder-node-") && endsWith(name, ".bin") &&
             !endsWith(name, "-ota.bin");
  }
  return false;
}

}  // namespace funkmelder