import { TotpBleClient, STATUS } from './ble-client.js';
import { decodeBase32, parseAnyQrPayload, algoToName } from './otpauth-parser.js';
import { renderTitleToBitmap, drawBitmapPreview } from './title-renderer.js';
import { QrScanner } from './qr-scanner.js';

// DOM Elements
const tabBtnBle = document.getElementById('tabBtnBle');
const tabBtnFlash = document.getElementById('tabBtnFlash');
const tabBle = document.getElementById('tabBle');
const tabFlash = document.getElementById('tabFlash');

const bleUnsupportedBanner = document.getElementById('bleUnsupportedBanner');
const connectCard = document.getElementById('connectCard');
const connectedWorkspace = document.getElementById('connectedWorkspace');
const btnConnect = document.getElementById('btnConnect');
const btnSyncTime = document.getElementById('btnSyncTime');
const btnExitBle = document.getElementById('btnExitBle');
const btnDisconnect = document.getElementById('btnDisconnect');

const statBattery = document.getElementById('statBattery');
const statFw = document.getElementById('statFw');
const statRtc = document.getElementById('statRtc');
const accountCountBadge = document.getElementById('accountCountBadge');
const accountsList = document.getElementById('accountsList');
const btnRefreshList = document.getElementById('btnRefreshList');
const btnClearAll = document.getElementById('btnClearAll');

const btnScanCamera = document.getElementById('btnScanCamera');
const btnStopCamera = document.getElementById('btnStopCamera');
const scannerBox = document.getElementById('scannerBox');
const qrVideo = document.getElementById('qrVideo');
const inputQrFile = document.getElementById('inputQrFile');
const btnToggleManual = document.getElementById('btnToggleManual');
const manualForm = document.getElementById('manualForm');
const inTitle = document.getElementById('inTitle');
const inSecret = document.getElementById('inSecret');
const inDigits = document.getElementById('inDigits');
const inPeriod = document.getElementById('inPeriod');
const inAlgo = document.getElementById('inAlgo');
const manualPreviewCanvas = document.getElementById('manualPreviewCanvas');

// Modals
const pinModal = document.getElementById('pinModal');
const pinForm = document.getElementById('pinForm');
const inPin = document.getElementById('inPin');
const pinError = document.getElementById('pinError');
const btnPinCancel = document.getElementById('btnPinCancel');
const btnPinSubmit = document.getElementById('btnPinSubmit');

const importModal = document.getElementById('importModal');
const importSummary = document.getElementById('importSummary');
const importItemsList = document.getElementById('importItemsList');
const btnImportCancel = document.getElementById('btnImportCancel');
const btnImportSave = document.getElementById('btnImportSave');

const renameModal = document.getElementById('renameModal');
const renameForm = document.getElementById('renameForm');
const inRenameTitle = document.getElementById('inRenameTitle');
const renamePreviewCanvas = document.getElementById('renamePreviewCanvas');
const btnRenameCancel = document.getElementById('btnRenameCancel');

const espInstallBtn = document.getElementById('espInstallBtn');
const toastEl = document.getElementById('toast');

// App State
let accounts = [];
let pendingImportAccounts = [];
let renamingAccount = null;
let toastTimer = null;

const ble = new TotpBleClient(() => {
  stopCamera();
  pinModal.classList.add('hidden');
  connectCard.classList.remove('hidden');
  connectedWorkspace.classList.add('hidden');
  showToast('기기 연결이 해제되었습니다.');
});

const scanner = new QrScanner(qrVideo, (rawText) => {
  handleScannedQrText(rawText);
});

// ==================== UTILITIES ====================

function showToast(msg, type = 'info') {
  toastEl.textContent = msg;
  toastEl.className = 'toast';
  if (type === 'error') toastEl.classList.add('toast-error');
  if (type === 'success') toastEl.classList.add('toast-success');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => toastEl.classList.add('hidden'), 3500);
}

function formatEpochLocal(epochSec) {
  if (!epochSec || epochSec < 1704067200) return '미설정';
  const d = new Date(epochSec * 1000);
  return d.toLocaleTimeString('ko-KR', { hour12: false });
}

