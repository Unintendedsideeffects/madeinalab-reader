/* MADEINALAB Configurator — Wallpaper Studio (480x800 BMP encoder: Fill/Fit/Stretch, 9-way anchor, 4-bit/1-bit, Rotate, Invert) */

const TARGET_W = 480;
const TARGET_H = 800;

function getAlignmentOffset(drawW, drawH, canvasW, canvasH, align) {
  const [vAlign, hAlign] = align.split("-");
  let x = (canvasW - drawW) / 2;
  let y = (canvasH - drawH) / 2;
  if (hAlign === "left") x = 0;
  else if (hAlign === "right") x = canvasW - drawW;
  if (vAlign === "top") y = 0;
  else if (vAlign === "bottom") y = canvasH - drawH;
  return { x, y };
}

function drawRotatedImage(ctx, image, rotation, dx, dy, dw, dh) {
  ctx.save();
  ctx.translate(dx + dw / 2, dy + dh / 2);
  ctx.rotate((rotation * Math.PI) / 180);
  if (rotation === 90 || rotation === 270) {
    ctx.drawImage(image, -dh / 2, -dw / 2, dh, dw);
  } else {
    ctx.drawImage(image, -dw / 2, -dh / 2, dw, dh);
  }
  ctx.restore();
}

function applyEffects(imageData, { depth, invert }) {
  const { data, width, height } = imageData;
  const lum = new Float32Array(width * height);
  for (let i = 0; i < width * height; i++) {
    const r = data[i * 4];
    const g = data[i * 4 + 1];
    const b = data[i * 4 + 2];
    let v = 0.299 * r + 0.587 * g + 0.114 * b;
    if (invert) v = 255 - v;
    lum[i] = v;
  }

  if (depth === 1) {
    for (let y = 0; y < height; y++) {
      for (let x = 0; x < width; x++) {
        const idx = y * width + x;
        const oldVal = lum[idx];
        const newVal = oldVal < 128 ? 0 : 255;
        const err = oldVal - newVal;
        lum[idx] = newVal;
        if (x + 1 < width) lum[idx + 1] += err * (7 / 16);
        if (y + 1 < height) {
          if (x > 0) lum[idx + width - 1] += err * (3 / 16);
          lum[idx + width] += err * (5 / 16);
          if (x + 1 < width) lum[idx + width + 1] += err * (1 / 16);
        }
      }
    }
  } else {
    for (let i = 0; i < lum.length; i++) {
      const level = Math.max(0, Math.min(15, Math.round((lum[i] / 255) * 15)));
      lum[i] = level * 17;
    }
  }

  for (let i = 0; i < width * height; i++) {
    const v = Math.max(0, Math.min(255, Math.round(lum[i])));
    data[i * 4] = v;
    data[i * 4 + 1] = v;
    data[i * 4 + 2] = v;
    data[i * 4 + 3] = 255;
  }
  return imageData;
}

