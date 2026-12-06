#include <unity.h>

#include "funkmelder/crc16.hpp"

void test_ccitt_false_check_value() {
  const uint8_t data[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
  TEST_ASSERT_EQUAL_UINT16(0x29B1, funkmelder::crc16CcittFalse(data, sizeof(data)));
}

void test_ccitt_false_empty() {
  TEST_ASSERT_EQUAL_UINT16(0xFFFF, funkmelder::crc16CcittFalse(nullptr, 0));
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_ccitt_false_check_value);
  RUN_TEST(test_ccitt_false_empty);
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
