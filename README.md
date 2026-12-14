# ESP32-S3 1.54" e-Paper 오프라인 TOTP 인증기

**웹 설정기 & USB 원클릭 플래셔:** https://joshuayoodevelop.github.io/TOTP-For-Esp32/

**Waveshare ESP32-S3-ePaper-1.54 (흑백, 비터치, 2버튼)** 보드를 이용해 완전 오프라인·무음으로 여러 개의 TOTP 코드를 확인하고, 별도 앱 설치 없이 **GitHub Pages (Web Bluetooth + Web Serial 원클릭 플래싱)**로 관리할 수 있는 프로젝트입니다.

---

## 주요 기능

- **완전 오프라인 & 초저전력**: 내장 하드웨어 RTC(`PCF85063ATL`)로 Deep Sleep 중에도 정확한 UTC 시각 유지
- **0.3초 부분 갱신 실시간 카운트다운**: 흑백 1.54" e-Paper(`GDEY0154D67` / `SSD1681`) 부분 갱신으로 매초 남은 시간·진행 바 표시 + 주기적 전체 갱신으로 잔상 제거
- **완전 무음**: 온보드 오디오 코덱(`ES8311`) 및 앰프 전원(`GPIO42`, `GPIO46`) 부팅 즉시 차단
- **모든 UTF-8 짧은 제목 지원**: 웹 설정기가 제목을 192×28 흑백 1-bit 비트맵으로 변환해 전송하므로 **한글·영문·일본어·중국어·특수문자·이모지** 모두 깨짐 없이 선명하게 표시
- **별도 앱 없는 GitHub Pages 설정**:
  - **6자리 1회용 BLE PIN 인증** (5회 오입력 시 PIN 자동 재발급)
  - 연결 직후 **자동 RTC 시간 동기화**
  - **단일 `otpauth://` QR 스캔**, **Google Authenticator 다중 내보내기 QR (`otpauth-migration://`) 일괄 가져오기**, **QR 이미지 파일 업로드**, **수동 Base32 입력** 모두 지원
- **로컬 PlatformIO + GitHub Pages 원클릭 USB 플래싱 동시 지원** (V2 / V1 보드 모두 대응)

---

## 지원 하드웨어 & V2 / V1 확인법

- **대상 보드**: Waveshare `ESP32-S3-ePaper-1.54` (흑백 200×200, 비터치)
  - **V2 (기본, 2025년 11월 이후 출고)**: `ESP32-S3-PICO-1-N8R8` (8MB Flash / 8MB OPI PSRAM) — PCB 뒷면 또는 좌상단에 `V2` 실크 표기
  - **V1 (구버전)**: `ESP32-S3FH4R2` (4MB Flash / 2MB QSPI PSRAM) — `V2` 표기 없음

> **주의**: 4색 `(G)` 모델(`ESP32-S3-ePaper-1.54G`)은 패널 드라이버가 다르고 갱신에 15~20초가 걸려 본 펌웨어 대상이 아닙니다.

---

## 2버튼 사용법

| 상태 | 조작 | 동작 |
|---|---|---|
| **꺼짐 (Deep Sleep)** | `PWR` 또는 `BOOT` 아무거나 짧게 | 화면 켜짐 (마지막으로 보던 TOTP 표시) |
| **TOTP 화면** | `PWR` 짧게 | 다음 계정으로 이동 |
| **TOTP 화면** | `BOOT` 짧게 | 이전 계정으로 이동 |
| **TOTP 화면** | `BOOT` 2초 길게 | **BLE 설정 모드 진입** (화면에 6자리 PIN 표시) |
| **TOTP 화면** | `PWR` 2초 길게 *(또는 60초 무조작)* | 화면 비우고(잠금 아이콘) Deep Sleep 진입 |
| **BLE 설정 모드** | `BOOT` 2초 길게 | BLE 종료 후 TOTP 화면 복귀 |
| **BLE 설정 모드** | `PWR` 2초 길게 *(또는 3분 무조작)* | BLE 종료 후 Deep Sleep 진입 |

---

## 설치 방법

### 방법 1: GitHub Pages 원클릭 USB 플래싱 (가장 간편)

1. GitHub 저장소의 **Settings → Pages → Source**를 **GitHub Actions**로 설정합니다.
2. `main` 브랜치에 푸시하면 `.github/workflows/build-and-deploy.yml`이 자동으로 V2/V1 펌웨어를 빌드하고 Pages를 배포합니다.
3. PC(Windows/Mac/Linux) **Chrome 또는 Edge**로 배포된 GitHub Pages를 열고 **`USB 펌웨어 설치`** 탭에서 보드 버전(V2/V1)을 선택한 뒤 USB-C로 연결해 바로 설치합니다.

### 방법 2: 로컬 VS Code + PlatformIO

1. VS Code에 **PlatformIO IDE** 확장을 설치하고 `firmware/` 폴더를 엽니다.
2. 보드에 맞는 환경으로 빌드·업로드합니다:
   ```bash
   cd firmware
   # V2 보드 (기본, 8MB Flash / 8MB PSRAM)
   pio run -e epaper_154_v2 -t upload

   # V1 보드 (4MB Flash / 2MB PSRAM)
   pio run -e epaper_154_v1 -t upload
   ```
   *(인식이 안 되면 `BOOT` 버튼을 누른 채 USB-C 케이블을 연결한 뒤 업로드하세요.)*

---

## 스마트폰 연결 호환성 (Web Bluetooth)

- **Android**: Chrome / Edge에서 별도 앱 설치 없이 GitHub Pages로 바로 연결 가능
- **PC (Windows / Mac / Linux)**: Chrome / Edge에서 바로 연결 가능
- **iPhone (iOS)**: 애플 WebKit 정책상 Safari·iOS Chrome은 Web Bluetooth를 지원하지 않으므로, **PC Chrome** 또는 iOS용 WebBLE 브라우저(**Bluefy**)로 GitHub Pages에 접속해 설정하세요.

---

## OTP 전용 3D 프린팅 케이스 (`case/`)

스피커·마이크·SD카드 슬롯·후면 GPIO 구멍을 제거하고 순정 `M2 × 5~6 mm` 나사 2개를 그대로 재사용하는 2피스 케이스(`.stl` / `.step` / 파라메트릭 코드)가 [`case/`](./case/README.md) 폴더에 포함되어 있습니다.