function createBmp(imageData, width, height, depth) {
  const bpp = depth === 1 ? 1 : 4;
  const paletteEntries = depth === 1 ? 2 : 16;
  const paletteSize = paletteEntries * 4;
  const rowBytes = Math.ceil((width * bpp) / 8);
  const paddedRow = Math.ceil(rowBytes / 4) * 4;
  const pixelBytes = paddedRow * height;
  const headerSize = 14 + 40 + paletteSize;
  const fileSize = headerSize + pixelBytes;

  const buffer = new ArrayBuffer(fileSize);
  const view = new DataView(buffer);
  const bytes = new Uint8Array(buffer);

  view.setUint8(0, 0x42);
  view.setUint8(1, 0x4d);
  view.setUint32(2, fileSize, true);
  view.setUint32(10, headerSize, true);

  view.setUint32(14, 40, true);
  view.setInt32(18, width, true);
  view.setInt32(22, height, true);
  view.setUint16(26, 1, true);
  view.setUint16(28, bpp, true);
  view.setUint32(30, 0, true);
  view.setUint32(34, pixelBytes, true);
  view.setInt32(38, 2835, true);
  view.setInt32(42, 2835, true);
  view.setUint32(46, paletteEntries, true);
  view.setUint32(50, paletteEntries, true);

  let offset = 54;
  for (let i = 0; i < paletteEntries; i++) {
    const shade = depth === 1 ? (i === 0 ? 0 : 255) : i * 17;
    bytes[offset++] = shade;
    bytes[offset++] = shade;
    bytes[offset++] = shade;
    bytes[offset++] = 0;
  }

  const src = imageData.data;
  for (let y = 0; y < height; y++) {
    const srcRow = height - 1 - y;
    const dstStart = headerSize + y * paddedRow;
    if (depth === 1) {
      for (let x = 0; x < width; x++) {
        const idx = (srcRow * width + x) * 4;
        if (src[idx] >= 128) {
          bytes[dstStart + (x >> 3)] |= 0x80 >> (x & 7);
        }
      }
    } else {
      for (let x = 0; x < width; x += 2) {
        const idx1 = (srcRow * width + x) * 4;
        const p1 = Math.min(15, Math.round(src[idx1] / 17));
        let p2 = 0;
        if (x + 1 < width) {
          const idx2 = (srcRow * width + x + 1) * 4;
          p2 = Math.min(15, Math.round(src[idx2] / 17));
        }
        bytes[dstStart + (x >> 1)] = (p1 << 4) | p2;
      }
    }
  }

  return new Blob([buffer], { type: "image/bmp" });
}

