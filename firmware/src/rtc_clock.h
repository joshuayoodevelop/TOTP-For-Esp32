#pragma once

#include <stdint.h>

namespace RtcClock {

// Initialize I2C and verify PCF85063ATL presence at 0x51
bool init();

// Returns true if PCF85063 oscillator is running and date is >= 2024-01-01
bool isTimeValid();

// Read current UTC Unix timestamp (seconds since 1970-01-01) from PCF85063
uint64_t getEpoch();

// Write UTC Unix timestamp to PCF85063 and clear oscillator-stop flag
bool setEpoch(uint64_t epochSec);

} // namespace RtcClock
