#include <Arduino.h>
#include "board_config.h"
#include "types.h"
#include "power_manager.h"
#include "rtc_clock.h"
#include "storage.h"
#include "totp_engine.h"
#include "button_handler.h"
#include "display_ui.h"
#include "ble_config.h"

namespace {

enum class AppMode {
    TOTP_VIEW,
    BLE_CONFIG
};

// Persisted across Deep Sleep in RTC slow memory so waking returns to the last account
RTC_DATA_ATTR uint16_t s_rtcLastAccountId = 0;

AppMode  s_mode = AppMode::TOTP_VIEW;
size_t   s_currentIdx = 0;
uint8_t  s_batteryPct = 100;
uint32_t s_lastActivityMs = 0;

// Cached current account bitmap & last rendered tick
uint8_t  s_titleBmp[TITLE_BMP_BYTES];
bool     s_titleBmpLoaded = false;
uint64_t s_lastEpoch = 0;
uint64_t s_lastCounter = UINT64_MAX;
uint32_t s_lastPollRtcMs = 0;

void loadCurrentAccountBitmap() {
    s_titleBmpLoaded = false;
    const TotpAccount* acc = Storage::get(s_currentIdx);
    if (acc && acc->hasBitmap) {
        s_titleBmpLoaded = Storage::loadTitleBitmap(acc->id, s_titleBmp, sizeof(s_titleBmp));
    }
}

void syncIndexFromRtcMemory() {
    const size_t n = Storage::count();
    if (n == 0) {
        s_currentIdx = 0;
        return;
    }
    if (s_rtcLastAccountId > 0) {
        int found = Storage::findIndexById(s_rtcLastAccountId);
        if (found >= 0) {
            s_currentIdx = static_cast<size_t>(found);
            return;
        }
    }
    if (s_currentIdx >= n) {
        s_currentIdx = 0;
    }
}

void renderCurrentTotpScreen(bool forceFull) {
    s_batteryPct = PowerManager::readBatteryPercent();
    const size_t total = Storage::count();

    if (total == 0) {
        DisplayUI::showMessageScreen(
            "No Accounts",
            "Connect via Web BLE",
            "to add TOTP codes",
            s_batteryPct
        );
        return;
    }

    if (!RtcClock::isTimeValid()) {
        DisplayUI::showMessageScreen(
            "Sync Time",
            "RTC time not set",
            "Connect via Web BLE",
            s_batteryPct
        );
        return;
    }

    if (s_currentIdx >= total) s_currentIdx = 0;
    const TotpAccount* acc = Storage::get(s_currentIdx);
    if (!acc) return;

    s_rtcLastAccountId = acc->id;
    loadCurrentAccountBitmap();

    const uint64_t epoch = RtcClock::getEpoch();
    const TotpCodeResult res = TotpEngine::compute(*acc, epoch);

    s_lastEpoch = epoch;
    s_lastCounter = res.counter;
    s_lastPollRtcMs = millis();

    DisplayUI::showTotp(
        *acc,
        s_titleBmpLoaded ? s_titleBmp : nullptr,
        res,
        s_currentIdx,
        total,
        s_batteryPct,
        forceFull
    );
}

void enterBleMode() {
    s_mode = AppMode::BLE_CONFIG;
    s_lastActivityMs = millis();
    s_batteryPct = PowerManager::readBatteryPercent();

    BleConfig::start();
    DisplayUI::showBleConfig(
        BleConfig::currentPin(),
        "Waiting...",
        Storage::count(),
        s_batteryPct
    );
}

void exitBleModeToTotp() {
    BleConfig::stop();
    s_mode = AppMode::TOTP_VIEW;
    s_lastActivityMs = millis();
    syncIndexFromRtcMemory();
    renderCurrentTotpScreen(true);
}

void goToSleep() {
    if (s_mode == AppMode::BLE_CONFIG) {
        BleConfig::stop();
    }
    DisplayUI::showSleepAndHibernate();
    PowerManager::enterDeepSleep();
}

} // namespace

