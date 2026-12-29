#include <unity.h>

#include "funkmelder/firmware_version.hpp"

void test_normalize_strips_bc_suffix() {
  char out[16];
  funkmelder::normalizeFirmwareTag("dev+bc", out, sizeof(out));
  TEST_ASSERT_EQUAL_STRING("dev", out);
  funkmelder::normalizeFirmwareTag("v0.2.7+bc", out, sizeof(out));
  TEST_ASSERT_EQUAL_STRING("v0.2.7", out);
}

void test_version_match_ignores_legacy_suffix() {
  TEST_ASSERT_TRUE(funkmelder::firmwareVersionsMatch("dev+bc", "dev"));
  TEST_ASSERT_TRUE(funkmelder::firmwareVersionsMatch("v0.2.8", "v0.2.8"));
  TEST_ASSERT_FALSE(funkmelder::firmwareVersionsMatch("v0.2.7", "v0.2.8"));
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_normalize_strips_bc_suffix);
  RUN_TEST(test_version_match_ignores_legacy_suffix);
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