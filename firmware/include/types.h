#pragma once

#include <stdint.h>
#include <stddef.h>
#include "board_config.h"

enum class TotpAlgo : uint8_t {
    SHA1   = 0,
    SHA256 = 1,
    SHA512 = 2
};

struct TotpAccount {
    uint16_t id = 0;
    char title[MAX_TITLE_UTF8_LEN + 1] = {0};
    uint8_t secret[MAX_SECRET_RAW_LEN] = {0};
    uint8_t secretLen = 0;
    uint8_t digits = 6;       // 6 or 8
    uint8_t period = 30;      // 30 or 60
    TotpAlgo algo = TotpAlgo::SHA1;
    bool hasBitmap = false;
};

struct TotpCodeResult {
    char code[10] = {0};      // Null-terminated 6 or 8 digits
    uint32_t remainingSec = 0;
    uint32_t periodSec = 30;
    uint64_t counter = 0;
    bool valid = false;
};