function updateManualPreview() {
  const bmp = renderTitleToBitmap(inTitle.value || '예시 제목');
  drawBitmapPreview(manualPreviewCanvas, bmp);
}

// ==================== TABS & FLASH MANIFEST ====================

function switchTab(tab) {
  const isBle = tab === 'ble';
  tabBtnBle.classList.toggle('active', isBle);
  tabBtnBle.setAttribute('aria-selected', String(isBle));
  tabBtnFlash.classList.toggle('active', !isBle);
  tabBtnFlash.setAttribute('aria-selected', String(!isBle));
  tabBle.classList.toggle('hidden', !isBle);
  tabFlash.classList.toggle('hidden', isBle);
  if (!isBle) stopCamera();
}

tabBtnBle.addEventListener('click', () => switchTab('ble'));
tabBtnFlash.addEventListener('click', () => switchTab('flash'));

document.querySelectorAll('input[name="boardRev"]').forEach((radio) => {
  radio.addEventListener('change', (e) => {
    const rev = e.target.value === 'v1' ? 'v1' : 'v2';
    espInstallBtn.setAttribute('manifest', `./firmware/manifest_${rev}.json`);
  });
});

// ==================== BLE CONNECT & PIN AUTH ====================

if (!TotpBleClient.isSupported()) {
  bleUnsupportedBanner.classList.remove('hidden');
  btnConnect.disabled = true;
}

btnConnect.addEventListener('click', async () => {
  btnConnect.disabled = true;
  btnConnect.textContent = '연결 중...';
  try {
    await ble.connect();
    inPin.value = '';
    pinError.classList.add('hidden');
    pinModal.classList.remove('hidden');
    setTimeout(() => inPin.focus(), 50);
  } catch (err) {
    if (err && err.name !== 'NotFoundError') {
      showToast(err.message || '블루투스 연결 실패', 'error');
    }
  } finally {
    btnConnect.disabled = !TotpBleClient.isSupported();
    btnConnect.textContent = '블루투스 연결하기';
  }
});

btnPinCancel.addEventListener('click', () => {
  pinModal.classList.add('hidden');
  ble.disconnect();
});

pinForm.addEventListener('submit', async (e) => {
  e.preventDefault();
  const pin = inPin.value.replace(/\D/g, '');
  if (pin.length !== 6) {
    pinError.textContent = '6자리 숫자를 입력하세요.';
    pinError.classList.remove('hidden');
    return;
  }

  btnPinSubmit.disabled = true;
  pinError.classList.add('hidden');
  try {
    const auth = await ble.authenticate(pin);
    if (auth.status === STATUS.OK) {
      pinModal.classList.add('hidden');
      statFw.textContent = `v${auth.fwMajor}.${auth.fwMinor}`;
      statBattery.textContent = `${auth.batteryPct}%`;

      // Automatically sync current UTC time to PCF85063 RTC right after auth
      const nowEpoch = Math.floor(Date.now() / 1000);
      const timeRes = await ble.setTime(nowEpoch);
      statRtc.textContent = formatEpochLocal(timeRes.rtcEpoch);

      connectCard.classList.add('hidden');
      connectedWorkspace.classList.remove('hidden');
      await refreshAccounts();
      showToast('연결 및 RTC 시간 동기화 완료!', 'success');
    } else if (auth.status === STATUS.PIN_ROTATED) {
      pinModal.classList.add('hidden');
      ble.disconnect();
      showToast('PIN 5회 오류로 새 PIN이 발급되었습니다. 다시 연결해 주세요.', 'error');
    } else {
      pinError.textContent = 'PIN이 일치하지 않습니다. 기기 화면을 다시 확인하세요.';
      pinError.classList.remove('hidden');
      inPin.select();
    }
  } catch (err) {
    pinError.textContent = err.message || '인증 중 오류가 발생했습니다.';
    pinError.classList.remove('hidden');
  } finally {
    btnPinSubmit.disabled = false;
  }
});

