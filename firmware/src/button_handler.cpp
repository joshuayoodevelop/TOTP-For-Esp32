#include "button_handler.h"
#include "board_config.h"

#include <Arduino.h>

namespace ButtonHandler {

namespace {

struct ButtonState {
    int pin;
    ButtonEvent shortEv;
    ButtonEvent longEv;
    bool stablePressed = false;
    bool lastRaw = false;
    uint32_t lastDebounceMs = 0;
    uint32_t pressStartMs = 0;
    bool longFired = false;
    bool ignoreUntilRelease = false;
};

ButtonState s_pwr  = {PIN_BTN_PWR,  ButtonEvent::PWR_SHORT,  ButtonEvent::PWR_LONG};
ButtonState s_boot = {PIN_BTN_BOOT, ButtonEvent::BOOT_SHORT, ButtonEvent::BOOT_LONG};

void initSingle(ButtonState& btn) {
    const bool pressed = (digitalRead(btn.pin) == LOW);
    btn.stablePressed = pressed;
    btn.lastRaw = pressed;
    btn.lastDebounceMs = millis();
    btn.pressStartMs = btn.lastDebounceMs;
    btn.longFired = false;
    // Ignore the press that woke the device so waking doesn't skip accounts
    btn.ignoreUntilRelease = pressed;
}

ButtonEvent pollSingle(ButtonState& btn, uint32_t now) {
    const bool rawPressed = (digitalRead(btn.pin) == LOW);

    if (rawPressed != btn.lastRaw) {
        btn.lastRaw = rawPressed;
        btn.lastDebounceMs = now;
    }

    if ((now - btn.lastDebounceMs) >= BTN_DEBOUNCE_MS) {
        if (rawPressed != btn.stablePressed) {
            btn.stablePressed = rawPressed;
            if (btn.stablePressed) {
                btn.pressStartMs = now;
                btn.longFired = false;
            } else {
                if (btn.ignoreUntilRelease) {
                    btn.ignoreUntilRelease = false;
                } else if (!btn.longFired) {
                    return btn.shortEv;
                }
            }
        } else if (btn.stablePressed && !btn.ignoreUntilRelease && !btn.longFired) {
            if ((now - btn.pressStartMs) >= BTN_LONG_PRESS_MS) {
                btn.longFired = true;
                return btn.longEv;
            }
        }
    }

    return ButtonEvent::NONE;
}

} // namespace

void init() {
    initSingle(s_pwr);
    initSingle(s_boot);
}

ButtonEvent poll() {
    const uint32_t now = millis();
    ButtonEvent ev = pollSingle(s_pwr, now);
    if (ev != ButtonEvent::NONE) return ev;
    return pollSingle(s_boot, now);
}

} // namespace ButtonHandler
