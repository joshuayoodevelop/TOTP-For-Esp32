// Pure-JS RFC 4648 Base32, single otpauth://totp/ URI parser,
// and Google Authenticator otpauth-migration://offline?data=... Protobuf decoder.
// Zero external dependencies; works in both browser ES modules and Node.js.

const BASE32_ALPHABET = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567';

export function decodeBase32(input) {
  if (typeof input !== 'string') {
    throw new Error('Base32 입력이 문자열이 아닙니다.');
  }
  const cleaned = input.toUpperCase().replace(/[\s\-=]/g, '');
  if (cleaned.length === 0) {
    throw new Error('시크릿 키가 비어 있습니다.');
  }

  let buffer = 0;
  let bitsLeft = 0;
  const out = [];

  for (let i = 0; i < cleaned.length; i++) {
    const val = BASE32_ALPHABET.indexOf(cleaned[i]);
    if (val === -1) {
      throw new Error(`유효하지 않은 Base32 문자: "${cleaned[i]}"`);
    }
    buffer = (buffer << 5) | val;
    bitsLeft += 5;
    if (bitsLeft >= 8) {
      bitsLeft -= 8;
      out.push((buffer >>> bitsLeft) & 0xff);
    }
  }

  if (out.length === 0 || out.length > 64) {
    throw new Error(`시크릿 길이 오류 (${out.length} bytes, 허용: 1~64)`);
  }
  return new Uint8Array(out);
}

export function encodeBase32(bytes) {
  let out = '';
  let buffer = 0;
  let bitsLeft = 0;
  for (let i = 0; i < bytes.length; i++) {
    buffer = (buffer << 8) | bytes[i];
    bitsLeft += 8;
    while (bitsLeft >= 5) {
      bitsLeft -= 5;
      out += BASE32_ALPHABET[(buffer >>> bitsLeft) & 0x1f];
    }
  }
  if (bitsLeft > 0) {
    out += BASE32_ALPHABET[(buffer << (5 - bitsLeft)) & 0x1f];
  }
  return out;
}

function normalizeAlgoString(str) {
  const s = (str || 'SHA1').toUpperCase().replace(/[^A-Z0-9]/g, '');
  if (s === 'SHA256') return 1;
  if (s === 'SHA512') return 2;
  return 0; // SHA1 default
}

export function algoToName(algo) {
  if (algo === 1) return 'SHA256';
  if (algo === 2) return 'SHA512';
  return 'SHA1';
}

function makeShortTitle(issuer, name) {
  const cleanIssuer = (issuer || '').trim();
  let cleanName = (name || '').trim();

  // Strip redundant "Issuer:" prefix from label
  if (cleanIssuer && cleanName.toLowerCase().startsWith(cleanIssuer.toLowerCase() + ':')) {
    cleanName = cleanName.slice(cleanIssuer.length + 1).trim();
  }

  if (cleanIssuer && cleanName) {
    // Prefer compact title that fits cleanly on a 1.54" e-Paper
    const userPart = cleanName.includes('@') ? cleanName.split('@')[0] : cleanName;
    const combined = `${cleanIssuer} (${userPart})`;
    return combined.length <= 24 ? combined : cleanIssuer;
  }
  return cleanIssuer || cleanName || 'TOTP';
}

export function parseOtpAuthUri(uri) {
  let url;
  try {
    url = new URL(uri.trim());
  } catch {
    throw new Error('올바른 otpauth:// URI 형식이 아닙니다.');
  }

  if (url.protocol !== 'otpauth:') {
    throw new Error('otpauth:// URI가 아닙니다.');
  }

  const type = url.host.toLowerCase();
  if (type !== 'totp') {
    throw new Error(`지원하지 않는 OTP 타입입니다: ${type.toUpperCase()} (TOTP만 지원)`);
  }

  const rawLabel = decodeURIComponent(url.pathname.replace(/^\/+/, ''));
  let labelIssuer = '';
  let labelAccount = rawLabel;
  const colonIdx = rawLabel.indexOf(':');
  if (colonIdx >= 0) {
    labelIssuer = rawLabel.slice(0, colonIdx).trim();
    labelAccount = rawLabel.slice(colonIdx + 1).trim();
  }

  const params = url.searchParams;
  const secretStr = params.get('secret');
  if (!secretStr) {
    throw new Error('QR 코드에 secret 파라미터가 없습니다.');
  }

  const secretBytes = decodeBase32(secretStr);
  const issuer = (params.get('issuer') || labelIssuer).trim();
  const digitsRaw = parseInt(params.get('digits') || '6', 10);
  const digits = digitsRaw === 8 ? 8 : 6;
  const periodRaw = parseInt(params.get('period') || '30', 10);
  const period = periodRaw === 60 ? 60 : 30;
  const algo = normalizeAlgoString(params.get('algorithm'));

  return {
    title: makeShortTitle(issuer, labelAccount),
    issuer,
    accountName: labelAccount,
    secretBytes,
    digits,
    period,
    algo,
  };
}

// ============================================================================
// Pure-JS Protobuf Wire Decoder for Google Authenticator Migration Payload
// ============================================================================

function base64ToBytes(b64) {
  // Handle URL-safe base64 and missing padding
  let norm = b64.trim().replace(/-/g, '+').replace(/_/g, '/').replace(/\s/g, '');
  while (norm.length % 4 !== 0) norm += '=';

  if (typeof atob === 'function') {
    const bin = atob(norm);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
  }
  // Node.js fallback
  return new Uint8Array(Buffer.from(norm, 'base64'));
}

