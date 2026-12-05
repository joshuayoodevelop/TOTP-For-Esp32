#pragma once

#include <stdint.h>
#include <stddef.h>
#include "types.h"

namespace TotpEngine {

// Compute RFC 6238 TOTP code for the given account at UTC unixTimeSec
TotpCodeResult compute(const TotpAccount& account, uint64_t unixTimeSec);

// Decode RFC 4648 Base32 string (case-insensitive, ignores spaces/hyphens/'=')
// Returns decoded byte length, or -1 on invalid input / overflow
int decodeBase32(const char* input, uint8_t* outBuf, size_t maxOutLen);

} // namespace TotpEngine
