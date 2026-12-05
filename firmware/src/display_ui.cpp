#include "display_ui.h"
#include "board_config.h"
#include "power_manager.h"

#include <Arduino.h>
#include <SPI.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeSansBold24pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSans9pt7b.h>

namespace DisplayUI {

namespace {

// Waveshare ESP32-S3-ePaper-1.54 uses 200x200 B&W GDEY0154D67 (SSD1681, 0.3s partial refresh)
using EpdPanel = GxEPD2_154_D67;
GxEPD2_BW<EpdPanel, EpdPanel::HEIGHT> s_epd(
    EpdPanel(PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY)
);

uint32_t s_partialCount = 0;
bool s_hasBaseFrame = false;

// Partial-refresh window for bottom countdown & progress bar (x & w multiples of 8)
constexpr int16_t TIMER_WIN_X = 0;
constexpr int16_t TIMER_WIN_Y = 152;
constexpr int16_t TIMER_WIN_W = 200;
constexpr int16_t TIMER_WIN_H = 48;

void drawCenteredText(const char* text, int16_t y, const GFXfont* font) {
    s_epd.setFont(font);
    s_epd.setTextColor(GxEPD_BLACK);
    int16_t x1, y1;
    uint16_t w, h;
    s_epd.getTextBounds(text, 0, y, &x1, &y1, &w, &h);
    int16_t x = (EPD_WIDTH - static_cast<int16_t>(w)) / 2 - x1;
    if (x < 2) x = 2;
    s_epd.setCursor(x, y);
    s_epd.print(text);
}

void drawBatteryIcon(int16_t x, int16_t y, uint8_t pct) {
    // Battery body 22x12 + positive terminal 2x6
    s_epd.drawRect(x, y, 22, 12, GxEPD_BLACK);
    s_epd.fillRect(x + 22, y + 3, 2, 6, GxEPD_BLACK);
    int fillW = (pct * 18) / 100;
    if (fillW < 0) fillW = 0;
    if (fillW > 18) fillW = 18;
    if (fillW > 0) {
        s_epd.fillRect(x + 2, y + 2, fillW, 8, GxEPD_BLACK);
    }
}

void drawTopBar(const char* leftLabel, uint8_t batteryPct) {
    s_epd.setFont(&FreeSansBold9pt7b);
    s_epd.setTextColor(GxEPD_BLACK);
    s_epd.setCursor(8, 18);
    s_epd.print(leftLabel);

    char pctBuf[8];
    snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(batteryPct));
    int16_t x1, y1;
    uint16_t w, h;
    s_epd.getTextBounds(pctBuf, 0, 18, &x1, &y1, &w, &h);
    const int16_t batX = EPD_WIDTH - 32;
    s_epd.setCursor(batX - static_cast<int16_t>(w) - 6, 18);
    s_epd.print(pctBuf);
    drawBatteryIcon(batX, 6, batteryPct);

