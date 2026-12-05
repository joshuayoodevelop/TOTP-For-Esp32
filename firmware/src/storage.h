#pragma once

#include <stdint.h>
#include <stddef.h>
#include <vector>
#include "types.h"

namespace Storage {

bool init();

size_t count();
const TotpAccount* get(size_t index);
int findIndexById(uint16_t id);

// Load 672-byte (192x28 1-bit) title bitmap into outBuf; returns true if loaded
bool loadTitleBitmap(uint16_t id, uint8_t* outBuf, size_t bufLen);

// Create (id == 0) or update (id > 0) account.
// If secretLen == 0 on update, existing secret is preserved (allows title/bitmap rename).
// Returns assigned account ID (>0) on success, or 0 on error (outStatus set).
uint16_t upsertAccount(
    uint16_t id,
    const char* titleUtf8,
    const uint8_t* secret,
    uint8_t secretLen,
    uint8_t digits,
    uint8_t period,
    TotpAlgo algo,
    const uint8_t* titleBitmap,
    uint16_t bitmapLen,
    uint8_t& outStatus
);

bool deleteAccount(uint16_t id);
bool reorderAccounts(const uint16_t* ids, size_t idCount);
bool clearAll();

} // namespace Storage
