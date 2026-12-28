#include <unity.h>

#include "funkmelder/github_release.hpp"

#include <cstring>

namespace {

constexpr char kNodeUrl[] =
    "https://github.com/optonix/maerklin-funkmelder/releases/download/v0.2.1/"
    "funkmelder-node-v0.2.1.bin";
constexpr char kGwEsp32Url[] =
    "https://github.com/optonix/maerklin-funkmelder/releases/download/v0.2.1/"
    "funkmelder-gateway-esp32dev-v0.2.1-ota.bin";
constexpr char kGwEthUrl[] =
    "https://github.com/optonix/maerklin-funkmelder/releases/download/v0.2.1/"
    "funkmelder-gateway-v0.2.1-ota.bin";

}  // namespace

void test_github_release_url_validation() {
  TEST_ASSERT_TRUE(funkmelder::isAllowedGithubReleaseAssetUrl(kNodeUrl));
  TEST_ASSERT_TRUE(funkmelder::githubReleaseAssetMatches(kNodeUrl,
                                                          funkmelder::GithubReleaseAssetKind::NodeFirmware));
  TEST_ASSERT_TRUE(funkmelder::githubReleaseAssetMatches(
      kGwEsp32Url, funkmelder::GithubReleaseAssetKind::GatewayEsp32DevOta));
  TEST_ASSERT_TRUE(funkmelder::githubReleaseAssetMatches(
      kGwEthUrl, funkmelder::GithubReleaseAssetKind::GatewayWt32Eth01Ota));
  TEST_ASSERT_EQUAL_STRING("funkmelder-node-v0.2.1.bin",
                           funkmelder::githubReleaseAssetFileName(kNodeUrl));

  TEST_ASSERT_FALSE(funkmelder::isAllowedGithubReleaseAssetUrl(
      "https://evil.com/optonix/maerklin-funkmelder/releases/download/v0.2.1/x.bin"));
  TEST_ASSERT_FALSE(funkmelder::isAllowedGithubReleaseAssetUrl(
      "https://github.com/optonix/maerklin-funkmelder/releases/download/v0.2.1/../secret.bin"));
  TEST_ASSERT_FALSE(funkmelder::githubReleaseAssetMatches(
      kNodeUrl, funkmelder::GithubReleaseAssetKind::GatewayEsp32DevOta));

  char tag[16];
  TEST_ASSERT_TRUE(funkmelder::githubReleaseTagFromUrl(kNodeUrl, tag, sizeof(tag)));
  TEST_ASSERT_EQUAL_STRING("v0.2.1", tag);
  TEST_ASSERT_TRUE(
      funkmelder::isAllowedGithubRedirectHost("release-assets.githubusercontent.com"));
  TEST_ASSERT_TRUE(funkmelder::isAllowedGithubRedirectHost("objects.githubusercontent.com"));
  TEST_ASSERT_FALSE(funkmelder::isAllowedGithubRedirectHost("evil.example"));
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_github_release_url_validation);
  return UNITY_END();
}

#ifdef ARDUINO
void setup() {
  runTests();
}
void loop() {}
#else
int main() {
  return runTests();
}
#endif