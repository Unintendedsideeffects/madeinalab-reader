/* MADEINALAB Configurator — Flash size budget calculations (exact parity with legacy page) */

export const MAX_FLASH_MB = 6.4;

export function getBaseSizeMb() {
  return typeof window.BASE_SIZE_MB === "number" ? window.BASE_SIZE_MB : 2.68;
}

export function getUiLanguages() {
  return Array.isArray(window.CONFIGURATOR_UI_LANGUAGES) ? window.CONFIGURATOR_UI_LANGUAGES : [];
}

export function omittedLanguageKb(selectedLanguages) {
  const langs = getUiLanguages();
  return langs
    .filter((lang) => !selectedLanguages.has(lang.code))
    .reduce((sum, lang) => sum + lang.sizeBytes / 1024, 0);
}

export function computeSizeMb(selections, selectedLanguages) {
  let size = getBaseSizeMb();
  Object.keys(FEATURES).forEach((feature) => {
    if (selections[feature]) {
      size += FEATURES[feature].sizeKb / 1024;
    }
  });
  return size - omittedLanguageKb(selectedLanguages) / 1024;
}

export function computeProfileSizeMb(profileName) {
  const profile = PROFILES[profileName] || {};
  let size = getBaseSizeMb();
  Object.keys(FEATURES).forEach((feature) => {
    if (profile[feature]) {
      size += FEATURES[feature].sizeKb / 1024;
    }
  });
  return size;
}

export function formatFeatureSize(sizeKb) {
  if (!sizeKb) return "";
  if (Math.abs(sizeKb) >= 1024) return `~${(sizeKb / 1024).toFixed(1)} MB`;
  return `~${sizeKb} KB`;
}

export function formatRowSize(sizeKb, { alwaysOn = false, coupled = false, unavailable = false } = {}) {
  if (alwaysOn) return "Always on";
  if (coupled) return "Included";
  if (unavailable) return "—";
  if (!sizeKb) return "~0 KB";
  return formatFeatureSize(sizeKb);
}

export function formatFlashTotal(sizeMb) {
  return `${sizeMb.toFixed(2)} MB`;
}

export function formatFlashPercentage(percentage) {
  return `${percentage.toFixed(1)}%`;
}

export function formatFlashFree(sizeMb) {
  return `${sizeMb.toFixed(2)} MB free`;
}
