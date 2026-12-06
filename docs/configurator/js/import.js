/* MADEINALAB Configurator — Config importer for platformio-custom.ini, settings.json, and share URLs */

import { getUiLanguages } from "./budget.js";
import { profileToSelections } from "./state.js";

function parseBooleanToken(value) {
  if (value == null) return null;
  const v = String(value).trim().toLowerCase();
  if (v === "1" || v === "true" || v === "yes" || v === "on") return true;
  if (v === "0" || v === "false" || v === "no" || v === "off") return false;
  return null;
}

export function parseIniConfig(text) {
  const flagToFeature = new Map();
  for (const [key, meta] of Object.entries(FEATURES)) {
    flagToFeature.set(meta.flag, key);
  }

  const profileMatch = text.match(/^\s*#\s*Selected profile:\s*([a-z0-9_-]+)/im);
  const baseProfile = profileMatch && PROFILES[profileMatch[1].toLowerCase()]
    ? profileMatch[1].toLowerCase()
    : "standard";

  const selections = profileToSelections(baseProfile);
  let matchedFlags = 0;

  const flagRegex = /-D(ENABLE_[A-Z0-9_]+)=([01])/g;
  let m;
  while ((m = flagRegex.exec(text)) !== null) {
    const feat = flagToFeature.get(m[1]);
    if (feat) {
      selections[feat] = m[2] === "1";
      matchedFlags += 1;
    }
  }

  if (matchedFlags === 0) {
    throw new Error("No recognized -DENABLE_* flags found in INI input.");
  }

  let languages = null;
  const langMatch = text.match(/^\s*custom_i18n_languages\s*=\s*([^\r\n#]+)/im);
  if (langMatch) {
    languages = langMatch[1]
      .split(",")
      .map((s) => s.trim().toUpperCase())
      .filter(Boolean);
  } else {
    languages = getUiLanguages().map((l) => l.code);
  }

  return {
    kind: "ini",
    baseProfile,
    selections,
    languages,
    matchedFlags,
  };
}

export function parseShareUrlConfig(raw) {
  const trimmed = raw.trim();
  let hashStr = "";
  let queryStr = "";

  if (/^https?:\/\//i.test(trimmed)) {
    const parsed = new URL(trimmed);
    hashStr = parsed.hash.replace(/^#/, "");
    queryStr = parsed.search.replace(/^\?/, "");
  } else if (trimmed.startsWith("#")) {
    hashStr = trimmed.slice(1);
  } else if (trimmed.startsWith("?")) {
    queryStr = trimmed.slice(1);
  } else if (trimmed.includes("#")) {
    hashStr = trimmed.slice(trimmed.indexOf("#") + 1);
  } else if (trimmed.includes("?")) {
    queryStr = trimmed.slice(trimmed.indexOf("?") + 1);
  } else {
    hashStr = trimmed;
  }

  const hashParams = new URLSearchParams(hashStr);
  const queryParams = new URLSearchParams(queryStr);

  if (hashParams.has("l") || hashParams.has("f") || hashParams.has("langs")) {
    const requested = hashParams.get("l");
    const baseProfile = PROFILES[requested] ? requested : "standard";
    const selections = profileToSelections(baseProfile);
    if (hashParams.has("f")) {
      const enabledSet = new Set(
        (hashParams.get("f") || "").split(",").map((s) => s.trim()).filter(Boolean),
      );
      Object.keys(FEATURES).forEach((feature) => {
        selections[feature] = enabledSet.has(feature);
      });
    }
    const languages = hashParams.has("langs")
      ? (hashParams.get("langs") || "").split(",").map((s) => s.trim().toUpperCase()).filter(Boolean)
      : getUiLanguages().map((l) => l.code);
    return { kind: "url", baseProfile, selections, languages };
  }

  if (
    queryParams.has("profile") ||
    queryParams.has("langs") ||
    Object.keys(FEATURES).some((f) => queryParams.has(f))
  ) {
    const requested = queryParams.get("profile");
    const baseProfile = PROFILES[requested] ? requested : "standard";
    const selections = profileToSelections(baseProfile);
    Object.keys(FEATURES).forEach((feature) => {
      const parsed = parseBooleanToken(queryParams.get(feature));
      if (parsed !== null) selections[feature] = parsed;
    });
    const languages = queryParams.has("langs")
      ? (queryParams.get("langs") || "").split(",").map((s) => s.trim().toUpperCase()).filter(Boolean)
      : getUiLanguages().map((l) => l.code);
    return { kind: "url", baseProfile, selections, languages };
  }

  throw new Error("URL does not contain configurator parameters (?profile= or #l=).");
}

export function parseSettingsJsonConfig(text) {
  let obj;
  try {
    obj = JSON.parse(text);
  } catch (err) {
    throw new Error(`Invalid JSON: ${err.message}`);
  }
  if (!obj || typeof obj !== "object" || Array.isArray(obj)) {
    throw new Error("settings.json must be a JSON object.");
  }

  // Compatibility migration: map legacy forkdrift theme strings to theme index 3
  const migrated = { ...obj };
  if (typeof migrated.uiTheme === "string" && /fork.?drift|madeinalab/i.test(migrated.uiTheme)) {
    migrated.uiTheme = 3;
  }

  return {
    kind: "settings",
    settings: migrated,
  };
}

export function parseImportedConfig(text) {
  const trimmed = (text || "").trim();
  if (!trimmed) {
    throw new Error("Paste a settings.json, platformio-custom.ini, or share URL, or choose a file.");
  }

  if (trimmed.startsWith("{")) {
    return parseSettingsJsonConfig(trimmed);
  }
  if (/-DENABLE_[A-Z0-9_]+=[01]/.test(trimmed) || /\[env:/i.test(trimmed)) {
    return parseIniConfig(trimmed);
  }
  if (
    /^https?:\/\//i.test(trimmed) ||
    trimmed.startsWith("#") ||
    trimmed.startsWith("?") ||
    /(^|[#?&])(l|f|profile|langs)=/.test(trimmed)
  ) {
    return parseShareUrlConfig(trimmed);
  }

  throw new Error("Unrecognized format. Supported inputs: settings.json, platformio-custom.ini, or a configurator share URL.");
}
