#include "ble_config.h"
#include "board_config.h"
#include "protocol.h"
#include "storage.h"
#include "rtc_clock.h"
#include "power_manager.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <esp_random.h>
#include <vector>
#include <string.h>
#include <stdio.h>

namespace BleConfig {

namespace {

NimBLEServer*         s_server = nullptr;
NimBLECharacteristic* s_txChar = nullptr;
NimBLECharacteristic* s_rxChar = nullptr;

portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

// Reassembly buffer (touched in NimBLE RX callback under s_mux)
uint8_t  s_rxAccum[MAX_FRAME_SIZE];
uint16_t s_rxExpected = 0;
uint16_t s_rxReceived = 0;
uint8_t  s_rxNextSeq  = 0;

// Completed frame handoff to main loop()
std::vector<uint8_t> s_pendingFrame;
bool s_hasPendingFrame = false;

// Connection & auth state
bool s_active = false;
volatile bool s_connected = false;
volatile bool s_connChanged = false;
bool s_authenticated = false;
uint8_t s_failedAttempts = 0;
uint16_t s_connHandle = 0;
bool s_exitRequested = false;
uint32_t s_exitDelayStartMs = 0;

char s_pin[8] = "000000";
char s_statusText[32] = "Waiting...";
bool s_uiDirty = false;
bool s_activity = false;

void generateNewPin() {
    const uint32_t r = esp_random() % 1000000UL;
    snprintf(s_pin, sizeof(s_pin), "%06lu", static_cast<unsigned long>(r));
    s_failedAttempts = 0;
    s_authenticated = false;
}

void setStatus(const char* text) {
    strncpy(s_statusText, text, sizeof(s_statusText) - 1);
    s_statusText[sizeof(s_statusText) - 1] = '\0';
    s_uiDirty = true;
}

uint16_t readU16LE(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint64_t readU64LE(const uint8_t* p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) {
        v = (v << 8) | p[i];
    }
    return v;
}

void appendU16LE(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void appendU64LE(std::vector<uint8_t>& out, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
    }
}

void sendFramedResponse(const std::vector<uint8_t>& payload) {
    if (!s_txChar || !s_connected || payload.empty()) return;

    uint16_t mtu = 23;
    if (s_server) {
        uint16_t peerMtu = s_server->getPeerMTU(s_connHandle);
        if (peerMtu >= 23) mtu = peerMtu;
    }
    size_t maxChunk = (mtu > 3) ? (mtu - 3) : 20;
    if (maxChunk > 180) maxChunk = 180;
    if (maxChunk < 20)  maxChunk = 20;

    const uint16_t totalLen = static_cast<uint16_t>(payload.size());
    size_t offset = 0;
    uint8_t seq = 0;
    uint8_t chunkBuf[184];

    while (offset < totalLen) {
        size_t chunkLen = 0;
        if (seq == 0) {
            chunkBuf[0] = FRAME_START_MARKER;
            chunkBuf[1] = 0;
            chunkBuf[2] = static_cast<uint8_t>(totalLen & 0xFF);
            chunkBuf[3] = static_cast<uint8_t>((totalLen >> 8) & 0xFF);
            const size_t avail = maxChunk - 4;
            const size_t copyN = (totalLen - offset < avail) ? (totalLen - offset) : avail;
            memcpy(chunkBuf + 4, payload.data() + offset, copyN);
            chunkLen = 4 + copyN;
            offset += copyN;
        } else {
            chunkBuf[0] = FRAME_CONT_MARKER;
            chunkBuf[1] = seq;
            const size_t avail = maxChunk - 2;
            const size_t copyN = (totalLen - offset < avail) ? (totalLen - offset) : avail;
            memcpy(chunkBuf + 2, payload.data() + offset, copyN);
            chunkLen = 2 + copyN;
            offset += copyN;
        }
        seq++;

        s_txChar->setValue(chunkBuf, chunkLen);
        s_txChar->notify();
        if (offset < totalLen) {
            delay(15); // Gentle pacing so mobile BLE stacks never drop notifications
        }
    }
}

void sendSimpleStatus(uint8_t cmd, uint8_t status) {
    std::vector<uint8_t> resp;
    resp.push_back(static_cast<uint8_t>(cmd | RESP_FLAG));
    resp.push_back(status);
    sendFramedResponse(resp);
}

class ServerCallbacks : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo) override {
        (void)pServer;
        portENTER_CRITICAL(&s_mux);
        s_connected = true;
        s_connHandle = connInfo.getConnHandle();
        s_connChanged = true;
        s_rxExpected = 0;
        s_rxReceived = 0;
        s_rxNextSeq = 0;
        portEXIT_CRITICAL(&s_mux);
    }

