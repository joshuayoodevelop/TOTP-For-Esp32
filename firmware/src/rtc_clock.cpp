#include "rtc_clock.h"
#include "board_config.h"

#include <Arduino.h>
#include <Wire.h>

namespace RtcClock {

namespace {

constexpr uint8_t REG_CTRL1   = 0x00;
constexpr uint8_t REG_SECONDS = 0x04;
constexpr uint64_t MIN_VALID_EPOCH = 1704067200ULL; // 2024-01-01 00:00:00 UTC

bool s_present = false;
bool s_timeValid = false;

inline uint8_t bcdToDec(uint8_t bcd) {
    return static_cast<uint8_t>(((bcd >> 4) * 10) + (bcd & 0x0F));
}

inline uint8_t decToBcd(uint8_t dec) {
    return static_cast<uint8_t>(((dec / 10) << 4) | (dec % 10));
}

// Howard Hinnant's civil date <-> days since 1970-01-01 algorithms (timezone-free, Y2038-safe)
int64_t daysFromCivil(int y, unsigned m, unsigned d) {
    y -= (m <= 2) ? 1 : 0;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
}

void civilFromDays(int64_t z, int& y, unsigned& m, unsigned& d, unsigned& dow) {
    dow = static_cast<unsigned>((z >= -4 ? (z + 4) % 7 : (z + 5) % 7 + 6));
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = static_cast<int>(yoe) + static_cast<int>(era * 400);
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp + (mp < 10 ? 3 : -9);
    y += (m <= 2) ? 1 : 0;
}

} // namespace

bool init() {
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    Wire.setClock(100000);

    Wire.beginTransmission(I2C_ADDR_PCF85063);
    s_present = (Wire.endTransmission() == 0);
    if (!s_present) {
        s_timeValid = false;
        return false;
    }

    // Ensure Control_1 STOP bit (bit 5) and 12_24 bit (bit 1 -> 0 = 24h) are cleared
    Wire.beginTransmission(I2C_ADDR_PCF85063);
    Wire.write(REG_CTRL1);
    Wire.endTransmission(false);
    if (Wire.requestFrom(I2C_ADDR_PCF85063, static_cast<uint8_t>(1)) == 1) {
        uint8_t ctrl1 = Wire.read();
        uint8_t fixed = ctrl1 & ~((1 << 5) | (1 << 1));
        if (fixed != ctrl1) {
            Wire.beginTransmission(I2C_ADDR_PCF85063);
            Wire.write(REG_CTRL1);
            Wire.write(fixed);
            Wire.endTransmission();
        }
    }

    // Perform initial read to check validity
    getEpoch();
    return true;
}

bool isTimeValid() {
    return s_present && s_timeValid;
}

uint64_t getEpoch() {
    if (!s_present) return 0;

    Wire.beginTransmission(I2C_ADDR_PCF85063);
    Wire.write(REG_SECONDS);
    if (Wire.endTransmission(false) != 0) {
        return 0;
    }

    if (Wire.requestFrom(I2C_ADDR_PCF85063, static_cast<uint8_t>(7)) != 7) {
        return 0;
    }

    const uint8_t rawSec   = Wire.read();
    const uint8_t rawMin   = Wire.read();
    const uint8_t rawHour  = Wire.read();
    const uint8_t rawDay   = Wire.read();
    const uint8_t rawWday  = Wire.read();
    const uint8_t rawMonth = Wire.read();
    const uint8_t rawYear  = Wire.read();
    (void)rawWday;

    const bool osFlag = (rawSec & 0x80) != 0;
    const uint8_t sec   = bcdToDec(rawSec & 0x7F);
    const uint8_t min   = bcdToDec(rawMin & 0x7F);
    const uint8_t hour  = bcdToDec(rawHour & 0x3F);
    const uint8_t day   = bcdToDec(rawDay & 0x3F);
    const uint8_t month = bcdToDec(rawMonth & 0x1F);
    const int year      = 2000 + bcdToDec(rawYear);

    if (sec > 59 || min > 59 || hour > 23 || day < 1 || day > 31 || month < 1 || month > 12) {
        s_timeValid = false;
        return 0;
    }

    const int64_t days = daysFromCivil(year, month, day);
    if (days < 0) {
        s_timeValid = false;
        return 0;
    }

    const uint64_t epoch = static_cast<uint64_t>(days) * 86400ULL +
                           static_cast<uint64_t>(hour) * 3600ULL +
                           static_cast<uint64_t>(min) * 60ULL +
                           static_cast<uint64_t>(sec);

    s_timeValid = (!osFlag && epoch >= MIN_VALID_EPOCH);
    return epoch;
}

bool setEpoch(uint64_t epochSec) {
    if (!s_present || epochSec < MIN_VALID_EPOCH) return false;

    const int64_t days = static_cast<int64_t>(epochSec / 86400ULL);
    uint32_t rem = static_cast<uint32_t>(epochSec % 86400ULL);
    const uint8_t hour = static_cast<uint8_t>(rem / 3600U);
    rem %= 3600U;
    const uint8_t min = static_cast<uint8_t>(rem / 60U);
    const uint8_t sec = static_cast<uint8_t>(rem % 60U);

    int year = 2000;
    unsigned month = 1, day = 1, dow = 0;
    civilFromDays(days, year, month, day, dow);
    if (year < 2000 || year > 2099) return false;

    Wire.beginTransmission(I2C_ADDR_PCF85063);
    Wire.write(REG_SECONDS);
    Wire.write(decToBcd(sec) & 0x7F); // Clears OS bit (bit 7 = 0)
    Wire.write(decToBcd(min));
    Wire.write(decToBcd(hour));
    Wire.write(decToBcd(static_cast<uint8_t>(day)));
    Wire.write(static_cast<uint8_t>(dow & 0x07));
    Wire.write(decToBcd(static_cast<uint8_t>(month)));
    Wire.write(decToBcd(static_cast<uint8_t>(year - 2000)));
    if (Wire.endTransmission() != 0) {
        return false;
    }

    s_timeValid = true;
    return true;
}

} // namespace RtcClock
