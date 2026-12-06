/* MADEINALAB Configurator — Reactive feature & language state, dependencies, URL hash + query sync */

import { getUiLanguages } from "./budget.js";

const STORAGE_KEY = "madeinalab_configurator_v1";
const LEGACY_STORAGE_KEY = "forkdrift_configurator_v2";

function parseBooleanParam(value) {
  if (value == null) return null;
  const normalized = value.toLowerCase();
  if (normalized === "1" || normalized === "true" || normalized === "yes" || normalized === "on") return true;
  if (normalized === "0" || normalized === "false" || normalized === "no" || normalized === "off") return false;
  return null;
}

export function profileToSelections(name) {
  const profile = PROFILES[name] || {};
  const selections = {};
  Object.keys(FEATURES).forEach((feature) => {
    selections[feature] = Boolean(profile[feature]);
  });
  return selections;
}

export function enableDependencies(feature, selections) {
  const parents = FEATURE_DEPENDENCIES[feature] || [];
  parents.forEach((parent) => {
    if (!selections[parent]) {
      selections[parent] = true;
      enableDependencies(parent, selections);
    }
  });
  const anyParents = FEATURE_DEPENDENCIES_ANY[feature] || [];
  if (anyParents.length > 0 && anyParents.every((p) => !selections[p])) {
    selections[anyParents[0]] = true;
    enableDependencies(anyParents[0], selections);
  }
}

export function disableDependents(feature, selections) {
  Object.keys(FEATURE_DEPENDENCIES).forEach((child) => {
    const parents = FEATURE_DEPENDENCIES[child] || [];
    if (parents.includes(feature) && selections[child]) {
      selections[child] = false;
      disableDependents(child, selections);
    }
  });
  Object.keys(FEATURE_DEPENDENCIES_ANY).forEach((child) => {
    const parents = FEATURE_DEPENDENCIES_ANY[child] || [];
    if (parents.includes(feature) && selections[child]) {
      const anyRemaining = parents.some((p) => p !== feature && selections[p]);
      if (!anyRemaining) {
        selections[child] = false;
        disableDependents(child, selections);
      }
    }
  });
}

export function applyCoupledFeatures(selections) {
  selections.opds = Boolean(selections.calibre_sync);
}

export function applyDependencyRules(selections, changedFeature = null, enabled = null) {
  if (changedFeature) {
    if (enabled) {
      enableDependencies(changedFeature, selections);
    } else {
      disableDependents(changedFeature, selections);
    }
  }
  Object.keys(FEATURE_DEPENDENCIES).forEach((child) => {
    const parents = FEATURE_DEPENDENCIES[child] || [];
    if (parents.some((parent) => !selections[parent])) selections[child] = false;
  });
  Object.keys(FEATURE_DEPENDENCIES_ANY).forEach((child) => {
    const parents = FEATURE_DEPENDENCIES_ANY[child] || [];
    if (parents.every((parent) => !selections[parent])) selections[child] = false;
  });
  applyCoupledFeatures(selections);
  // Disabled WIP features remain false
  if (Object.prototype.hasOwnProperty.call(selections, "ble_beacon")) {
    selections.ble_beacon = false;
  }
}

export function detectMatchingProfile(selections) {
  for (const profileName of Object.keys(PROFILES)) {
    const profileSelections = profileToSelections(profileName);
    const isMatch = Object.keys(FEATURES).every(
      (feature) => Boolean(selections[feature]) === Boolean(profileSelections[feature]),
    );
    if (isMatch) return profileName;
  }
  return null;
}


const PROFILE_ORDER = ["standard", "lean", "full"];

export function computeNearestLoadoutDiff(selections) {
  const names = [
    ...PROFILE_ORDER.filter((p) => Object.prototype.hasOwnProperty.call(PROFILES, p)),
    ...Object.keys(PROFILES).filter((p) => !PROFILE_ORDER.includes(p)),
  ];
  let best = null;
  for (const profileName of names) {
    const base = profileToSelections(profileName);
    const added = [];
    const removed = [];
    for (const feature of Object.keys(FEATURES)) {
      const cur = Boolean(selections[feature]);
      const def = Boolean(base[feature]);
      if (cur && !def) added.push(feature);
      else if (!cur && def) removed.push(feature);
    }
    const totalDiff = added.length + removed.length;
    if (!best || totalDiff < best.totalDiff) {
      best = {
        profile: profileName,
        added,
        removed,
        totalDiff,
        exact: totalDiff === 0,
      };
    }
  }
  return best || { profile: "standard", added: [], removed: [], totalDiff: 0, exact: true };
}

