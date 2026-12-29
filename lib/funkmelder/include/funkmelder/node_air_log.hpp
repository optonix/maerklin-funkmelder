#pragma once

// Serial diagnostics on the ESP8266 node build. No-op on native tests and gateway.
#if defined(FUNKMELDER_NODE_AIR_DEBUG) && defined(ARDUINO)
#include <Arduino.h>
#define NODE_AIR_LOG(fmt, ...) Serial.printf("air: " fmt "\n", ##__VA_ARGS__)
#else
#define NODE_AIR_LOG(...) ((void)0)
#endif