export function initWallpaperStudio({ root, onPreviewChange }) {
  const uploadInput = root.querySelector("#wallpaper-upload");
  const selectBtn = root.querySelector("#wallpaper-select-btn");
  const clearBtn = root.querySelector("#wallpaper-clear-btn");
  const downloadBtn = root.querySelector("#wallpaper-download-btn");
  const stageEl = root.querySelector("#wallpaper-stage");
  const canvas = root.querySelector("#wallpaper-preview-canvas");
  const emptyEl = root.querySelector("#wallpaper-empty");
  const statusEl = root.querySelector("#wallpaper-status");
  const rotLabel = root.querySelector("#wallpaper-rotation-label");
  const bgInput = root.querySelector("#wallpaper-bg");
  const invertBtn = root.querySelector("#wallpaper-invert-toggle");
  const rotCcwBtn = root.querySelector("#wallpaper-rotate-ccw");
  const rotCwBtn = root.querySelector("#wallpaper-rotate-cw");
  const rotResetBtn = root.querySelector("#wallpaper-rotate-reset");

  const fitButtons = Array.from(root.querySelectorAll("[data-wallpaper-fit]"));
  const alignButtons = Array.from(root.querySelectorAll("[data-wallpaper-align]"));
  const depthButtons = Array.from(root.querySelectorAll("[data-wallpaper-depth]"));

  const ctx = canvas.getContext("2d", { willReadFrequently: true });
  let sourceImage = null;
  let sourceName = "wallpaper";
  let objectUrl = null;
  const state = {
    fit: "fill",
    align: "center-center",
    depth: 4,
    rotation: 0,
    invert: false,
    bg: "#ffffff",
  };

  function syncControls() {
    fitButtons.forEach((b) => b.classList.toggle("is-active", b.dataset.wallpaperFit === state.fit));
    alignButtons.forEach((b) => b.classList.toggle("is-active", b.dataset.wallpaperAlign === state.align));
    depthButtons.forEach((b) => b.classList.toggle("is-active", Number(b.dataset.wallpaperDepth) === state.depth));
    if (invertBtn) invertBtn.classList.toggle("is-active", state.invert);
    if (rotLabel) rotLabel.textContent = `Rotation: ${state.rotation}°`;
    const hasImg = Boolean(sourceImage);
    clearBtn.disabled = !hasImg;
    downloadBtn.disabled = !hasImg;
    emptyEl.hidden = hasImg;
  }

  function render() {
    syncControls();
    ctx.fillStyle = state.bg;
    ctx.fillRect(0, 0, TARGET_W, TARGET_H);
    if (!sourceImage) {
      if (onPreviewChange) onPreviewChange(null);
      return;
    }

    const rotated = state.rotation === 90 || state.rotation === 270;
    const srcW = rotated ? sourceImage.naturalHeight : sourceImage.naturalWidth;
    const srcH = rotated ? sourceImage.naturalWidth : sourceImage.naturalHeight;

    let drawW = TARGET_W;
    let drawH = TARGET_H;
    if (state.fit === "fill") {
      const scale = Math.max(TARGET_W / srcW, TARGET_H / srcH);
      drawW = srcW * scale;
      drawH = srcH * scale;
    } else if (state.fit === "fit") {
      const scale = Math.min(TARGET_W / srcW, TARGET_H / srcH);
      drawW = srcW * scale;
      drawH = srcH * scale;
    }

    const { x, y } = getAlignmentOffset(drawW, drawH, TARGET_W, TARGET_H, state.align);
    drawRotatedImage(ctx, sourceImage, state.rotation, x, y, drawW, drawH);

    const imgData = ctx.getImageData(0, 0, TARGET_W, TARGET_H);
    applyEffects(imgData, state);
    ctx.putImageData(imgData, 0, 0);

    if (statusEl) {
      statusEl.textContent = `${sourceName} · 480 × 800 · ${state.depth}-bit ${state.fit} (${state.rotation}°)`;
    }
    if (onPreviewChange) {
      onPreviewChange(canvas.toDataURL("image/png"));
    }
  }

  function loadFile(file) {
    if (!file || !file.type.startsWith("image/")) {
      if (statusEl) statusEl.textContent = "Please choose a PNG, JPEG, WebP, or BMP image.";
      return;
    }
    if (objectUrl) URL.revokeObjectURL(objectUrl);
    objectUrl = URL.createObjectURL(file);
    sourceName = file.name.replace(/\.[^.]+$/, "") || "wallpaper";
    const img = new Image();
    img.onload = () => {
      sourceImage = img;
      render();
    };
    img.onerror = () => {
      if (statusEl) statusEl.textContent = "Could not decode image.";
    };
    img.src = objectUrl;
  }

  selectBtn.addEventListener("click", () => uploadInput.click());
  uploadInput.addEventListener("change", () => {
    if (uploadInput.files && uploadInput.files[0]) loadFile(uploadInput.files[0]);
  });
  clearBtn.addEventListener("click", () => {
    sourceImage = null;
    if (objectUrl) URL.revokeObjectURL(objectUrl);
    objectUrl = null;
    uploadInput.value = "";
    if (statusEl) statusEl.textContent = "No image selected. Runs entirely in your browser and exports an X4-ready BMP.";
    render();
  });
  downloadBtn.addEventListener("click", () => {
    if (!sourceImage) return;
    const imgData = ctx.getImageData(0, 0, TARGET_W, TARGET_H);
    const blob = createBmp(imgData, TARGET_W, TARGET_H, state.depth);
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = `${sourceName}-x4-${state.depth}bit.bmp`;
    document.body.appendChild(a);
    a.click();
    a.remove();
    URL.revokeObjectURL(url);
  });

  fitButtons.forEach((b) => b.addEventListener("click", () => { state.fit = b.dataset.wallpaperFit; render(); }));
  alignButtons.forEach((b) => b.addEventListener("click", () => { state.align = b.dataset.wallpaperAlign; render(); }));
  depthButtons.forEach((b) => b.addEventListener("click", () => { state.depth = Number(b.dataset.wallpaperDepth); render(); }));
  bgInput.addEventListener("input", () => { state.bg = bgInput.value; render(); });
  invertBtn.addEventListener("click", () => { state.invert = !state.invert; render(); });
  rotCcwBtn.addEventListener("click", () => { state.rotation = (state.rotation + 270) % 360; render(); });
  rotCwBtn.addEventListener("click", () => { state.rotation = (state.rotation + 90) % 360; render(); });
  rotResetBtn.addEventListener("click", () => { state.rotation = 0; render(); });

  ["dragover", "dragenter"].forEach((evt) => {
    stageEl.addEventListener(evt, (e) => { e.preventDefault(); });
  });
  stageEl.addEventListener("drop", (e) => {
    e.preventDefault();
    if (e.dataTransfer?.files?.[0]) loadFile(e.dataTransfer.files[0]);
  });

  render();
}
