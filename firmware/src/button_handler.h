#pragma once

enum class ButtonEvent {
    NONE,
    PWR_SHORT,
    PWR_LONG,
    BOOT_SHORT,
    BOOT_LONG
};

namespace ButtonHandler {

// Call once in setup() after PowerManager::init().
// Automatically ignores the initial wake-up press until released.
void init();

// Poll frequently in loop(); returns one event per call.
ButtonEvent poll();

} // namespace ButtonHandler
