#include "storage.h"
#include "protocol.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <vector>
#include <string.h>
#include <stdio.h>

namespace Storage {

namespace {

constexpr const char* ACCOUNTS_FILE     = "/accounts.json";
constexpr const char* ACCOUNTS_TMP_FILE = "/accounts.tmp";

std::vector<TotpAccount> s_accounts;
uint16_t s_nextId = 1;

void makeBitmapPath(uint16_t id, char* out, size_t outSize) {
    snprintf(out, outSize, "/t_%u.bin", static_cast<unsigned>(id));
}

String bytesToHex(const uint8_t* data, size_t len) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    String s;
    s.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        s += kHex[(data[i] >> 4) & 0x0F];
        s += kHex[data[i] & 0x0F];
    }
    return s;
}

int hexToBytes(const char* hex, uint8_t* out, size_t maxOut) {
    if (!hex) return 0;
    const size_t hexLen = strlen(hex);
    if (hexLen % 2 != 0 || hexLen / 2 > maxOut) return -1;

    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };

    for (size_t i = 0; i < hexLen / 2; ++i) {
        int hi = nibble(hex[i * 2]);
        int lo = nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return -1;
        out[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return static_cast<int>(hexLen / 2);
}

bool saveIndexToFlash() {
    JsonDocument doc;
    doc["nextId"] = s_nextId;
    JsonArray arr = doc["accounts"].to<JsonArray>();

    for (const auto& acc : s_accounts) {
        JsonObject obj = arr.add<JsonObject>();
        obj["id"] = acc.id;
        obj["title"] = acc.title;
        obj["secret"] = bytesToHex(acc.secret, acc.secretLen);
        obj["digits"] = acc.digits;
        obj["period"] = acc.period;
        obj["algo"] = static_cast<uint8_t>(acc.algo);
        obj["bmp"] = acc.hasBitmap;
    }

    File f = LittleFS.open(ACCOUNTS_TMP_FILE, FILE_WRITE);
    if (!f) return false;

    const size_t written = serializeJson(doc, f);
    f.close();
    if (written == 0) {
        LittleFS.remove(ACCOUNTS_TMP_FILE);
        return false;
    }

    if (LittleFS.exists(ACCOUNTS_FILE)) {
        LittleFS.remove(ACCOUNTS_FILE);
    }
    return LittleFS.rename(ACCOUNTS_TMP_FILE, ACCOUNTS_FILE);
}

bool loadIndexFromFlash() {
    s_accounts.clear();
    s_nextId = 1;

    if (!LittleFS.exists(ACCOUNTS_FILE)) {
        return true;
    }

    File f = LittleFS.open(ACCOUNTS_FILE, FILE_READ);
    if (!f) return false;

    JsonDocument doc;
    const DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) {
        return false;
    }

    s_nextId = doc["nextId"] | 1;
    JsonArray arr = doc["accounts"].as<JsonArray>();
    if (!arr.isNull()) {
        for (JsonObject obj : arr) {
            if (s_accounts.size() >= MAX_TOTP_ACCOUNTS) break;
            TotpAccount acc{};
            acc.id = obj["id"] | 0;
            if (acc.id == 0) continue;

            const char* title = obj["title"] | "";
            strncpy(acc.title, title, MAX_TITLE_UTF8_LEN);
            acc.title[MAX_TITLE_UTF8_LEN] = '\0';

            const char* secretHex = obj["secret"] | "";
            int sLen = hexToBytes(secretHex, acc.secret, MAX_SECRET_RAW_LEN);
            if (sLen <= 0) continue;
            acc.secretLen = static_cast<uint8_t>(sLen);

            uint8_t digits = obj["digits"] | 6;
            acc.digits = (digits == 8) ? 8 : 6;
            uint8_t period = obj["period"] | 30;
            acc.period = (period == 60) ? 60 : 30;
            uint8_t algoVal = obj["algo"] | 0;
            acc.algo = (algoVal <= 2) ? static_cast<TotpAlgo>(algoVal) : TotpAlgo::SHA1;
            acc.hasBitmap = obj["bmp"] | false;

            if (acc.id >= s_nextId) {
                s_nextId = acc.id + 1;
            }
            s_accounts.push_back(acc);
        }
    }
    return true;
}

} // namespace

bool init() {
    if (!LittleFS.begin(true)) {
        return false;
    }
    return loadIndexFromFlash();
}

size_t count() {
    return s_accounts.size();
}

const TotpAccount* get(size_t index) {
    if (index >= s_accounts.size()) return nullptr;
    return &s_accounts[index];
}

