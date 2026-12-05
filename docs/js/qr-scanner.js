// Camera & Image QR Code Scanner
// Uses native BarcodeDetector when available (Android Chrome), with jsQR fallback.

export class QrScanner {
  constructor(videoEl, onDetect) {
    this.videoEl = videoEl;
    this.onDetect = onDetect;
    this.stream = null;
    this.running = false;
    this._rafId = null;
    this._detector = null;
    this._canvas = document.createElement('canvas');
    this._ctx = this._canvas.getContext('2d', { willReadFrequently: true });
    this._lastText = '';
    this._lastTime = 0;
  }

  async start() {
    if (this.running) return;
    if (!navigator.mediaDevices || !navigator.mediaDevices.getUserMedia) {
      throw new Error('이 브라우저에서는 카메라에 접근할 수 없습니다. 이미지 업로드를 이용해 주세요.');
    }

    if ('BarcodeDetector' in window) {
      try {
        const formats = await window.BarcodeDetector.getSupportedFormats();
        if (formats.includes('qr_code')) {
          this._detector = new window.BarcodeDetector({ formats: ['qr_code'] });
        }
      } catch {
        this._detector = null;
      }
    }

    this.stream = await navigator.mediaDevices.getUserMedia({
      video: { facingMode: { ideal: 'environment' }, width: { ideal: 1280 }, height: { ideal: 720 } },
      audio: false,
    });

    this.videoEl.srcObject = this.stream;
    this.videoEl.setAttribute('playsinline', 'true');
    await this.videoEl.play();

    this.running = true;
    this._lastText = '';
    this._tick();
  }

  stop() {
    this.running = false;
    if (this._rafId) {
      cancelAnimationFrame(this._rafId);
      this._rafId = null;
    }
    if (this.stream) {
      for (const track of this.stream.getTracks()) track.stop();
      this.stream = null;
    }
    if (this.videoEl) {
      this.videoEl.srcObject = null;
    }
  }

  async _tick() {
    if (!this.running) return;
    try {
      if (this.videoEl.readyState >= 2 && this.videoEl.videoWidth > 0) {
        const text = await this._decodeCurrentFrame();
        if (text) {
          const now = Date.now();
          // Cooldown to prevent duplicate triggers on the same QR code
          if (text !== this._lastText || now - this._lastTime > 2500) {
            this._lastText = text;
            this._lastTime = now;
            this.onDetect(text);
          }
        }
      }
    } catch {
      // Ignore transient frame decode errors
    }
    if (this.running) {
      this._rafId = requestAnimationFrame(() => this._tick());
    }
  }

  async _decodeCurrentFrame() {
    if (this._detector) {
      const results = await this._detector.detect(this.videoEl);
      if (results && results.length > 0 && results[0].rawValue) {
        return results[0].rawValue;
      }
      return null;
    }

    if (typeof window.jsQR === 'function') {
      const w = this.videoEl.videoWidth;
      const h = this.videoEl.videoHeight;
      this._canvas.width = w;
      this._canvas.height = h;
      this._ctx.drawImage(this.videoEl, 0, 0, w, h);
      const imageData = this._ctx.getImageData(0, 0, w, h);
      const code = window.jsQR(imageData.data, w, h, { inversionAttempts: 'dontInvert' });
      return code ? code.data : null;
    }
    return null;
  }

  static async decodeImageFile(file) {
    const bitmap = await createImageBitmap(file);
    try {
      if ('BarcodeDetector' in window) {
        try {
          const detector = new window.BarcodeDetector({ formats: ['qr_code'] });
          const results = await detector.detect(bitmap);
          if (results && results.length > 0 && results[0].rawValue) {
            return results[0].rawValue;
          }
        } catch {
          // Fall through to jsQR
        }
      }

      if (typeof window.jsQR !== 'function') {
        throw new Error('QR 디코더(jsQR)가 로드되지 않았습니다.');
      }

      const canvas = document.createElement('canvas');
      // Limit huge phone photos to max 1600px for snappy decoding
      const scale = Math.min(1, 1600 / Math.max(bitmap.width, bitmap.height));
      canvas.width = Math.round(bitmap.width * scale);
      canvas.height = Math.round(bitmap.height * scale);
      const ctx = canvas.getContext('2d');
      ctx.drawImage(bitmap, 0, 0, canvas.width, canvas.height);
      const imgData = ctx.getImageData(0, 0, canvas.width, canvas.height);
      const code = window.jsQR(imgData.data, canvas.width, canvas.height, {
        inversionAttempts: 'attemptBoth',
      });
      if (!code || !code.data) {
        throw new Error('이미지에서 QR 코드를 찾지 못했습니다.');
      }
      return code.data;
    } finally {
      bitmap.close();
    }
  }
}
