#pragma once

#include <stdint.h>
#include <stddef.h>
#include "types.h"

namespace DisplayUI {

// Power on EPD, initialize SPI & GxEPD2_154_D67
void init();

// Draw complete TOTP screen (full or partial refresh depending on forceFull & ghosting count)
void showTotp(
    const TotpAccount& account,
    const uint8_t* titleBitmap, // nullable (672 bytes if present)
    const TotpCodeResult& result,
    size_t index,
    size_t totalCount,
    uint8_t batteryPct,
    bool forceFull
);

// Fast 0.3s partial refresh of only the bottom remaining-seconds & progress bar area
void updateCountdownOnly(uint32_t remainingSec, uint32_t periodSec);

// Empty state / time-not-synced guidance screens
void showMessageScreen(const char* heading, const char* line1, const char* line2, uint8_t batteryPct);

// BLE Configuration Mode screen with 6-digit session PIN
void showBleConfig(const char* pin6, const char* statusText, size_t accountCount, uint8_t batteryPct);

// Clear screen of all OTP data (clean standby screen), hibernate EPD, and cut EPD power
void showSleepAndHibernate();

} // namespace DisplayUI
