#pragma once

#include <cstdint>

namespace funkmelder {

bool bootCounterBegin();
uint8_t bootCounterLoad();
bool bootCounterSave(uint8_t count);

}  // namespace funkmelder