btnSyncTime.addEventListener('click', async () => {
  try {
    const nowEpoch = Math.floor(Date.now() / 1000);
    const res = await ble.setTime(nowEpoch);
    statRtc.textContent = formatEpochLocal(res.rtcEpoch);
    showToast('기기 RTC 시간이 현재 시각으로 동기화되었습니다.', 'success');
  } catch (err) {
    showToast(err.message, 'error');
  }
});

btnExitBle.addEventListener('click', async () => {
  stopCamera();
  await ble.exitBle();
  connectCard.classList.remove('hidden');
  connectedWorkspace.classList.add('hidden');
  showToast('기기가 OTP 화면으로 복귀했습니다.', 'success');
});

btnDisconnect.addEventListener('click', () => {
  stopCamera();
  ble.disconnect();
});

// ==================== ACCOUNT LIST & MANAGEMENT ====================

async function refreshAccounts() {
  accounts = await ble.listAccounts();
  renderAccountsList();
}

function renderAccountsList() {
  accountCountBadge.textContent = `${accounts.length} / 40`;
  accountsList.innerHTML = '';

  if (accounts.length === 0) {
    const p = document.createElement('p');
    p.className = 'empty-msg';
    p.textContent = '저장된 계정이 없습니다. 위에서 QR을 스캔하거나 수동으로 추가하세요.';
    accountsList.appendChild(p);
    return;
  }

  accounts.forEach((acc, idx) => {
    const row = document.createElement('div');
    row.className = 'account-item';

    const info = document.createElement('div');
    info.className = 'account-info';

    const titleEl = document.createElement('div');
    titleEl.className = 'account-title';
    titleEl.textContent = `${idx + 1}. ${acc.title}`;

    const metaEl = document.createElement('div');
    metaEl.className = 'account-meta';
    metaEl.textContent = `${acc.digits}자리 · ${acc.period}초 · ${algoToName(acc.algo)}`;

    info.appendChild(titleEl);
    info.appendChild(metaEl);

    const actions = document.createElement('div');
    actions.className = 'account-actions';

    const btnUp = document.createElement('button');
    btnUp.className = 'btn btn-ghost btn-sm';
    btnUp.textContent = '▲';
    btnUp.title = '위로';
    btnUp.disabled = idx === 0;
    btnUp.addEventListener('click', () => moveAccount(idx, -1));

    const btnDown = document.createElement('button');
    btnDown.className = 'btn btn-ghost btn-sm';
    btnDown.textContent = '▼';
    btnDown.title = '아래로';
    btnDown.disabled = idx === accounts.length - 1;
    btnDown.addEventListener('click', () => moveAccount(idx, 1));

    const btnRename = document.createElement('button');
    btnRename.className = 'btn btn-secondary btn-sm';
    btnRename.textContent = '이름';
    btnRename.addEventListener('click', () => openRenameModal(acc));

    const btnDel = document.createElement('button');
    btnDel.className = 'btn btn-danger btn-sm';
    btnDel.textContent = '삭제';
    btnDel.addEventListener('click', () => handleDeleteAccount(acc));

    actions.append(btnUp, btnDown, btnRename, btnDel);
    row.append(info, actions);
    accountsList.appendChild(row);
  });
}

async function moveAccount(idx, delta) {
  const target = idx + delta;
  if (target < 0 || target >= accounts.length) return;
  const copy = [...accounts];
  [copy[idx], copy[target]] = [copy[target], copy[idx]];
  try {
    await ble.reorderAccounts(copy.map((a) => a.id));
    accounts = copy;
    renderAccountsList();
  } catch (err) {
    showToast(err.message, 'error');
  }
}

async function handleDeleteAccount(acc) {
  if (!confirm(`"${acc.title}" 계정을 기기에서 삭제할까요?`)) return;
  try {
    await ble.deleteAccount(acc.id);
    await refreshAccounts();
    showToast(`"${acc.title}" 삭제 완료`);
  } catch (err) {
    showToast(err.message, 'error');
  }
}