export function formatLoadoutDiff(diff) {
  if (!diff) return "Standard";
  const name = diff.profile.charAt(0).toUpperCase() + diff.profile.slice(1);
  if (diff.exact) return name;
  const parts = [];
  if (diff.added.length > 0) parts.push(`+ ${diff.added.length}`);
  if (diff.removed.length > 0) parts.push(`\u2212 ${diff.removed.length}`);
  return `${name} ${parts.join(" / ")}`;
}

export function isFeatureBlocked(feature, selections) {
  const parents = FEATURE_DEPENDENCIES[feature] || [];
  if (parents.some((parent) => !selections[parent])) return true;
  const anyParents = FEATURE_DEPENDENCIES_ANY[feature] || [];
  if (anyParents.length > 0 && anyParents.every((parent) => !selections[parent])) return true;
  return false;
}

export function getMissingParents(feature, selections) {
  const parents = FEATURE_DEPENDENCIES[feature] || [];
  const missing = parents.filter((parent) => !selections[parent]);
  if (missing.length > 0) return { kind: "all", missing };
  const anyParents = FEATURE_DEPENDENCIES_ANY[feature] || [];
  if (anyParents.length > 0 && anyParents.every((parent) => !selections[parent])) {
    return { kind: "any", missing: anyParents };
  }
  return null;
}