int findIndexById(uint16_t id) {
    for (size_t i = 0; i < s_accounts.size(); ++i) {
        if (s_accounts[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

bool loadTitleBitmap(uint16_t id, uint8_t* outBuf, size_t bufLen) {
    if (!outBuf || bufLen < TITLE_BMP_BYTES) return false;
    char path[24];
    makeBitmapPath(id, path, sizeof(path));
    if (!LittleFS.exists(path)) return false;

    File f = LittleFS.open(path, FILE_READ);
    if (!f) return false;
    const size_t n = f.read(outBuf, TITLE_BMP_BYTES);
    f.close();
    return n == TITLE_BMP_BYTES;
}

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
) {
    if (!titleUtf8) {
        outStatus = STATUS_INVALID_PARAM;
        return 0;
    }
    if (secretLen > MAX_SECRET_RAW_LEN) {
        outStatus = STATUS_INVALID_PARAM;
        return 0;
    }
    if (bitmapLen != 0 && bitmapLen != TITLE_BMP_BYTES) {
        outStatus = STATUS_INVALID_PARAM;
        return 0;
    }

    int idx = (id > 0) ? findIndexById(id) : -1;
    TotpAccount acc{};

    if (idx >= 0) {
        acc = s_accounts[idx];
    } else {
        if (s_accounts.size() >= MAX_TOTP_ACCOUNTS) {
            outStatus = STATUS_STORAGE_FULL;
            return 0;
        }
        if (secretLen == 0 || !secret) {
            outStatus = STATUS_INVALID_PARAM;
            return 0;
        }
        acc.id = s_nextId++;
        if (s_nextId == 0) s_nextId = 1;
    }

    strncpy(acc.title, titleUtf8, MAX_TITLE_UTF8_LEN);
    acc.title[MAX_TITLE_UTF8_LEN] = '\0';

    if (secretLen > 0 && secret) {
        memcpy(acc.secret, secret, secretLen);
        acc.secretLen = secretLen;
    }

    acc.digits = (digits == 8) ? 8 : 6;
    acc.period = (period == 60) ? 60 : 30;
    acc.algo = algo;

    if (bitmapLen == TITLE_BMP_BYTES && titleBitmap) {
        char path[24];
        makeBitmapPath(acc.id, path, sizeof(path));
        File bf = LittleFS.open(path, FILE_WRITE);
        if (!bf) {
            outStatus = STATUS_INTERNAL_ERR;
            return 0;
        }
        const size_t w = bf.write(titleBitmap, TITLE_BMP_BYTES);
        bf.close();
        if (w != TITLE_BMP_BYTES) {
            outStatus = STATUS_INTERNAL_ERR;
            return 0;
        }
        acc.hasBitmap = true;
    }

    if (idx >= 0) {
        s_accounts[idx] = acc;
    } else {
        s_accounts.push_back(acc);
    }

    if (!saveIndexToFlash()) {
        outStatus = STATUS_INTERNAL_ERR;
        return 0;
    }

    outStatus = STATUS_OK;
    return acc.id;
}

bool deleteAccount(uint16_t id) {
    int idx = findIndexById(id);
    if (idx < 0) return false;

    s_accounts.erase(s_accounts.begin() + idx);

    char path[24];
    makeBitmapPath(id, path, sizeof(path));
    if (LittleFS.exists(path)) {
        LittleFS.remove(path);
    }

    return saveIndexToFlash();
}

bool reorderAccounts(const uint16_t* ids, size_t idCount) {
    if (!ids || idCount != s_accounts.size()) return false;

    std::vector<TotpAccount> reordered;
    reordered.reserve(s_accounts.size());

    for (size_t i = 0; i < idCount; ++i) {
        int idx = findIndexById(ids[i]);
        if (idx < 0) return false;
        // Reject duplicates
        for (const auto& existing : reordered) {
            if (existing.id == ids[i]) return false;
        }
        reordered.push_back(s_accounts[idx]);
    }

    s_accounts.swap(reordered);
    return saveIndexToFlash();
}

bool clearAll() {
    for (const auto& acc : s_accounts) {
        char path[24];
        makeBitmapPath(acc.id, path, sizeof(path));
        if (LittleFS.exists(path)) {
            LittleFS.remove(path);
        }
    }
    s_accounts.clear();
    s_nextId = 1;
    if (LittleFS.exists(ACCOUNTS_FILE)) {
        LittleFS.remove(ACCOUNTS_FILE);
    }
    return true;
}

} // namespace Storage
