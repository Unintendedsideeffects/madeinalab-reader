/* MADEINALAB Configurator — Live Xteink X4 Device Preview (Home, Reader, Sleep, Gallery)
   Uses real harness PNGs from screen-previews/manifest.json and local assets/madeinalabDark.svg. */

const SLEEP_FALLBACK_LOGO = "./assets/madeinalabDark.svg";
const SLEEP_LIGHT_LOGO = "./assets/madeinalab.svg";

const SAMPLE_PARAGRAPHS = [
  "Chapter 1: Sample reading page. Selected font family, Focus Reading, Guide Dots, and Dark Mode settings update this preview.",
  "Text layout reflects the active reader options for the Xteink X4 480 by 800 monochrome e-ink display.",
];

function formatFocusWord(word) {
  const split = Math.max(1, Math.ceil(word.length * 0.45));
  return `<strong>${word.slice(0, split)}</strong>${word.slice(split)}`;
}

function escapeHtml(text) {
  return String(text)
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;");
}

function renderSampleText(text, { focusReading, guideDots }) {
  const tokens = text.split(/\s+/);
  const joiner = guideDots ? " · " : " ";
  return tokens
    .map((tok) => {
      const safe = escapeHtml(tok);
      return focusReading ? formatFocusWord(safe) : safe;
    })
    .join(joiner);
}

