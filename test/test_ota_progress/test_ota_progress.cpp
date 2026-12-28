#include <unity.h>

#include "funkmelder/ota_progress.hpp"

#include <cstring>

void test_ota_progress_download_line() {
  char buf[160];
  TEST_ASSERT_GREATER_THAN(0, funkmelder::writeOtaProgressLine(buf, sizeof(buf), "downloading", 65536,
                                                              1124544, nullptr, nullptr));
  TEST_ASSERT_NOT_NULL(std::strstr(buf, "\"phase\":\"downloading\""));
  TEST_ASSERT_NOT_NULL(std::strstr(buf, "\"bytes\":65536"));
  TEST_ASSERT_NOT_NULL(std::strstr(buf, "\"total\":1124544"));
}

void test_ota_progress_error_escapes() {
  char buf[160];
  TEST_ASSERT_GREATER_THAN(0, funkmelder::writeOtaProgressLine(buf, sizeof(buf), "error", -1, -1,
                                                              "Heap \"klein\"", nullptr));
  TEST_ASSERT_NOT_NULL(std::strstr(buf, "Heap \\\"klein\\\""));
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_ota_progress_download_line);
  RUN_TEST(test_ota_progress_error_escapes);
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