    s_epd.drawFastHLine(0, 25, EPD_WIDTH, GxEPD_BLACK);
}

void drawCountdownBar(uint32_t remainingSec, uint32_t periodSec) {
    if (periodSec == 0) periodSec = 30;
    if (remainingSec > periodSec) remainingSec = periodSec;

    // Progress bar outer frame
    constexpr int16_t barX = 12;
    constexpr int16_t barY = 160;
    constexpr int16_t barW = 176;
    constexpr int16_t barH = 14;

    s_epd.drawRect(barX, barY, barW, barH, GxEPD_BLACK);
    int16_t innerW = static_cast<int16_t>(((barW - 4) * remainingSec) / periodSec);
    if (innerW > 0) {
        s_epd.fillRect(barX + 2, barY + 2, innerW, barH - 4, GxEPD_BLACK);
    }

    // Remaining seconds text
    char secBuf[20];
    snprintf(secBuf, sizeof(secBuf), "%lus / %lus",
             static_cast<unsigned long>(remainingSec),
             static_cast<unsigned long>(periodSec));
    drawCenteredText(secBuf, 192, &FreeSansBold9pt7b);
}

void formatCodeWithSpace(const char* rawCode, char* out, size_t outSize) {
    const size_t len = strlen(rawCode);
    if (len == 6) {
        snprintf(out, outSize, "%.3s %.3s", rawCode, rawCode + 3);
    } else if (len == 8) {
        snprintf(out, outSize, "%.4s %.4s", rawCode, rawCode + 4);
    } else {
        snprintf(out, outSize, "%s", rawCode);
    }
}

void drawLockIcon(int16_t cx, int16_t cy) {
    // Simple minimal geometric padlock centered at (cx, cy)
    s_epd.drawCircle(cx, cy - 12, 12, GxEPD_BLACK);
    s_epd.drawCircle(cx, cy - 12, 11, GxEPD_BLACK);
    s_epd.fillRect(cx - 14, cy - 12, 28, 12, GxEPD_WHITE);
    s_epd.drawFastVLine(cx - 12, cy - 12, 8, GxEPD_BLACK);
    s_epd.drawFastVLine(cx - 11, cy - 12, 8, GxEPD_BLACK);
    s_epd.drawFastVLine(cx + 11, cy - 12, 8, GxEPD_BLACK);
    s_epd.drawFastVLine(cx + 12, cy - 12, 8, GxEPD_BLACK);
    s_epd.fillRoundRect(cx - 18, cy - 4, 36, 28, 4, GxEPD_BLACK);
    s_epd.fillCircle(cx, cy + 8, 3, GxEPD_WHITE);
    s_epd.fillRect(cx - 1, cy + 10, 3, 7, GxEPD_WHITE);
}

} // namespace

void init() {
    PowerManager::epdPowerOn();
    SPI.begin(PIN_EPD_SCK, -1, PIN_EPD_MOSI, PIN_EPD_CS);
    // 0 = disable verbose serial diagnostics, true = initial reset, 2ms reset pulse, false = pulldown
    s_epd.init(0, true, 2, false);
    s_epd.setRotation(0);
    s_epd.setTextWrap(false);
    s_partialCount = 0;
    s_hasBaseFrame = false;
}

void showTotp(
    const TotpAccount& account,
    const uint8_t* titleBitmap,
    const TotpCodeResult& result,
    size_t index,
    size_t totalCount,
    uint8_t batteryPct,
    bool forceFull
) {
    const bool doFull = forceFull || !s_hasBaseFrame || (s_partialCount >= FULL_REFRESH_EVERY_N);

    if (doFull) {
        s_epd.setFullWindow();
        s_partialCount = 0;
        s_hasBaseFrame = true;
    } else {
        s_epd.setPartialWindow(0, 0, EPD_WIDTH, EPD_HEIGHT);
        s_partialCount++;
    }

    char idxBuf[16];
    snprintf(idxBuf, sizeof(idxBuf), "%u/%u",
             static_cast<unsigned>(index + 1),
             static_cast<unsigned>(totalCount));

    char formattedCode[16];
    formatCodeWithSpace(result.valid ? result.code : "------", formattedCode, sizeof(formattedCode));

    const GFXfont* codeFont = (account.digits == 8) ? &FreeSansBold18pt7b : &FreeSansBold24pt7b;

    s_epd.firstPage();
    do {
        s_epd.fillScreen(GxEPD_WHITE);
        drawTopBar(idxBuf, batteryPct);

        // Title area: pre-rendered UTF-8 1-bit bitmap (supports Korean/CJK/Emoji) or ASCII fallback
        if (titleBitmap != nullptr) {
            s_epd.drawBitmap(4, 34, titleBitmap, TITLE_BMP_WIDTH, TITLE_BMP_HEIGHT, GxEPD_BLACK);
        } else {
            drawCenteredText(account.title[0] ? account.title : "TOTP", 56, &FreeSansBold12pt7b);
        }

        s_epd.drawFastHLine(16, 68, EPD_WIDTH - 32, GxEPD_BLACK);

        // Large high-contrast OTP code
        drawCenteredText(formattedCode, 126, codeFont);

        // Bottom countdown bar & remaining seconds
        drawCountdownBar(result.remainingSec, result.periodSec);
    } while (s_epd.nextPage());
}

