#pragma once

#include <stdint.h>
#include <stddef.h>

// Firmware version
constexpr uint8_t FW_VERSION_MAJOR = 1;
constexpr uint8_t FW_VERSION_MINOR = 0;

// ============================================================================
// Waveshare ESP32-S3-ePaper-1.54 (B&W, Non-Touch, V1 & V2) Verified Pinout
// ============================================================================

// E-Paper SPI (200x200 B&W SSD1681 / GDEY0154D67)
constexpr int PIN_EPD_CS    = 11;
constexpr int PIN_EPD_DC    = 10;
constexpr int PIN_EPD_RST   = 9;
constexpr int PIN_EPD_BUSY  = 8;
constexpr int PIN_EPD_SCK   = 12;
constexpr int PIN_EPD_MOSI  = 13;
constexpr int PIN_EPD_PWR   = 6;   // Active LOW: LOW = ON, HIGH = OFF

// Power & Silence Control
constexpr int PIN_VBAT_PWR  = 17;  // Active HIGH: battery latch (must hold HIGH during deep sleep)
constexpr int PIN_AUDIO_PWR = 42;  // Active LOW: keep HIGH (OFF) for complete silence & low power
constexpr int PIN_PA_CTRL   = 46;  // Audio amplifier enable: keep LOW (OFF)

// Buttons (Active LOW, both RTC-capable for EXT1 deep-sleep wakeup)
constexpr int PIN_BTN_BOOT  = 0;   // Short: Prev account | Long (2s): Toggle BLE config
constexpr int PIN_BTN_PWR   = 18;  // Short: Next account | Long (2s): Clear & Deep Sleep

// Hardware RTC (PCF85063ATL on shared I2C bus)
constexpr int PIN_I2C_SDA   = 47;
constexpr int PIN_I2C_SCL   = 48;
constexpr uint8_t I2C_ADDR_PCF85063 = 0x51;

// Battery ADC (200k / 200k voltage divider -> VBAT = VADC * 2)
constexpr int PIN_BAT_ADC   = 4;

// Display geometry
constexpr int EPD_WIDTH  = 200;
constexpr int EPD_HEIGHT = 200;

// UX Timing constants (milliseconds)
constexpr uint32_t BTN_DEBOUNCE_MS         = 35;
constexpr uint32_t BTN_LONG_PRESS_MS       = 2000;
constexpr uint32_t AUTO_SLEEP_TOTP_MS      = 60000;   // 60s inactivity in TOTP mode
constexpr uint32_t AUTO_SLEEP_BLE_MS       = 180000;  // 3min inactivity in BLE config mode
constexpr uint32_t FULL_REFRESH_EVERY_N    = 15;      // Clear ghosting periodically

// Storage limits
constexpr size_t MAX_TOTP_ACCOUNTS         = 40;
constexpr size_t MAX_TITLE_UTF8_LEN        = 64;
constexpr size_t MAX_SECRET_RAW_LEN        = 64;      // up to 512-bit secret

// Pre-rendered 1-bit monochrome UTF-8 title bitmap dimensions
// 192 x 28 px = 24 bytes/row * 28 rows = 672 bytes (MSB first, 1 = black, 0 = white)
constexpr uint16_t TITLE_BMP_WIDTH         = 192;
constexpr uint16_t TITLE_BMP_HEIGHT        = 28;
constexpr uint16_t TITLE_BMP_BYTES         = (TITLE_BMP_WIDTH / 8) * TITLE_BMP_HEIGHT; // 672
