#include <unity.h>

#include "funkmelder/debouncer.hpp"

void test_noise_shorter_than_debounce_does_not_occupy() {
  funkmelder::Debouncer debouncer(30, 1500);
  TEST_ASSERT_FALSE(debouncer.update(0, true));
  TEST_ASSERT_FALSE(debouncer.update(29, false));
  TEST_ASSERT_FALSE(debouncer.stable());
  TEST_ASSERT_FALSE(debouncer.pending());
}

void test_held_occupied_commits_after_debounce() {
  funkmelder::Debouncer debouncer(30, 1500);
  TEST_ASSERT_FALSE(debouncer.update(100, true));
  TEST_ASSERT_TRUE(debouncer.pending());
  TEST_ASSERT_EQUAL_UINT32(10, debouncer.msUntilCommit(120));
  TEST_ASSERT_TRUE(debouncer.update(130, true));
  TEST_ASSERT_TRUE(debouncer.stable());
}

void test_dropout_shorter_than_release_delay_is_ignored() {
  funkmelder::Debouncer debouncer(30, 1500);
  debouncer.update(0, true);
  debouncer.update(30, true);
  TEST_ASSERT_TRUE(debouncer.stable());
  TEST_ASSERT_FALSE(debouncer.update(1000, false));
  TEST_ASSERT_FALSE(debouncer.update(2499, true));
  TEST_ASSERT_TRUE(debouncer.stable());
  TEST_ASSERT_FALSE(debouncer.pending());
}

void test_release_after_delay() {
  funkmelder::Debouncer debouncer(30, 1500);
  debouncer.update(0, true);
  debouncer.update(30, true);
  debouncer.update(100, false);
  TEST_ASSERT_FALSE(debouncer.update(1599, false));
  TEST_ASSERT_TRUE(debouncer.stable());
  TEST_ASSERT_TRUE(debouncer.update(1600, false));
  TEST_ASSERT_FALSE(debouncer.stable());
}

void test_release_across_millis_wrap() {
  funkmelder::Debouncer debouncer(30, 1500);
  const uint32_t start = 0xFFFFF000u;
  TEST_ASSERT_FALSE(debouncer.update(start, true));
  TEST_ASSERT_TRUE(debouncer.update(start + 30u, true));
  TEST_ASSERT_TRUE(debouncer.stable());
  TEST_ASSERT_FALSE(debouncer.update(start + 100u, false));
  TEST_ASSERT_TRUE(debouncer.stable());
  TEST_ASSERT_TRUE(debouncer.update(start + 100u + 1500u, false));
  TEST_ASSERT_FALSE(debouncer.stable());
}

void test_bounce_during_release_keeps_occupied_until_free_holds() {
  funkmelder::Debouncer debouncer(30, 1500);
  debouncer.update(0, true);
  debouncer.update(30, true);
  TEST_ASSERT_FALSE(debouncer.update(100, false));
  TEST_ASSERT_FALSE(debouncer.update(200, true));
  TEST_ASSERT_TRUE(debouncer.stable());
  TEST_ASSERT_FALSE(debouncer.pending());
  TEST_ASSERT_FALSE(debouncer.update(300, false));
  TEST_ASSERT_FALSE(debouncer.update(1799, false));
  TEST_ASSERT_TRUE(debouncer.update(1800, false));
  TEST_ASSERT_FALSE(debouncer.stable());
}

void test_millis_wrap_is_safe() {
  funkmelder::Debouncer debouncer(30, 50);
  const uint32_t start = 0xFFFFFFF0u;
  TEST_ASSERT_FALSE(debouncer.update(start, true));
  TEST_ASSERT_TRUE(debouncer.update(start + 30, true));
  TEST_ASSERT_TRUE(debouncer.stable());
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_noise_shorter_than_debounce_does_not_occupy);
  RUN_TEST(test_held_occupied_commits_after_debounce);
  RUN_TEST(test_dropout_shorter_than_release_delay_is_ignored);
  RUN_TEST(test_release_after_delay);
  RUN_TEST(test_release_across_millis_wrap);
  RUN_TEST(test_bounce_during_release_keeps_occupied_until_free_holds);
  RUN_TEST(test_millis_wrap_is_safe);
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