void updateCountdownOnly(uint32_t remainingSec, uint32_t periodSec) {
    if (!s_hasBaseFrame) return;

    s_epd.setPartialWindow(TIMER_WIN_X, TIMER_WIN_Y, TIMER_WIN_W, TIMER_WIN_H);
    s_partialCount++;

    s_epd.firstPage();
    do {
        s_epd.fillScreen(GxEPD_WHITE);
        drawCountdownBar(remainingSec, periodSec);
    } while (s_epd.nextPage());
}

void showMessageScreen(const char* heading, const char* line1, const char* line2, uint8_t batteryPct) {
    s_epd.setFullWindow();
    s_partialCount = 0;
    s_hasBaseFrame = true;

    s_epd.firstPage();
    do {
        s_epd.fillScreen(GxEPD_WHITE);
        drawTopBar("TOTP", batteryPct);
        drawCenteredText(heading, 78, &FreeSansBold12pt7b);
        if (line1 && line1[0]) drawCenteredText(line1, 118, &FreeSans9pt7b);
        if (line2 && line2[0]) drawCenteredText(line2, 142, &FreeSans9pt7b);
        drawCenteredText("Hold BOOT 2s: BLE", 184, &FreeSansBold9pt7b);
    } while (s_epd.nextPage());
}

void showBleConfig(const char* pin6, const char* statusText, size_t accountCount, uint8_t batteryPct) {
    const bool doFull = !s_hasBaseFrame || (s_partialCount >= 8);
    if (doFull) {
        s_epd.setFullWindow();
        s_partialCount = 0;
        s_hasBaseFrame = true;
    } else {
        s_epd.setPartialWindow(0, 0, EPD_WIDTH, EPD_HEIGHT);
        s_partialCount++;
    }

    char pinFormatted[12];
    formatCodeWithSpace(pin6, pinFormatted, sizeof(pinFormatted));

    char countBuf[24];
    snprintf(countBuf, sizeof(countBuf), "Saved: %u", static_cast<unsigned>(accountCount));

    s_epd.firstPage();
    do {
        s_epd.fillScreen(GxEPD_WHITE);
        drawTopBar("BLE SETUP", batteryPct);

        drawCenteredText("PIN CODE", 54, &FreeSansBold9pt7b);
        s_epd.drawRoundRect(16, 62, 168, 52, 6, GxEPD_BLACK);
        drawCenteredText(pinFormatted, 100, &FreeSansBold24pt7b);

        drawCenteredText(statusText ? statusText : "Waiting...", 138, &FreeSansBold9pt7b);
        drawCenteredText(countBuf, 160, &FreeSans9pt7b);
        s_epd.drawFastHLine(16, 170, EPD_WIDTH - 32, GxEPD_BLACK);
        drawCenteredText("Hold BOOT: Exit", 190, &FreeSans9pt7b);
    } while (s_epd.nextPage());
}

void showSleepAndHibernate() {
    // Full white clear + subtle lock icon so zero OTP code stays on the bistable display
    s_epd.setFullWindow();
    s_epd.firstPage();
    do {
        s_epd.fillScreen(GxEPD_WHITE);
        drawLockIcon(EPD_WIDTH / 2, 86);
        drawCenteredText("OFFLINE TOTP", 138, &FreeSansBold9pt7b);
        drawCenteredText("Press any key", 162, &FreeSans9pt7b);
    } while (s_epd.nextPage());

    s_epd.hibernate();
    delay(20);
    PowerManager::epdPowerOff();
}

} // namespace DisplayUI
