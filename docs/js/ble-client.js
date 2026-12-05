// Web Bluetooth GATT Client matching firmware/include/protocol.h
// Handles chunked transport framing (works on any BLE MTU from 23 to 517 bytes).

export const BLE_SERVICE_UUID = '19b10000-e8f2-537e-4f6c-d104768a1214';
export const BLE_CHAR_RX_UUID = '19b10001-e8f2-537e-4f6c-d104768a1214';
export const BLE_CHAR_TX_UUID = '19b10002-e8f2-537e-4f6c-d104768a1214';

const FRAME_START_MARKER = 0xaa;
const FRAME_CONT_MARKER = 0x55;

const CMD_AUTH = 0x01;
const CMD_SET_TIME = 0x02;
const CMD_LIST = 0x03;
const CMD_UPSERT = 0x04;
const CMD_DELETE = 0x05;
const CMD_REORDER = 0x06;
const CMD_EXIT_BLE = 0x07;
const CMD_CLEAR_ALL = 0x08;
const RESP_FLAG = 0x80;

export const STATUS = {
  OK: 0x00,
  UNAUTHORIZED: 0x01,
  BAD_PIN: 0x02,
  PIN_ROTATED: 0x03,
  INVALID_PARAM: 0x04,
  STORAGE_FULL: 0x05,
  NOT_FOUND: 0x06,
  INTERNAL_ERR: 0x07,
};

const encoder = new TextEncoder();
const decoder = new TextDecoder('utf-8');

function readU16LE(buf, off) {
  return buf[off] | (buf[off + 1] << 8);
}

function readU64LE(buf, off) {
  let v = 0n;
  for (let i = 7; i >= 0; i--) {
    v = (v << 8n) | BigInt(buf[off + i]);
  }
  return Number(v);
}

function writeU16LE(arr, val) {
  arr.push(val & 0xff, (val >> 8) & 0xff);
}

function writeU64LE(arr, num) {
  let v = BigInt(Math.floor(num));
  for (let i = 0; i < 8; i++) {
    arr.push(Number(v & 0xffn));
    v >>= 8n;
  }
}

export class TotpBleClient {
  constructor(onDisconnect) {
    this.device = null;
    this.server = null;
    this.rxChar = null;
    this.txChar = null;
    this.onDisconnect = onDisconnect || (() => {});

    this._rxBuf = null;
    this._rxExpected = 0;
    this._rxReceived = 0;
    this._rxNextSeq = 0;
    this._pendingResolve = null;
    this._pendingReject = null;
    this._pendingTimer = null;
    this._writeChunkSize = 100;
    this._boundOnNotify = (e) => this._handleNotify(e);
    this._boundOnDisc = () => this._handleDisconnect();
  }

  static isSupported() {
    return typeof navigator !== 'undefined' && !!navigator.bluetooth;
  }

  get isConnected() {
    return !!(this.device && this.device.gatt && this.device.gatt.connected);
  }

  async connect() {
    if (!TotpBleClient.isSupported()) {
      throw new Error('이 브라우저는 Web Bluetooth를 지원하지 않습니다.');
    }

    this.device = await navigator.bluetooth.requestDevice({
      filters: [{ services: [BLE_SERVICE_UUID] }, { namePrefix: 'TOTP-ESP32' }],
      optionalServices: [BLE_SERVICE_UUID],
    });
    this.device.addEventListener('gattserverdisconnected', this._boundOnDisc);

    this.server = await this.device.gatt.connect();
    const service = await this.server.getPrimaryService(BLE_SERVICE_UUID);
    this.rxChar = await service.getCharacteristic(BLE_CHAR_RX_UUID);
    this.txChar = await service.getCharacteristic(BLE_CHAR_TX_UUID);

    await this.txChar.startNotifications();
    this.txChar.addEventListener('characteristicvaluechanged', this._boundOnNotify);
    this._writeChunkSize = 100;
  }

  disconnect() {
    if (this.txChar) {
      try {
        this.txChar.removeEventListener('characteristicvaluechanged', this._boundOnNotify);
      } catch {}
    }
    if (this.device) {
      try {
        this.device.removeEventListener('gattserverdisconnected', this._boundOnDisc);
      } catch {}
      if (this.device.gatt && this.device.gatt.connected) {
        this.device.gatt.disconnect();
      }
    }
    this._resetPending(new Error('연결이 종료되었습니다.'));
    this.device = null;
    this.server = null;
    this.rxChar = null;
    this.txChar = null;
  }