    void onDisconnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo, int reason) override {
        (void)connInfo;
        (void)reason;
        portENTER_CRITICAL(&s_mux);
        s_connected = false;
        s_connChanged = true;
        s_rxExpected = 0;
        s_rxReceived = 0;
        s_rxNextSeq = 0;
        portEXIT_CRITICAL(&s_mux);

        if (s_active && !s_exitRequested && pServer) {
            NimBLEDevice::startAdvertising();
        }
    }
};

class RxCallbacks : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* pCharacteristic, NimBLEConnInfo& connInfo) override {
        (void)connInfo;
        std::string val = pCharacteristic->getValue();
        if (val.size() < 2) return;

        const uint8_t* data = reinterpret_cast<const uint8_t*>(val.data());
        const size_t len = val.size();

        portENTER_CRITICAL(&s_mux);
        const uint8_t marker = data[0];
        const uint8_t seq = data[1];

        if (marker == FRAME_START_MARKER && seq == 0 && len >= 4) {
            const uint16_t totalLen = readU16LE(data + 2);
            if (totalLen > 0 && totalLen <= MAX_FRAME_SIZE) {
                s_rxExpected = totalLen;
                s_rxReceived = 0;
                s_rxNextSeq = 1;
                const size_t bodyLen = len - 4;
                if (bodyLen <= totalLen) {
                    memcpy(s_rxAccum, data + 4, bodyLen);
                    s_rxReceived = static_cast<uint16_t>(bodyLen);
                } else {
                    s_rxExpected = 0;
                }
            }
        } else if (marker == FRAME_CONT_MARKER && s_rxExpected > 0 && seq == s_rxNextSeq) {
            const size_t bodyLen = len - 2;
            if (s_rxReceived + bodyLen <= s_rxExpected) {
                memcpy(s_rxAccum + s_rxReceived, data + 2, bodyLen);
                s_rxReceived += static_cast<uint16_t>(bodyLen);
                s_rxNextSeq++;
            } else {
                s_rxExpected = 0;
                s_rxReceived = 0;
            }
        }

        if (s_rxExpected > 0 && s_rxReceived == s_rxExpected && !s_hasPendingFrame) {
            s_pendingFrame.assign(s_rxAccum, s_rxAccum + s_rxExpected);
            s_hasPendingFrame = true;
            s_rxExpected = 0;
            s_rxReceived = 0;
        }
        portEXIT_CRITICAL(&s_mux);
    }
};

ServerCallbacks s_serverCbs;
RxCallbacks     s_rxCbs;

