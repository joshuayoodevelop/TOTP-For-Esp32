#pragma once

#include <stdint.h>

// BLE Device Name & Custom GATT UUIDs
constexpr const char* BLE_DEVICE_NAME   = "TOTP-ESP32";
constexpr const char* BLE_SERVICE_UUID  = "19b10000-e8f2-537e-4f6c-d104768a1214";
constexpr const char* BLE_CHAR_RX_UUID  = "19b10001-e8f2-537e-4f6c-d104768a1214"; // Client -> ESP32 (Write)
constexpr const char* BLE_CHAR_TX_UUID  = "19b10002-e8f2-537e-4f6c-d104768a1214"; // ESP32 -> Client (Notify)

// Chunked transport framing markers
// Start chunk: [0xAA][seq=0][totalLen_lo][totalLen_hi][data...]
// Cont  chunk: [0x55][seq=N][data...]
constexpr uint8_t FRAME_START_MARKER = 0xAA;
constexpr uint8_t FRAME_CONT_MARKER  = 0x55;
constexpr uint16_t MAX_FRAME_SIZE    = 2048;

// Request command IDs (Client -> ESP32)
constexpr uint8_t CMD_AUTH           = 0x01;
constexpr uint8_t CMD_SET_TIME       = 0x02;
constexpr uint8_t CMD_LIST           = 0x03;
constexpr uint8_t CMD_UPSERT         = 0x04;
constexpr uint8_t CMD_DELETE         = 0x05;
constexpr uint8_t CMD_REORDER        = 0x06;
constexpr uint8_t CMD_EXIT_BLE       = 0x07;
constexpr uint8_t CMD_CLEAR_ALL      = 0x08;

// Response mask (respId = cmdId | 0x80)
constexpr uint8_t RESP_FLAG          = 0x80;

// Status codes
constexpr uint8_t STATUS_OK             = 0x00;
constexpr uint8_t STATUS_UNAUTHORIZED   = 0x01;
constexpr uint8_t STATUS_BAD_PIN        = 0x02;
constexpr uint8_t STATUS_PIN_ROTATED    = 0x03;
constexpr uint8_t STATUS_INVALID_PARAM  = 0x04;
constexpr uint8_t STATUS_STORAGE_FULL   = 0x05;
constexpr uint8_t STATUS_NOT_FOUND      = 0x06;
constexpr uint8_t STATUS_INTERNAL_ERR   = 0x07;

// Session PIN security
constexpr uint8_t BLE_PIN_LENGTH        = 6;
constexpr uint8_t BLE_MAX_PIN_ATTEMPTS  = 5;
