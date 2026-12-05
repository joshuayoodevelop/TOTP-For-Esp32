#include "power_manager.h"
#include "board_config.h"

#include <Arduino.h>
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_sleep.h"

namespace PowerManager {

void init() {
    // Release any GPIO holds set before deep sleep
    gpio_hold_dis(static_cast<gpio_num_t>(PIN_VBAT_PWR));
    gpio_hold_dis(static_cast<gpio_num_t>(PIN_EPD_PWR));
    gpio_hold_dis(static_cast<gpio_num_t>(PIN_AUDIO_PWR));
    gpio_deep_sleep_hold_dis();

    // Latch battery power ON immediately so board stays alive when PWR button is released
    pinMode(PIN_VBAT_PWR, OUTPUT);
    digitalWrite(PIN_VBAT_PWR, HIGH);

    // Force audio codec power & amplifier OFF for guaranteed silence and zero audio leakage
    pinMode(PIN_AUDIO_PWR, OUTPUT);
    digitalWrite(PIN_AUDIO_PWR, HIGH); // Active LOW -> HIGH = OFF
    pinMode(PIN_PA_CTRL, OUTPUT);
    digitalWrite(PIN_PA_CTRL, LOW);

    // E-Paper power OFF until DisplayUI explicitly powers it on
    pinMode(PIN_EPD_PWR, OUTPUT);
    digitalWrite(PIN_EPD_PWR, HIGH);   // Active LOW -> HIGH = OFF

    // Configure buttons (external pull-ups exist on board, enable internal pull-up as safety)
    pinMode(PIN_BTN_BOOT, INPUT_PULLUP);
    pinMode(PIN_BTN_PWR, INPUT_PULLUP);

    // Configure battery voltage ADC
    analogReadResolution(12);
    analogSetPinAttenuation(PIN_BAT_ADC, ADC_11db);
}

void epdPowerOn() {
    digitalWrite(PIN_EPD_PWR, LOW);
    delay(15); // Allow EPD 3.3V rail to stabilize
}

void epdPowerOff() {
    digitalWrite(PIN_EPD_PWR, HIGH);
}

uint16_t readBatteryMilliVolts() {
    uint32_t sumMv = 0;
    constexpr int kSamples = 8;
    for (int i = 0; i < kSamples; ++i) {
        sumMv += analogReadMilliVolts(PIN_BAT_ADC);
        delay(2);
    }
    // 200k / 200k voltage divider -> VBAT = VADC * 2
    return static_cast<uint16_t>((sumMv / kSamples) * 2);
}

uint8_t readBatteryPercent() {
    const uint16_t mv = readBatteryMilliVolts();
    // Piecewise linear single-cell LiPo curve (mV -> %)
    struct Point { uint16_t mv; uint8_t pct; };
    static constexpr Point kCurve[] = {
        {3300,   0},
        {3500,  10},
        {3680,  25},
        {3780,  50},
        {3920,  75},
        {4060,  90},
        {4180, 100}
    };

    if (mv <= kCurve[0].mv) return 0;
    constexpr size_t n = sizeof(kCurve) / sizeof(kCurve[0]);
    if (mv >= kCurve[n - 1].mv) return 100;

    for (size_t i = 1; i < n; ++i) {
        if (mv <= kCurve[i].mv) {
            const uint32_t dv = kCurve[i].mv - kCurve[i - 1].mv;
            const uint32_t dp = kCurve[i].pct - kCurve[i - 1].pct;
            return static_cast<uint8_t>(kCurve[i - 1].pct + ((mv - kCurve[i - 1].mv) * dp) / dv);
        }
    }
    return 100;
}

bool wokeFromDeepSleep() {
    const auto cause = esp_sleep_get_wakeup_cause();
    return cause == ESP_SLEEP_WAKEUP_EXT1 || cause == ESP_SLEEP_WAKEUP_EXT0;
}

[[noreturn]] void enterDeepSleep() {
    // Wait until both buttons are released so deep sleep does not wake immediately
    const uint32_t waitStart = millis();
    while ((digitalRead(PIN_BTN_PWR) == LOW || digitalRead(PIN_BTN_BOOT) == LOW) &&
           (millis() - waitStart < 5000)) {
        delay(20);
    }
    delay(40); // Release debounce

    // Cut EPD & audio power rails
    digitalWrite(PIN_EPD_PWR, HIGH);
    digitalWrite(PIN_AUDIO_PWR, HIGH);
    digitalWrite(PIN_PA_CTRL, LOW);
    digitalWrite(PIN_VBAT_PWR, HIGH);

    // Freeze power rail GPIOs during deep sleep (keeps VBAT latched & EPD/audio OFF)
    gpio_hold_en(static_cast<gpio_num_t>(PIN_VBAT_PWR));
    gpio_hold_en(static_cast<gpio_num_t>(PIN_EPD_PWR));
    gpio_hold_en(static_cast<gpio_num_t>(PIN_AUDIO_PWR));
    gpio_deep_sleep_hold_en();

    // Configure EXT1 wake-up on EITHER BOOT (GPIO0) OR PWR (GPIO18) going LOW
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);

    const gpio_num_t bootPin = static_cast<gpio_num_t>(PIN_BTN_BOOT);
    const gpio_num_t pwrPin  = static_cast<gpio_num_t>(PIN_BTN_PWR);
    rtc_gpio_init(bootPin);
    rtc_gpio_set_direction(bootPin, RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pulldown_dis(bootPin);
    rtc_gpio_pullup_en(bootPin);

    rtc_gpio_init(pwrPin);
    rtc_gpio_set_direction(pwrPin, RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pulldown_dis(pwrPin);
    rtc_gpio_pullup_en(pwrPin);

    const uint64_t wakeMask = (1ULL << PIN_BTN_BOOT) | (1ULL << PIN_BTN_PWR);
    esp_sleep_enable_ext1_wakeup_io(wakeMask, ESP_EXT1_WAKEUP_ANY_LOW);

    Serial.flush();
    esp_deep_sleep_start();
    while (true) {
        delay(1000);
    }
}

} // namespace PowerManager
