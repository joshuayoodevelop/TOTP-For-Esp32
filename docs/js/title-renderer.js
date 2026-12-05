// Renders any UTF-8 string (Korean, English, CJK, Symbols, Emoji) into a
// 192x28 1-bit monochrome bitmap (672 bytes, MSB-first, 1 = black, 0 = white)
// compatible with Adafruit_GFX::drawBitmap on the 200x200 e-Paper display.

export const TITLE_BMP_WIDTH = 192;
export const TITLE_BMP_HEIGHT = 28;
export const TITLE_BMP_BYTES = (TITLE_BMP_WIDTH / 8) * TITLE_BMP_HEIGHT; // 672

const FONT_STACK =
  '"Pretendard", "Noto Sans KR", "Apple SD Gothic Neo", "Malgun Gothic", "Segoe UI", system-ui, sans-serif';

export function renderTitleToBitmap(titleText) {
  const text = (titleText || 'TOTP').trim() || 'TOTP';

  const canvas = document.createElement('canvas');
  canvas.width = TITLE_BMP_WIDTH;
  canvas.height = TITLE_BMP_HEIGHT;
  const ctx = canvas.getContext('2d', { willReadFrequently: true });

  // Pure white background
  ctx.fillStyle = '#FFFFFF';
  ctx.fillRect(0, 0, TITLE_BMP_WIDTH, TITLE_BMP_HEIGHT);

  // Auto-fit font size so long Korean/UTF-8 titles never clip
  const maxTextWidth = TITLE_BMP_WIDTH - 8;
  let fontSize = 21;
  while (fontSize >= 12) {
    ctx.font = `700 ${fontSize}px ${FONT_STACK}`;
    if (ctx.measureText(text).width <= maxTextWidth) {
      break;
    }
    fontSize -= 1;
  }

  ctx.fillStyle = '#000000';
  ctx.textAlign = 'center';
  ctx.textBaseline = 'middle';
  ctx.fillText(text, TITLE_BMP_WIDTH / 2, TITLE_BMP_HEIGHT / 2 + 1, maxTextWidth);

  const imgData = ctx.getImageData(0, 0, TITLE_BMP_WIDTH, TITLE_BMP_HEIGHT).data;
  const bitmap = new Uint8Array(TITLE_BMP_BYTES);
  const bytesPerRow = TITLE_BMP_WIDTH / 8;

  for (let y = 0; y < TITLE_BMP_HEIGHT; y++) {
    for (let x = 0; x < TITLE_BMP_WIDTH; x++) {
      const p = (y * TITLE_BMP_WIDTH + x) * 4;
      // Perceptual grayscale luminance; threshold 170 keeps anti-aliased Korean strokes crisp
      const lum = 0.299 * imgData[p] + 0.587 * imgData[p + 1] + 0.114 * imgData[p + 2];
      if (lum < 170) {
        const byteIdx = y * bytesPerRow + (x >> 3);
        bitmap[byteIdx] |= 0x80 >> (x & 7);
      }
    }
  }

  return bitmap;
}

// Draw exact 1-bit e-Paper preview onto a visible <canvas> element
export function drawBitmapPreview(canvasEl, bitmap) {
  if (!canvasEl || !bitmap || bitmap.length !== TITLE_BMP_BYTES) return;
  canvasEl.width = TITLE_BMP_WIDTH;
  canvasEl.height = TITLE_BMP_HEIGHT;
  const ctx = canvasEl.getContext('2d');
  const img = ctx.createImageData(TITLE_BMP_WIDTH, TITLE_BMP_HEIGHT);
  const bytesPerRow = TITLE_BMP_WIDTH / 8;

  for (let y = 0; y < TITLE_BMP_HEIGHT; y++) {
    for (let x = 0; x < TITLE_BMP_WIDTH; x++) {
      const bit = (bitmap[y * bytesPerRow + (x >> 3)] >> (7 - (x & 7))) & 1;
      const val = bit ? 17 : 250; // Crisp ink-on-paper contrast
      const p = (y * TITLE_BMP_WIDTH + x) * 4;
      img.data[p] = val;
      img.data[p + 1] = val;
      img.data[p + 2] = val;
      img.data[p + 3] = 255;
    }
  }
  ctx.putImageData(img, 0, 0);
}