btnRefreshList.addEventListener('click', async () => {
  try {
    await refreshAccounts();
    showToast('목록을 새로고침했습니다.');
  } catch (err) {
    showToast(err.message, 'error');
  }
});

btnClearAll.addEventListener('click', async () => {
  if (!confirm('기기에 저장된 모든 TOTP 계정을 완전히 삭제할까요?')) return;
  try {
    await ble.clearAll();
    await refreshAccounts();
    showToast('모든 계정이 초기화되었습니다.');
  } catch (err) {
    showToast(err.message, 'error');
  }
});

// ==================== RENAME TITLE MODAL ====================

function openRenameModal(acc) {
  renamingAccount = acc;
  inRenameTitle.value = acc.title;
  drawBitmapPreview(renamePreviewCanvas, renderTitleToBitmap(acc.title));
  renameModal.classList.remove('hidden');
  setTimeout(() => inRenameTitle.focus(), 50);
}

inRenameTitle.addEventListener('input', () => {
  drawBitmapPreview(renamePreviewCanvas, renderTitleToBitmap(inRenameTitle.value || 'TOTP'));
});

btnRenameCancel.addEventListener('click', () => {
  renameModal.classList.add('hidden');
  renamingAccount = null;
});

renameForm.addEventListener('submit', async (e) => {
  e.preventDefault();
  if (!renamingAccount) return;
  const newTitle = inRenameTitle.value.trim();
  if (!newTitle) return;

  try {
    const bmp = renderTitleToBitmap(newTitle);
    // secretBytes empty -> firmware preserves existing stored secret while updating title & bitmap
    await ble.upsertAccount({
      id: renamingAccount.id,
      title: newTitle,
      secretBytes: new Uint8Array(0),
      digits: renamingAccount.digits,
      period: renamingAccount.period,
      algo: renamingAccount.algo,
      bitmapBytes: bmp,
    });
    renameModal.classList.add('hidden');
    renamingAccount = null;
    await refreshAccounts();
    showToast('제목이 수정되었습니다.', 'success');
  } catch (err) {
    showToast(err.message, 'error');
  }
});

// ==================== QR SCANNING (SINGLE + GOOGLE MULTI-QR) ====================

function stopCamera() {
  scanner.stop();
  scannerBox.classList.add('hidden');
}

btnScanCamera.addEventListener('click', async () => {
  if (scanner.running) {
    stopCamera();
    return;
  }
  scannerBox.classList.remove('hidden');
  try {
    await scanner.start();
  } catch (err) {
    stopCamera();
    showToast(err.message || '카메라를 시작할 수 없습니다.', 'error');
  }
});

btnStopCamera.addEventListener('click', stopCamera);

inputQrFile.addEventListener('change', async (e) => {
  const file = e.target.files && e.target.files[0];
  inputQrFile.value = '';
  if (!file) return;
  try {
    const text = await QrScanner.decodeImageFile(file);
    handleScannedQrText(text);
  } catch (err) {
    showToast(err.message || 'QR 이미지 인식 실패', 'error');
  }
});

function handleScannedQrText(rawText) {
  try {
    const parsed = parseAnyQrPayload(rawText);
    stopCamera();
    openImportModal(parsed);
  } catch (err) {
    showToast(err.message, 'error');
  }
}