export function createStore() {
  const uiLanguages = getUiLanguages();
  const knownLangs = new Set(uiLanguages.map((l) => l.code));

  let baseProfile = "standard";
  let selections = profileToSelections("standard");
  let selectedLanguages = new Set(uiLanguages.map((l) => l.code));
  const listeners = new Set();

  function allLanguagesSelected() {
    return uiLanguages.every((lang) => selectedLanguages.has(lang.code));
  }

  function selectedLanguageCodes() {
    return uiLanguages.filter((lang) => selectedLanguages.has(lang.code)).map((lang) => lang.code);
  }

  function setLanguageSelection(codes) {
    selectedLanguages = new Set(
      codes.map((c) => String(c).trim().toUpperCase()).filter((c) => knownLangs.has(c)),
    );
    if (knownLangs.has("EN")) selectedLanguages.add("EN");
  }

  function loadInitialState() {
    const hashRaw = window.location.hash.replace(/^#/, "");
    const hashParams = new URLSearchParams(hashRaw);
    const searchParams = new URLSearchParams(window.location.search);

    if (hashParams.has("l") || hashParams.has("f") || hashParams.has("langs")) {
      const requested = hashParams.get("l");
      baseProfile = PROFILES[requested] ? requested : "standard";
      selections = profileToSelections(baseProfile);
      if (hashParams.has("f")) {
        const enabledSet = new Set(
          (hashParams.get("f") || "").split(",").map((s) => s.trim()).filter(Boolean),
        );
        Object.keys(FEATURES).forEach((feature) => {
          selections[feature] = enabledSet.has(feature);
        });
      }
      applyDependencyRules(selections, null, null);
      if (hashParams.has("langs")) {
        setLanguageSelection((hashParams.get("langs") || "").split(","));
      }
      return;
    }

    if (searchParams.has("profile") || searchParams.has("langs") || Object.keys(FEATURES).some((f) => searchParams.has(f))) {
      const requested = searchParams.get("profile");
      baseProfile = PROFILES[requested] ? requested : "standard";
      selections = profileToSelections(baseProfile);
      Object.keys(FEATURES).forEach((feature) => {
        const parsed = parseBooleanParam(searchParams.get(feature));
        if (parsed !== null) selections[feature] = parsed;
      });
      applyDependencyRules(selections, null, null);
      const langs = searchParams.get("langs");
      if (langs) setLanguageSelection(langs.split(","));
      return;
    }

    // Optional restore from localStorage if user previously edited on this browser
    try {
      const saved = JSON.parse(localStorage.getItem(STORAGE_KEY) || localStorage.getItem(LEGACY_STORAGE_KEY) || "null");
      if (saved && typeof saved === "object" && saved.selections) {
        baseProfile = PROFILES[saved.baseProfile] ? saved.baseProfile : "standard";
        selections = profileToSelections(baseProfile);
        Object.keys(FEATURES).forEach((f) => {
          if (typeof saved.selections[f] === "boolean") selections[f] = saved.selections[f];
        });
        applyDependencyRules(selections, null, null);
        if (Array.isArray(saved.languages)) setLanguageSelection(saved.languages);
        return;
      }
    } catch {
      // Ignore storage failures in private browsing
    }

    applyDependencyRules(selections, null, null);
  }

  function persistState(syncUrl = true) {
    const matching = detectMatchingProfile(selections);
    try {
      localStorage.setItem(
        STORAGE_KEY,
        JSON.stringify({
          baseProfile,
          selections,
          languages: selectedLanguageCodes(),
        }),
      );
    } catch {
      // Ignore storage quota errors
    }

    if (!syncUrl) return;
    try {
      const params = new URLSearchParams();
      params.set("l", matching || baseProfile);
      if (!matching) {
        const enabled = Object.keys(FEATURES).filter((f) => selections[f]);
        params.set("f", enabled.join(","));
      }
      if (!allLanguagesSelected()) {
        params.set("langs", selectedLanguageCodes().join(","));
      }
      const nextHash = "#" + params.toString();
      if (window.location.hash !== nextHash) {
        window.history.replaceState(null, "", nextHash);
      }
    } catch {
      // Ignore history restrictions
    }
  }

  function notify(meta = {}) {
    const snapshot = getSnapshot();
    listeners.forEach((fn) => fn(snapshot, meta));
  }

  function getSnapshot() {
    const matchingProfile = detectMatchingProfile(selections);
    return {
      baseProfile,
      matchingProfile,
      selectedProfile: matchingProfile || "custom",
      nearestDiff: computeNearestLoadoutDiff(selections),
      selections: { ...selections },
      selectedLanguages: new Set(selectedLanguages),
      allLanguagesSelected: allLanguagesSelected(),
      selectedLanguageCodes: selectedLanguageCodes(),
    };
  }

  loadInitialState();

  return {
    getSnapshot,
    subscribe(fn) {
      listeners.add(fn);
      return () => listeners.delete(fn);
    },
    importBuildConfig({ baseProfile: nextBase, selections: nextSelections, languages }, { syncUrl = true } = {}) {
      baseProfile = PROFILES[nextBase] ? nextBase : "standard";
      selections = profileToSelections(baseProfile);
      Object.keys(FEATURES).forEach((f) => {
        if (nextSelections && typeof nextSelections[f] === "boolean") {
          selections[f] = nextSelections[f];
        }
      });
      applyDependencyRules(selections, null, null);
      if (Array.isArray(languages)) {
        setLanguageSelection(languages);
      }
      persistState(syncUrl);
      notify({ type: "import" });
    },
    applyProfile(profileName, { syncUrl = true } = {}) {
      if (!PROFILES[profileName]) return;
      baseProfile = profileName;
      selections = profileToSelections(profileName);
      applyDependencyRules(selections, null, null);
      persistState(syncUrl);
      notify({ type: "profile", profileName });
    },
    toggleFeature(feature, enabled) {
      if (!Object.prototype.hasOwnProperty.call(FEATURES, feature)) return;
      if (feature === "ble_beacon") return;
      selections[feature] = Boolean(enabled);
      applyDependencyRules(selections, feature, Boolean(enabled));
      persistState(true);
      notify({ type: "feature", feature, enabled: selections[feature] });
    },
    toggleLanguage(code, enabled) {
      if (code === "EN" || !knownLangs.has(code)) return;
      if (enabled) selectedLanguages.add(code);
      else selectedLanguages.delete(code);
      persistState(true);
      notify({ type: "language", code, enabled });
    },
    selectAllLanguages() {
      selectedLanguages = new Set(uiLanguages.map((l) => l.code));
      persistState(true);
      notify({ type: "languages" });
    },
    selectEnglishOnly() {
      selectedLanguages = new Set(knownLangs.has("EN") ? ["EN"] : []);
      persistState(true);
      notify({ type: "languages" });
    },
    setLanguages(codes) {
      setLanguageSelection(codes);
      persistState(true);
      notify({ type: "languages" });
    },
  };
}