void setup() {
    // 1. Latch battery power and silence audio hardware immediately
    PowerManager::init();

    Serial.begin(115200);
    delay(20);

    // 2. Initialize buttons (suppressing wake press release), RTC, storage, display
    ButtonHandler::init();
    RtcClock::init();
    Storage::init();
    DisplayUI::init();

    syncIndexFromRtcMemory();
    s_lastActivityMs = millis();

    // 3. Show active TOTP screen right away (full refresh establishes clean baseline)
    renderCurrentTotpScreen(true);
}

void loop() {
    const ButtonEvent ev = ButtonHandler::poll();
    const uint32_t now = millis();

    if (ev != ButtonEvent::NONE) {
        s_lastActivityMs = now;
    }

    if (s_mode == AppMode::TOTP_VIEW) {
        switch (ev) {
            case ButtonEvent::PWR_SHORT: {
                const size_t total = Storage::count();
                if (total > 1) {
                    s_currentIdx = (s_currentIdx + 1) % total;
                    renderCurrentTotpScreen(false);
                } else if (total == 1) {
                    renderCurrentTotpScreen(false);
                }
                break;
            }
            case ButtonEvent::BOOT_SHORT: {
                const size_t total = Storage::count();
                if (total > 1) {
                    s_currentIdx = (s_currentIdx + total - 1) % total;
                    renderCurrentTotpScreen(false);
                } else if (total == 1) {
                    renderCurrentTotpScreen(false);
                }
                break;
            }
            case ButtonEvent::BOOT_LONG:
                enterBleMode();
                return;

            case ButtonEvent::PWR_LONG:
                goToSleep();
                return;

            case ButtonEvent::NONE:
                break;
        }

        // Auto-sleep after inactivity to save battery and protect screen privacy
        if ((now - s_lastActivityMs) >= AUTO_SLEEP_TOTP_MS) {
            goToSleep();
            return;
        }

        // Update live countdown every second via 0.3s partial refresh
        if (Storage::count() > 0 && RtcClock::isTimeValid() && (now - s_lastPollRtcMs >= 200)) {
            s_lastPollRtcMs = now;
            const uint64_t epoch = RtcClock::getEpoch();
            if (epoch != s_lastEpoch && epoch > 0) {
                s_lastEpoch = epoch;
                const TotpAccount* acc = Storage::get(s_currentIdx);
                if (acc) {
                    const TotpCodeResult res = TotpEngine::compute(*acc, epoch);
                    if (res.counter != s_lastCounter) {
                        // Code rotated -> redraw full TOTP screen (auto full refresh every N updates)
                        s_lastCounter = res.counter;
                        DisplayUI::showTotp(
                            *acc,
                            s_titleBmpLoaded ? s_titleBmp : nullptr,
                            res,
                            s_currentIdx,
                            Storage::count(),
                            s_batteryPct,
                            false
                        );
                    } else {
                        // Same code -> fast 0.3s partial update of bottom countdown window
                        DisplayUI::updateCountdownOnly(res.remainingSec, res.periodSec);
                    }
                }
            }
        }
    } else {
        // AppMode::BLE_CONFIG
        if (ev == ButtonEvent::BOOT_LONG) {
            exitBleModeToTotp();
            return;
        }
        if (ev == ButtonEvent::PWR_LONG) {
            goToSleep();
            return;
        }

        BleConfig::UiStatus st;
        BleConfig::poll(st);
        if (st.activityOccurred) {
            s_lastActivityMs = now;
        }
        if (st.dirty) {
            s_batteryPct = PowerManager::readBatteryPercent();
            DisplayUI::showBleConfig(st.pin, st.statusText, Storage::count(), s_batteryPct);
        }
        if (st.exitRequested) {
            exitBleModeToTotp();
            return;
        }

        if ((now - s_lastActivityMs) >= AUTO_SLEEP_BLE_MS) {
            goToSleep();
            return;
        }
    }

    delay(10);
}