function openImportModal(parsed) {
  pendingImportAccounts = parsed.accounts.map((acc) => ({ ...acc, selected: true }));

  let desc = `${parsed.accounts.length}개의 TOTP 계정을 인식했습니다. 짧은 제목을 확인·수정한 뒤 전송하세요.`;
  if (parsed.batchSize > 1) {
    desc += ` (분할 내보내기 ${parsed.batchIndex + 1}/${parsed.batchSize}번 QR)`;
  }
  if (parsed.skippedHotp > 0) {
    desc += ` · HOTP ${parsed.skippedHotp}개 제외됨`;
  }
  importSummary.textContent = desc;

  importItemsList.innerHTML = '';
  pendingImportAccounts.forEach((acc, idx) => {
    const row = document.createElement('div');
    row.className = 'import-row';

    const head = document.createElement('div');
    head.className = 'import-row-head';

    const cb = document.createElement('input');
    cb.type = 'checkbox';
    cb.checked = true;
    cb.addEventListener('change', () => {
      pendingImportAccounts[idx].selected = cb.checked;
    });

    const titleInput = document.createElement('input');
    titleInput.type = 'text';
    titleInput.maxLength = 40;
    titleInput.value = acc.title;

    const canvas = document.createElement('canvas');
    canvas.className = 'epd-preview';
    canvas.width = 192;
    canvas.height = 28;
    drawBitmapPreview(canvas, renderTitleToBitmap(acc.title));

    titleInput.addEventListener('input', () => {
      pendingImportAccounts[idx].title = titleInput.value;
      drawBitmapPreview(canvas, renderTitleToBitmap(titleInput.value || 'TOTP'));
    });

    const meta = document.createElement('div');
    meta.className = 'import-row-meta';
    meta.textContent = `${acc.digits}자리 · ${acc.period}초 · ${algoToName(acc.algo)}${
      acc.accountName ? ` · ${acc.accountName}` : ''
    }`;

    head.append(cb, titleInput);
    row.append(head, canvas, meta);
    importItemsList.appendChild(row);
  });

  importModal.classList.remove('hidden');
}

btnImportCancel.addEventListener('click', () => {
  importModal.classList.add('hidden');
  pendingImportAccounts = [];
});

btnImportSave.addEventListener('click', async () => {
  const chosen = pendingImportAccounts.filter((a) => a.selected);
  if (chosen.length === 0) {
    showToast('전송할 계정을 1개 이상 선택하세요.', 'error');
    return;
  }

  btnImportSave.disabled = true;
  let saved = 0;
  try {
    for (let i = 0; i < chosen.length; i++) {
      const acc = chosen[i];
      btnImportSave.textContent = `전송 중 (${i + 1}/${chosen.length})...`;
      const title = (acc.title || 'TOTP').trim() || 'TOTP';
      const bmp = renderTitleToBitmap(title);
      await ble.upsertAccount({
        id: 0,
        title,
        secretBytes: acc.secretBytes,
        digits: acc.digits,
        period: acc.period,
        algo: acc.algo,
        bitmapBytes: bmp,
      });
      saved++;
    }
    importModal.classList.add('hidden');
    pendingImportAccounts = [];
    await refreshAccounts();
    showToast(`${saved}개 계정을 기기에 저장했습니다!`, 'success');
  } catch (err) {
    showToast(`전송 중 오류 (${saved}개 저장됨): ${err.message}`, 'error');
    await refreshAccounts().catch(() => {});
  } finally {
    btnImportSave.disabled = false;
    btnImportSave.textContent = '선택 항목 기기로 전송';
  }
});

// ==================== MANUAL ENTRY ====================

btnToggleManual.addEventListener('click', () => {
  manualForm.classList.toggle('hidden');
  if (!manualForm.classList.contains('hidden')) {
    updateManualPreview();
    inTitle.focus();
  }
});

inTitle.addEventListener('input', updateManualPreview);

manualForm.addEventListener('submit', async (e) => {
  e.preventDefault();
  const title = inTitle.value.trim();
  const secretStr = inSecret.value.trim();
  if (!title || !secretStr) return;

  try {
    const secretBytes = decodeBase32(secretStr);
    const bmp = renderTitleToBitmap(title);
    await ble.upsertAccount({
      id: 0,
      title,
      secretBytes,
      digits: parseInt(inDigits.value, 10),
      period: parseInt(inPeriod.value, 10),
      algo: parseInt(inAlgo.value, 10),
      bitmapBytes: bmp,
    });
    inTitle.value = '';
    inSecret.value = '';
    updateManualPreview();
    await refreshAccounts();
    showToast(`"${title}" 계정을 저장했습니다!`, 'success');
  } catch (err) {
    showToast(err.message || '저장 실패', 'error');
  }
});

// Initialize preview canvas once
updateManualPreview();