void handleFrame(const std::vector<uint8_t>& frame) {
    if (frame.empty()) return;
    const uint8_t cmd = frame[0];
    const uint8_t* body = frame.data() + 1;
    const size_t bodyLen = frame.size() - 1;

    s_activity = true;

    // CMD_AUTH is always allowed
    if (cmd == CMD_AUTH) {
        if (bodyLen != BLE_PIN_LENGTH) {
            sendSimpleStatus(CMD_AUTH, STATUS_INVALID_PARAM);
            return;
        }

        // Constant-time comparison
        uint8_t diff = 0;
        for (size_t i = 0; i < BLE_PIN_LENGTH; ++i) {
            diff |= static_cast<uint8_t>(body[i] ^ static_cast<uint8_t>(s_pin[i]));
        }

        if (diff == 0) {
            s_authenticated = true;
            s_failedAttempts = 0;
            setStatus("Verified!");

            std::vector<uint8_t> resp;
            resp.push_back(static_cast<uint8_t>(CMD_AUTH | RESP_FLAG));
            resp.push_back(STATUS_OK);
            resp.push_back(FW_VERSION_MAJOR);
            resp.push_back(FW_VERSION_MINOR);
            appendU64LE(resp, RtcClock::getEpoch());
            resp.push_back(PowerManager::readBatteryPercent());
            resp.push_back(static_cast<uint8_t>(Storage::count()));
            sendFramedResponse(resp);
        } else {
            s_authenticated = false;
            s_failedAttempts++;
            if (s_failedAttempts >= BLE_MAX_PIN_ATTEMPTS) {
                generateNewPin();
                setStatus("New PIN!");
                sendSimpleStatus(CMD_AUTH, STATUS_PIN_ROTATED);
                delay(80);
                if (s_server && s_connected) {
                    s_server->disconnect(s_connHandle);
                }
            } else {
                setStatus("Wrong PIN");
                sendSimpleStatus(CMD_AUTH, STATUS_BAD_PIN);
            }
        }
        return;
    }

    // All other commands require PIN verification
    if (!s_authenticated) {
        sendSimpleStatus(cmd, STATUS_UNAUTHORIZED);
        return;
    }

    switch (cmd) {
        case CMD_SET_TIME: {
            if (bodyLen < 8) {
                sendSimpleStatus(cmd, STATUS_INVALID_PARAM);
                return;
            }
            const uint64_t epoch = readU64LE(body);
            const bool ok = RtcClock::setEpoch(epoch);
            std::vector<uint8_t> resp;
            resp.push_back(static_cast<uint8_t>(CMD_SET_TIME | RESP_FLAG));
            resp.push_back(ok ? STATUS_OK : STATUS_INVALID_PARAM);
            appendU64LE(resp, RtcClock::getEpoch());
            sendFramedResponse(resp);
            if (ok) setStatus("Time Synced");
            break;
        }

        case CMD_LIST: {
            std::vector<uint8_t> resp;
            resp.push_back(static_cast<uint8_t>(CMD_LIST | RESP_FLAG));
            resp.push_back(STATUS_OK);
            const size_t n = Storage::count();
            resp.push_back(static_cast<uint8_t>(n));
            for (size_t i = 0; i < n; ++i) {
                const TotpAccount* acc = Storage::get(i);
                if (!acc) continue;
                appendU16LE(resp, acc->id);
                resp.push_back(acc->digits);
                resp.push_back(acc->period);
                resp.push_back(static_cast<uint8_t>(acc->algo));
                const uint8_t tLen = static_cast<uint8_t>(strlen(acc->title));
                resp.push_back(tLen);
                resp.insert(resp.end(), acc->title, acc->title + tLen);
            }
            sendFramedResponse(resp);
            break;
        }

        case CMD_UPSERT: {
            // [id:2][digits:1][period:1][algo:1][titleLen:1][title][secretLen:1][secret][bmpLen:2][bmp]
            if (bodyLen < 9) {
                sendSimpleStatus(cmd, STATUS_INVALID_PARAM);
                return;
            }
            size_t pos = 0;
            const uint16_t id = readU16LE(body + pos); pos += 2;
            const uint8_t digits = body[pos++];
            const uint8_t period = body[pos++];
            const uint8_t algoVal = body[pos++];
            const uint8_t titleLen = body[pos++];
            if (titleLen > MAX_TITLE_UTF8_LEN || pos + titleLen + 1 > bodyLen) {
                sendSimpleStatus(cmd, STATUS_INVALID_PARAM);
                return;
            }
            char title[MAX_TITLE_UTF8_LEN + 1];
            memcpy(title, body + pos, titleLen);
            title[titleLen] = '\0';
            pos += titleLen;

            const uint8_t secretLen = body[pos++];
            if (secretLen > MAX_SECRET_RAW_LEN || pos + secretLen + 2 > bodyLen) {
                sendSimpleStatus(cmd, STATUS_INVALID_PARAM);
                return;
            }
            const uint8_t* secretPtr = (secretLen > 0) ? (body + pos) : nullptr;
            pos += secretLen;

            const uint16_t bmpLen = readU16LE(body + pos); pos += 2;
            if ((bmpLen != 0 && bmpLen != TITLE_BMP_BYTES) || pos + bmpLen > bodyLen) {
                sendSimpleStatus(cmd, STATUS_INVALID_PARAM);
                return;
            }
            const uint8_t* bmpPtr = (bmpLen > 0) ? (body + pos) : nullptr;

            const TotpAlgo algo = (algoVal <= 2) ? static_cast<TotpAlgo>(algoVal) : TotpAlgo::SHA1;
            uint8_t status = STATUS_OK;
            const uint16_t assignedId = Storage::upsertAccount(
                id, title, secretPtr, secretLen, digits, period, algo, bmpPtr, bmpLen, status
            );

            std::vector<uint8_t> resp;
            resp.push_back(static_cast<uint8_t>(CMD_UPSERT | RESP_FLAG));
            resp.push_back(status);
            appendU16LE(resp, assignedId);
            resp.push_back(static_cast<uint8_t>(Storage::count()));
            sendFramedResponse(resp);

            if (status == STATUS_OK) setStatus("Account Saved");
            break;
        }

        case CMD_DELETE: {
            if (bodyLen < 2) {
                sendSimpleStatus(cmd, STATUS_INVALID_PARAM);
                return;
            }
            const uint16_t id = readU16LE(body);
            const bool ok = Storage::deleteAccount(id);
            std::vector<uint8_t> resp;
            resp.push_back(static_cast<uint8_t>(CMD_DELETE | RESP_FLAG));
            resp.push_back(ok ? STATUS_OK : STATUS_NOT_FOUND);
            resp.push_back(static_cast<uint8_t>(Storage::count()));
            sendFramedResponse(resp);
            if (ok) setStatus("Deleted");
            break;
        }

        case CMD_REORDER: {
            if (bodyLen < 1) {
                sendSimpleStatus(cmd, STATUS_INVALID_PARAM);
                return;
            }
            const uint8_t cnt = body[0];
            if (bodyLen < 1 + static_cast<size_t>(cnt) * 2) {
                sendSimpleStatus(cmd, STATUS_INVALID_PARAM);
                return;
            }
            std::vector<uint16_t> ids;
            ids.reserve(cnt);
            for (uint8_t i = 0; i < cnt; ++i) {
                ids.push_back(readU16LE(body + 1 + i * 2));
            }
            const bool ok = Storage::reorderAccounts(ids.data(), ids.size());
            sendSimpleStatus(cmd, ok ? STATUS_OK : STATUS_INVALID_PARAM);
            if (ok) setStatus("Reordered");
            break;
        }

        case CMD_EXIT_BLE: {
            sendSimpleStatus(cmd, STATUS_OK);
            s_exitRequested = true;
            s_exitDelayStartMs = millis();
            setStatus("Closing BLE...");
            break;
        }

        case CMD_CLEAR_ALL: {
            if (bodyLen < 2 || body[0] != 0xDE || body[1] != 0xAD) {
                sendSimpleStatus(cmd, STATUS_INVALID_PARAM);
                return;
            }
            Storage::clearAll();
            sendSimpleStatus(cmd, STATUS_OK);
            setStatus("Cleared All");
            break;
        }

        default:
            sendSimpleStatus(cmd, STATUS_INVALID_PARAM);
            break;
    }
}

} // namespace