function readVarint(bytes, pos) {
  let result = 0n;
  let shift = 0n;
  let idx = pos;
  while (idx < bytes.length) {
    const b = bytes[idx++];
    result |= BigInt(b & 0x7f) << shift;
    if ((b & 0x80) === 0) {
      return { value: Number(result), nextPos: idx };
    }
    shift += 7n;
    if (shift > 63n) throw new Error('Protobuf varint overflow');
  }
  throw new Error('Unexpected EOF while reading Protobuf varint');
}

function skipWireField(bytes, pos, wireType) {
  if (wireType === 0) {
    return readVarint(bytes, pos).nextPos;
  }
  if (wireType === 1) {
    return pos + 8;
  }
  if (wireType === 2) {
    const len = readVarint(bytes, pos);
    return len.nextPos + len.value;
  }
  if (wireType === 5) {
    return pos + 4;
  }
  throw new Error(`Unsupported Protobuf wireType: ${wireType}`);
}

const textDecoder = new TextDecoder('utf-8');

function decodeOtpParameters(bytes) {
  let pos = 0;
  let secretBytes = new Uint8Array(0);
  let name = '';
  let issuer = '';
  let algoEnum = 1;    // 1=SHA1, 2=SHA256, 3=SHA512
  let digitsEnum = 1;  // 1=SIX, 2=EIGHT
  let otpType = 2;     // 1=HOTP, 2=TOTP

  while (pos < bytes.length) {
    const tag = readVarint(bytes, pos);
    pos = tag.nextPos;
    const fieldNum = tag.value >>> 3;
    const wireType = tag.value & 0x07;

    if (fieldNum === 1 && wireType === 2) {
      const len = readVarint(bytes, pos);
      secretBytes = bytes.slice(len.nextPos, len.nextPos + len.value);
      pos = len.nextPos + len.value;
    } else if (fieldNum === 2 && wireType === 2) {
      const len = readVarint(bytes, pos);
      name = textDecoder.decode(bytes.subarray(len.nextPos, len.nextPos + len.value));
      pos = len.nextPos + len.value;
    } else if (fieldNum === 3 && wireType === 2) {
      const len = readVarint(bytes, pos);
      issuer = textDecoder.decode(bytes.subarray(len.nextPos, len.nextPos + len.value));
      pos = len.nextPos + len.value;
    } else if (fieldNum === 4 && wireType === 0) {
      const v = readVarint(bytes, pos);
      algoEnum = v.value;
      pos = v.nextPos;
    } else if (fieldNum === 5 && wireType === 0) {
      const v = readVarint(bytes, pos);
      digitsEnum = v.value;
      pos = v.nextPos;
    } else if (fieldNum === 6 && wireType === 0) {
      const v = readVarint(bytes, pos);
      otpType = v.value;
      pos = v.nextPos;
    } else {
      pos = skipWireField(bytes, pos, wireType);
    }
  }

  let algo = 0;
  if (algoEnum === 2) algo = 1;      // SHA256
  else if (algoEnum === 3) algo = 2; // SHA512

  return {
    isTotp: otpType !== 1, // 2 or unspecified defaults to TOTP
    title: makeShortTitle(issuer, name),
    issuer,
    accountName: name,
    secretBytes,
    digits: digitsEnum === 2 ? 8 : 6,
    period: 30,
    algo,
  };
}

export function parseGoogleMigrationUri(uri) {
  let url;
  try {
    url = new URL(uri.trim());
  } catch {
    throw new Error('올바른 Google Authenticator 내보내기 QR 형식이 아닙니다.');
  }

  if (url.protocol !== 'otpauth-migration:') {
    throw new Error('otpauth-migration:// URI가 아닙니다.');
  }

  const dataParam = url.searchParams.get('data');
  if (!dataParam) {
    throw new Error('내보내기 QR에 data 파라미터가 없습니다.');
  }

  const bytes = base64ToBytes(dataParam);
  let pos = 0;
  const accounts = [];
  let skippedHotp = 0;
  let batchSize = 1;
  let batchIndex = 0;

  while (pos < bytes.length) {
    const tag = readVarint(bytes, pos);
    pos = tag.nextPos;
    const fieldNum = tag.value >>> 3;
    const wireType = tag.value & 0x07;

    if (fieldNum === 1 && wireType === 2) {
      const len = readVarint(bytes, pos);
      const entryBytes = bytes.subarray(len.nextPos, len.nextPos + len.value);
      pos = len.nextPos + len.value;

      const parsed = decodeOtpParameters(entryBytes);
      if (!parsed.isTotp) {
        skippedHotp++;
      } else if (parsed.secretBytes.length > 0 && parsed.secretBytes.length <= 64) {
        accounts.push(parsed);
      }
    } else if (fieldNum === 3 && wireType === 0) {
      const v = readVarint(bytes, pos);
      batchSize = v.value;
      pos = v.nextPos;
    } else if (fieldNum === 4 && wireType === 0) {
      const v = readVarint(bytes, pos);
      batchIndex = v.value;
      pos = v.nextPos;
    } else {
      pos = skipWireField(bytes, pos, wireType);
    }
  }

  if (accounts.length === 0) {
    throw new Error('가져올 수 있는 TOTP 계정이 없습니다.');
  }

  return { accounts, skippedHotp, batchIndex, batchSize };
}

export function parseAnyQrPayload(rawText) {
  const text = (rawText || '').trim();
  if (text.startsWith('otpauth-migration://')) {
    return { kind: 'migration', ...parseGoogleMigrationUri(text) };
  }
  if (text.startsWith('otpauth://')) {
    return { kind: 'single', accounts: [parseOtpAuthUri(text)], skippedHotp: 0, batchIndex: 0, batchSize: 1 };
  }
  throw new Error('TOTP QR 코드(otpauth:// 또는 Google Authenticator 내보내기 QR)가 아닙니다.');
}
