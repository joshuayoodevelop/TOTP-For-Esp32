#include "totp_engine.h"

#include <stdio.h>
#include <string.h>
#include "mbedtls/md.h"

namespace TotpEngine {

int decodeBase32(const char* input, uint8_t* outBuf, size_t maxOutLen) {
    if (!input || !outBuf) return -1;

    uint32_t buffer = 0;
    int bitsLeft = 0;
    size_t count = 0;

    for (const char* p = input; *p != '\0'; ++p) {
        char c = *p;
        if (c == ' ' || c == '-' || c == '\t' || c == '\r' || c == '\n' || c == '=') {
            continue;
        }
        int val = -1;
        if (c >= 'A' && c <= 'Z') {
            val = c - 'A';
        } else if (c >= 'a' && c <= 'z') {
            val = c - 'a';
        } else if (c >= '2' && c <= '7') {
            val = (c - '2') + 26;
        } else {
            return -1;
        }

        buffer = (buffer << 5) | static_cast<uint32_t>(val);
        bitsLeft += 5;
        if (bitsLeft >= 8) {
            if (count >= maxOutLen) return -1;
            bitsLeft -= 8;
            outBuf[count++] = static_cast<uint8_t>((buffer >> bitsLeft) & 0xFF);
        }
    }
    return static_cast<int>(count);
}

TotpCodeResult compute(const TotpAccount& account, uint64_t unixTimeSec) {
    TotpCodeResult res{};
    if (account.secretLen == 0) return res;

    const uint32_t period = (account.period == 60) ? 60U : 30U;
    const uint8_t digits = (account.digits == 8) ? 8U : 6U;

    const uint64_t counter = unixTimeSec / period;
    const uint32_t elapsed = static_cast<uint32_t>(unixTimeSec % period);
    res.periodSec = period;
    res.remainingSec = period - elapsed;
    res.counter = counter;

    // 8-byte big-endian moving factor (RFC 4226 / RFC 6238)
    uint8_t msg[8];
    for (int i = 7; i >= 0; --i) {
        msg[i] = static_cast<uint8_t>((counter >> ((7 - i) * 8)) & 0xFF);
    }

    mbedtls_md_type_t mdType = MBEDTLS_MD_SHA1;
    size_t hashLen = 20;
    if (account.algo == TotpAlgo::SHA256) {
        mdType = MBEDTLS_MD_SHA256;
        hashLen = 32;
    } else if (account.algo == TotpAlgo::SHA512) {
        mdType = MBEDTLS_MD_SHA512;
        hashLen = 64;
    }

    const mbedtls_md_info_t* mdInfo = mbedtls_md_info_from_type(mdType);
    if (!mdInfo) return res;

    uint8_t hmac[64] = {0};
    if (mbedtls_md_hmac(mdInfo, account.secret, account.secretLen, msg, sizeof(msg), hmac) != 0) {
        return res;
    }

    // Dynamic truncation (RFC 4226 Section 5.4)
    const uint8_t offset = hmac[hashLen - 1] & 0x0F;
    const uint32_t binary =
        ((static_cast<uint32_t>(hmac[offset]     & 0x7F)) << 24) |
        ((static_cast<uint32_t>(hmac[offset + 1] & 0xFF)) << 16) |
        ((static_cast<uint32_t>(hmac[offset + 2] & 0xFF)) << 8)  |
        ((static_cast<uint32_t>(hmac[offset + 3] & 0xFF)));

    const uint32_t mod = (digits == 8) ? 100000000UL : 1000000UL;
    const uint32_t otp = binary % mod;

    if (digits == 8) {
        snprintf(res.code, sizeof(res.code), "%08lu", static_cast<unsigned long>(otp));
    } else {
        snprintf(res.code, sizeof(res.code), "%06lu", static_cast<unsigned long>(otp));
    }
    res.valid = true;
    return res;
}

} // namespace TotpEngine
