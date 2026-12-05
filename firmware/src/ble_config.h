#pragma once

#include <stdint.h>
#include <stddef.h>

namespace BleConfig {

struct UiStatus {
    char pin[8] = {0};
    char statusText[32] = {0};
    bool dirty = false;
    bool exitRequested = false;
    bool activityOccurred = false;
};

// Generate random 6-digit session PIN and start NimBLE GATT server & advertising
void start();

// Stop advertising, disconnect clients, deinit BLE stack cleanly
void stop();

// Process queued BLE commands safely on the main loop() thread
void poll(UiStatus& outStatus);

// Get current 6-digit PIN
const char* currentPin();

} // namespace BleConfig