void start() {
    if (s_active) return;

    generateNewPin();
    s_authenticated = false;
    s_connected = false;
    s_connChanged = false;
    s_exitRequested = false;
    s_hasPendingFrame = false;
    s_pendingFrame.clear();
    setStatus("Waiting...");

    NimBLEDevice::init(BLE_DEVICE_NAME);
    NimBLEDevice::setMTU(247);
    NimBLEDevice::setPower(ESP_PWR_LVL_P3);

    s_server = NimBLEDevice::createServer();
    s_server->setCallbacks(&s_serverCbs);

    NimBLEService* service = s_server->createService(BLE_SERVICE_UUID);
    s_rxChar = service->createCharacteristic(
        BLE_CHAR_RX_UUID,
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR
    );
    s_rxChar->setCallbacks(&s_rxCbs);

    s_txChar = service->createCharacteristic(
        BLE_CHAR_TX_UUID,
        NIMBLE_PROPERTY::NOTIFY
    );

    s_server->start();

    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    adv->addServiceUUID(BLE_SERVICE_UUID);
    adv->setName(BLE_DEVICE_NAME);
    adv->enableScanResponse(true);
    adv->start();

    s_active = true;
}

void stop() {
    if (!s_active) return;
    s_active = false;

    NimBLEDevice::stopAdvertising();
    if (s_server && s_connected) {
        s_server->disconnect(s_connHandle);
        delay(60);
    }
    NimBLEDevice::deinit(true);
    s_server = nullptr;
    s_txChar = nullptr;
    s_rxChar = nullptr;
    s_connected = false;
    s_authenticated = false;
}

void poll(UiStatus& outStatus) {
    outStatus.dirty = false;
    outStatus.exitRequested = false;
    outStatus.activityOccurred = false;

    if (!s_active) return;

    // Handle connect/disconnect UI transitions
    bool connChanged = false;
    bool nowConnected = false;
    portENTER_CRITICAL(&s_mux);
    if (s_connChanged) {
        connChanged = true;
        nowConnected = s_connected;
        s_connChanged = false;
    }
    portEXIT_CRITICAL(&s_mux);

    if (connChanged) {
        s_activity = true;
        if (nowConnected) {
            s_authenticated = false;
            setStatus("Enter PIN...");
        } else {
            s_authenticated = false;
            setStatus("Waiting...");
        }
    }

    // Pop any completed incoming command frame and handle on main thread
    std::vector<uint8_t> frame;
    bool gotFrame = false;
    portENTER_CRITICAL(&s_mux);
    if (s_hasPendingFrame) {
        frame.swap(s_pendingFrame);
        s_hasPendingFrame = false;
        gotFrame = true;
    }
    portEXIT_CRITICAL(&s_mux);

    if (gotFrame) {
        handleFrame(frame);
    }

    if (s_exitRequested && (millis() - s_exitDelayStartMs >= 200)) {
        outStatus.exitRequested = true;
    }

    if (s_uiDirty) {
        strncpy(outStatus.pin, s_pin, sizeof(outStatus.pin) - 1);
        strncpy(outStatus.statusText, s_statusText, sizeof(outStatus.statusText) - 1);
        outStatus.dirty = true;
        s_uiDirty = false;
    }

    if (s_activity) {
        outStatus.activityOccurred = true;
        s_activity = false;
    }
}

const char* currentPin() {
    return s_pin;
}

} // namespace BleConfig