  _handleDisconnect() {
    this._resetPending(new Error('기기와 블루투스 연결이 끊어졌습니다.'));
    this.onDisconnect();
  }

  _resetPending(err) {
    if (this._pendingTimer) {
      clearTimeout(this._pendingTimer);
      this._pendingTimer = null;
    }
    if (this._pendingReject && err) {
      const rej = this._pendingReject;
      this._pendingResolve = null;
      this._pendingReject = null;
      rej(err);
    }
    this._rxBuf = null;
    this._rxExpected = 0;
    this._rxReceived = 0;
  }

  _handleNotify(event) {
    const dv = event.target.value;
    const data = new Uint8Array(dv.buffer, dv.byteOffset, dv.byteLength);
    if (data.length < 2) return;

    const marker = data[0];
    const seq = data[1];

    if (marker === FRAME_START_MARKER && seq === 0 && data.length >= 4) {
      const totalLen = readU16LE(data, 2);
      if (totalLen === 0 || totalLen > 4096) return;
      this._rxBuf = new Uint8Array(totalLen);
      this._rxExpected = totalLen;
      this._rxReceived = 0;
      this._rxNextSeq = 1;
      const body = data.subarray(4);
      this._rxBuf.set(body.subarray(0, totalLen), 0);
      this._rxReceived = Math.min(body.length, totalLen);
    } else if (marker === FRAME_CONT_MARKER && this._rxBuf && seq === this._rxNextSeq) {
      const body = data.subarray(2);
      const copyLen = Math.min(body.length, this._rxExpected - this._rxReceived);
      this._rxBuf.set(body.subarray(0, copyLen), this._rxReceived);
      this._rxReceived += copyLen;
      this._rxNextSeq++;
    }

    if (this._rxBuf && this._rxReceived === this._rxExpected) {
      const complete = this._rxBuf;
      this._rxBuf = null;
      this._rxExpected = 0;
      this._rxReceived = 0;

      if (this._pendingResolve) {
        const res = this._pendingResolve;
        clearTimeout(this._pendingTimer);
        this._pendingTimer = null;
        this._pendingResolve = null;
        this._pendingReject = null;
        res(complete);
      }
    }
  }

  async _writeRawChunk(chunk) {
    if (this.rxChar.writeValueWithResponse) {
      await this.rxChar.writeValueWithResponse(chunk);
    } else {
      await this.rxChar.writeValue(chunk);
    }
  }

  async _sendCommand(cmd, bodyBytes = [], timeoutMs = 8000) {
    if (!this.isConnected || !this.rxChar) {
      throw new Error('기기가 연결되어 있지 않습니다.');
    }

    const payload = new Uint8Array(1 + bodyBytes.length);
    payload[0] = cmd;
    payload.set(bodyBytes, 1);

    const responsePromise = new Promise((resolve, reject) => {
      this._pendingResolve = resolve;
      this._pendingReject = reject;
      this._pendingTimer = setTimeout(() => {
        this._pendingResolve = null;
        this._pendingReject = null;
        reject(new Error('기기 응답 시간 초과 (다시 시도해 주세요)'));
      }, timeoutMs);
    });

    const transmit = async (maxChunk) => {
      let offset = 0;
      let seq = 0;
      while (offset < payload.length) {
        let chunk;
        if (seq === 0) {
          const avail = maxChunk - 4;
          const slice = payload.subarray(offset, offset + avail);
          chunk = new Uint8Array(4 + slice.length);
          chunk[0] = FRAME_START_MARKER;
          chunk[1] = 0;
          chunk[2] = payload.length & 0xff;
          chunk[3] = (payload.length >> 8) & 0xff;
          chunk.set(slice, 4);
          offset += slice.length;
        } else {
          const avail = maxChunk - 2;
          const slice = payload.subarray(offset, offset + avail);
          chunk = new Uint8Array(2 + slice.length);
          chunk[0] = FRAME_CONT_MARKER;
          chunk[1] = seq;
          chunk.set(slice, 2);
          offset += slice.length;
        }
        seq++;
        await this._writeRawChunk(chunk);
      }
    };

    try {
      await transmit(this._writeChunkSize);
    } catch (err) {
      // Fallback to minimum BLE 20-byte ATT payload if adapter has small MTU
      if (this._writeChunkSize > 20) {
        this._writeChunkSize = 20;
        await transmit(20);
      } else {
        this._resetPending(err);
        throw err;
      }
    }

    const resp = await responsePromise;
    if (resp.length < 2 || resp[0] !== (cmd | RESP_FLAG)) {
      throw new Error('예상치 못한 BLE 응답 패킷입니다.');
    }
    return resp;
  }