export function initPreview({ root }) {
  let manifest = null;
  let mode = "home";
  let currentSelections = {};
  let currentSettings = {};
  let customWallpaperUrl = null;

  const modeButtons = Array.from(root.querySelectorAll("[data-preview-mode]"));
  const screenEl = root.querySelector("#x4-preview-screen");
  const captionEl = root.querySelector("#x4-preview-caption");
  const btnStripEl = root.querySelector("#x4-preview-buttons");
  const galleryWrap = root.querySelector("#x4-preview-gallery");
  const bezelWrap = root.querySelector("#x4-preview-bezel");

  function setMode(nextMode) {
    mode = nextMode;
    modeButtons.forEach((btn) => {
      const active = btn.dataset.previewMode === mode;
      btn.setAttribute("aria-selected", active ? "true" : "false");
    });
    render();
  }

  modeButtons.forEach((btn) => {
    btn.addEventListener("click", () => setMode(btn.dataset.previewMode));
  });

  function resolveHomeImage() {
    if (!manifest || !manifest.home_themes) return null;
    let themeIdx = currentSettings.uiTheme;
    if (themeIdx === undefined || themeIdx === null) {
      if (currentSelections.pokemon_party) themeIdx = 4;
      else if (currentSelections.minimal_theme) themeIdx = 5;
      else if (currentSelections.visual_cover_picker) themeIdx = 2;
      else if (currentSelections.lyra_theme) themeIdx = 1;
      else themeIdx = 3;
    }
    const entry = manifest.home_themes[String(themeIdx)] || manifest.home_themes["3"] || manifest.home_themes["1"];
    return entry ? { src: `./screen-previews/${entry.name}`, label: entry.label } : null;
  }

  function resolveSleepImage() {
    if (customWallpaperUrl) {
      return { src: customWallpaperUrl, label: "Wallpaper Studio preview (480 × 800)" };
    }
    const sleepVal = currentSettings.sleepScreen;
    if (sleepVal === 8 && currentSelections.roman_clock_sleep) {
      return { src: "./screen-previews/17_sleep_roman_clock.png", label: "Sleep — Roman Clock" };
    }
    if (sleepVal === 13 && currentSelections.haiku_clock_sleep) {
      return { src: "./screen-previews/18_sleep_haiku_clock.png", label: "Sleep — Haiku Clock" };
    }
    if (sleepVal === 1) {
      return { src: "./screen-previews/14_sleep_light.png", label: "Sleep — Light" };
    }
    if (sleepVal === 3) {
      return { src: "./screen-previews/16_sleep_transparent.png", label: "Sleep — Transparent" };
    }
    if (sleepVal === 2 || currentSelections.image_sleep) {
      return { src: "./screen-previews/15_sleep_custom.png", label: "Sleep — Custom Image" };
    }
    return { src: SLEEP_FALLBACK_LOGO, label: "Sleep — MADEINALAB Dark" };
  }

  function renderReader() {
    const darkOn = Boolean(currentSelections.dark_mode && Number(currentSettings.darkModeScope || 0) > 0);
    const focusOn = Boolean(currentSelections.focus_reading && Number(currentSettings.focusReadingEnabled || 0) > 0);
    const guideOn = Boolean(currentSelections.guide_dots && Number(currentSettings.guideReadingEnabled || 0) > 0);

    screenEl.classList.toggle("is-inverted", darkOn);

    const fontIdx = Number(currentSettings.fontFamily ?? 0);
    const fontCls = fontIdx === 1 || fontIdx === 3 ? "font-sans" : fontIdx === 5 ? "font-mono" : "";

    const bodyHtml = SAMPLE_PARAGRAPHS.map(
      (p) => `<p>${renderSampleText(p, { focusReading: focusOn, guideDots: guideOn })}</p>`,
    ).join("");

    const hideBatt = Number(currentSettings.hideBatteryPercentage || 0) > 0;
    const battery = hideBatt ? "" : "84%";
    screenEl.innerHTML = `
      <div class="x4-reader-mock ${fontCls}">
        <div class="x4-reader-body">${bodyHtml}</div>
        <div class="x4-reader-footer">
          <span>Ch. 3 · 42%</span>
          <span>${battery}</span>
        </div>
      </div>
    `;
    const flags = [
      darkOn ? "Dark" : "Light",
      focusOn ? "Focus" : null,
      guideOn ? "Guide dots" : null,
    ].filter(Boolean).join(" · ");
    captionEl.textContent = `Interactive reader mock (${flags})`;
  }

  function renderImage(info) {
    const darkOn = Boolean(currentSelections.dark_mode && Number(currentSettings.darkModeScope || 0) === 2);
    screenEl.classList.toggle("is-inverted", darkOn);
    screenEl.textContent = "";
    if (!info) {
      screenEl.appendChild(document.createTextNode("Preview unavailable"));
      captionEl.textContent = "";
      return;
    }
    const img = document.createElement("img");
    img.className = "x4-screen-img";
    img.src = info.src;
    img.alt = info.label;
    img.onerror = () => {
      if (img.src !== SLEEP_FALLBACK_LOGO) {
        img.src = SLEEP_FALLBACK_LOGO;
      }
    };
    screenEl.appendChild(img);
    captionEl.textContent = info.label;
  }

  function renderGallery() {
    galleryWrap.textContent = "";
    const files = manifest?.files || [];
    if (files.length === 0) {
      galleryWrap.textContent = "Loading firmware harness previews…";
      return;
    }
    for (const file of files) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "preview-thumb";
      const img = document.createElement("img");
      img.src = `./screen-previews/${file.name}`;
      img.alt = file.label;
      img.loading = "lazy";
      const label = document.createElement("span");
      label.textContent = file.label;
      btn.appendChild(img);
      btn.appendChild(label);
      btn.addEventListener("click", () => {
        mode = "home";
        modeButtons.forEach((b) => b.setAttribute("aria-selected", b.dataset.previewMode === "home" ? "true" : "false"));
        bezelWrap.hidden = false;
        galleryWrap.hidden = true;
        renderImage({ src: `./screen-previews/${file.name}`, label: file.label });
      });
      galleryWrap.appendChild(btn);
    }
  }

  function renderButtons() {
    if (!btnStripEl) return;
    const labels = ["Back", "Confirm", "Left", "Right"];
    btnStripEl.innerHTML = labels.map((l) => `<span class="x4-btn-cap">${l}</span>`).join("");
  }

  function render() {
    const isGallery = mode === "gallery";
    if (bezelWrap) bezelWrap.hidden = isGallery;
    if (galleryWrap) galleryWrap.hidden = !isGallery;

    if (isGallery) {
      renderGallery();
      if (captionEl) captionEl.textContent = `${manifest?.files?.length || 0} harness captures from screen-previews/`;
      return;
    }

    renderButtons();
    if (mode === "reader") renderReader();
    else if (mode === "sleep") renderImage(resolveSleepImage());
    else renderImage(resolveHomeImage() || { src: "./screen-previews/05_home_madeinalab.png", label: "Home — Made in a Lab" });
  }

  async function loadManifest() {
    try {
      const resp = await fetch("./screen-previews/manifest.json", { cache: "no-store" });
      if (!resp.ok) return;
      manifest = await resp.json();
      render();
    } catch {
      // Fallback images still work even if manifest fetch fails
    }
  }

  loadManifest();
  render();

  return {
    updateSelections(selections) {
      currentSelections = { ...selections };
      render();
    },
    updateSettings(settings, { showSleep = false } = {}) {
      currentSettings = { ...settings };
      if (showSleep) setMode("sleep");
      else render();
    },
    setWallpaperPreview(dataUrl) {
      customWallpaperUrl = dataUrl;
      if (dataUrl) setMode("sleep");
      else render();
    },
    hintFeature(featureId) {
      if (featureId === "roman_clock_sleep" || featureId === "haiku_clock_sleep" || featureId === "image_sleep") {
        if (mode !== "gallery") {
          const map = {
            roman_clock_sleep: { src: "./screen-previews/17_sleep_roman_clock.png", label: "Sleep — Roman Clock" },
            haiku_clock_sleep: { src: "./screen-previews/18_sleep_haiku_clock.png", label: "Sleep — Haiku Clock" },
            image_sleep: { src: "./screen-previews/15_sleep_custom.png", label: "Sleep — Custom Image" },
          };
          renderImage(map[featureId]);
        }
      } else if (featureId === "minimal_theme" || featureId === "lyra_theme" || featureId === "pokemon_party" || featureId === "visual_cover_picker" || featureId === "madeinalab_theme") {
        if (mode === "home") {
          const map = {
            minimal_theme: { src: "./screen-previews/07_home_minimal.png", label: "Home — Minimal" },
            lyra_theme: { src: "./screen-previews/03_home_lyra.png", label: "Home — Lyra" },
            pokemon_party: { src: "./screen-previews/06_home_pokemon_party.png", label: "Home — Pokemon Party" },
            visual_cover_picker: { src: "./screen-previews/04_home_visual_covers.png", label: "Home — Visual Covers" },
            madeinalab_theme: { src: "./screen-previews/05_home_madeinalab.png", label: "Home — Made in a Lab" },
          };
          renderImage(map[featureId]);
        }
      } else if (featureId === "dark_mode" && mode === "sleep") {
        renderImage({ src: "./screen-previews/13_sleep_dark.png", label: "Sleep — Dark" });
      }
    },
  };
}
