#pragma once

#include <stdint.h>

namespace PowerManager {

// Call first thing in setup(): release sleep holds, latch VBAT power, force audio OFF
void init();

// Control e-Paper 3.3V power rail (GPIO6 Active LOW)
void epdPowerOn();
void epdPowerOff();

// Read LiPo battery voltage (mV) and estimated percentage (0..100)
uint16_t readBatteryMilliVolts();
uint8_t readBatteryPercent();

// Wait for buttons to be released, cut EPD/audio power, hold VBAT latch, and enter EXT1 Deep Sleep
[[noreturn]] void enterDeepSleep();

// Check if wake was from deep sleep button press
bool wokeFromDeepSleep();

} // namespace PowerManager