  async authenticate(pin6) {
    const pinBytes = encoder.encode(pin6.trim());
    const resp = await this._sendCommand(CMD_AUTH, pinBytes);
    const status = resp[1];
    if (status === STATUS.OK && resp.length >= 14) {
      return {
        status,
        fwMajor: resp[2],
        fwMinor: resp[3],
        rtcEpoch: readU64LE(resp, 4),
        batteryPct: resp[12],
        accountCount: resp[13],
      };
    }
    return { status };
  }

  async setTime(unixEpochSec) {
    const body = [];
    writeU64LE(body, unixEpochSec);
    const resp = await this._sendCommand(CMD_SET_TIME, body);
    if (resp[1] !== STATUS.OK) {
      throw new Error('RTC 시간 동기화에 실패했습니다.');
    }
    return { rtcEpoch: resp.length >= 10 ? readU64LE(resp, 2) : unixEpochSec };
  }

  async listAccounts() {
    const resp = await this._sendCommand(CMD_LIST, []);
    if (resp[1] !== STATUS.OK) {
      throw new Error(`계정 목록 조회 실패 (code ${resp[1]})`);
    }
    const count = resp[2];
    let pos = 3;
    const list = [];
    for (let i = 0; i < count && pos + 6 <= resp.length; i++) {
      const id = readU16LE(resp, pos);
      pos += 2;
      const digits = resp[pos++];
      const period = resp[pos++];
      const algo = resp[pos++];
      const titleLen = resp[pos++];
      const title = decoder.decode(resp.subarray(pos, pos + titleLen));
      pos += titleLen;
      list.push({ id, digits, period, algo, title });
    }
    return list;
  }

  async upsertAccount({ id = 0, title, secretBytes = new Uint8Array(0), digits = 6, period = 30, algo = 0, bitmapBytes = new Uint8Array(0) }) {
    let titleBytes = encoder.encode(title.trim());
    if (titleBytes.length > 64) {
      titleBytes = titleBytes.subarray(0, 64);
    }

    const body = [];
    writeU16LE(body, id);
    body.push(digits === 8 ? 8 : 6);
    body.push(period === 60 ? 60 : 30);
    body.push(algo & 0xff);
    body.push(titleBytes.length);
    for (const b of titleBytes) body.push(b);
    body.push(secretBytes.length);
    for (const b of secretBytes) body.push(b);
    writeU16LE(body, bitmapBytes.length);
    for (const b of bitmapBytes) body.push(b);

    const resp = await this._sendCommand(CMD_UPSERT, body, 12000);
    if (resp[1] !== STATUS.OK) {
      if (resp[1] === STATUS.STORAGE_FULL) {
        throw new Error('저장 공간이 가득 찼습니다 (최대 40개).');
      }
      throw new Error(`계정 저장 실패 (code ${resp[1]})`);
    }
    return {
      id: readU16LE(resp, 2),
      totalCount: resp[4],
    };
  }

  async deleteAccount(id) {
    const body = [];
    writeU16LE(body, id);
    const resp = await this._sendCommand(CMD_DELETE, body);
    if (resp[1] !== STATUS.OK) {
      throw new Error(`계정 삭제 실패 (code ${resp[1]})`);
    }
    return { totalCount: resp[2] };
  }

  async reorderAccounts(ids) {
    const body = [ids.length];
    for (const id of ids) writeU16LE(body, id);
    const resp = await this._sendCommand(CMD_REORDER, body);
    if (resp[1] !== STATUS.OK) {
      throw new Error(`순서 변경 실패 (code ${resp[1]})`);
    }
  }

  async exitBle() {
    try {
      await this._sendCommand(CMD_EXIT_BLE, [], 3000);
    } catch {
      // Device closes BLE immediately after ACK
    }
    this.disconnect();
  }

  async clearAll() {
    const resp = await this._sendCommand(CMD_CLEAR_ALL, [0xde, 0xad]);
    if (resp[1] !== STATUS.OK) {
      throw new Error(`전체 초기화 실패 (code ${resp[1]})`);
    }
  }
}
