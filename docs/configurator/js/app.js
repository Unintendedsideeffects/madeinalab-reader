/* MADEINALAB Configurator — Main entrypoint */

import { COMPARISON_ROWS, LOADOUTS } from "./catalog.js";
import {
  MAX_FLASH_MB,
  computeProfileSizeMb,
  computeSizeMb,
  formatFlashFree,
  formatFlashPercentage,
  formatFlashTotal,
} from "./budget.js";
import {
  XTEINK_FLASHER_URL,
  buildFlags,
  buildGitHubActionsUrl,
  buildIni,
  buildLocalBuildScript,
  buildShareUrl,
  copyToClipboard,
  downloadTextFile,
  getPresetDownloadUrls,
} from "./export.js";
import { createStore, profileToSelections } from "./state.js";
import { initFeatures } from "./features.js";
import { initPreview } from "./preview.js";
import { initSetupSection } from "./setup-files.js";

function el(tag, className, text) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text != null) node.textContent = text;
  return node;
}

function initHero({ store, gridEl, tableBodyEl, onJumpCustomize }) {
  const downloads = getPresetDownloadUrls();
  const cardRefs = new Map();

  gridEl.textContent = "";
  for (const loadout of LOADOUTS) {
    const sizeMb = computeProfileSizeMb(loadout.id);
    const pct = Math.round((sizeMb / MAX_FLASH_MB) * 100);
    const card = el("article", "loadout-card");
    card.dataset.loadout = loadout.id;

    const top = el("div", "loadout-top");
    const nameWrap = el("div", null);
    const h3 = el("h3", "loadout-name", loadout.name);
    nameWrap.appendChild(h3);
    if (loadout.recommended) {
      const rec = el("span", "chip chip-solid", "Recommended");
      rec.style.marginTop = "6px";
      nameWrap.appendChild(rec);
    }
    const sizePill = el("span", "loadout-size", `~${sizeMb.toFixed(1)} MB · ${pct}%`);
    top.append(nameWrap, sizePill);

    const desc = el("p", "loadout-desc", loadout.tagline);
    const ul = el("ul", "loadout-highlights");
    loadout.highlights.forEach((line) => ul.appendChild(el("li", null, line)));

    const body = el("div", null);
    body.append(top, desc, ul);

    const actions = el("div", "loadout-actions");
    const primaryRow = el("div", "btn-row");
    const dlLink = el("a", loadout.recommended ? "btn btn-primary" : "btn", `Download ${loadout.name}`);
    dlLink.href = downloads.files[loadout.id];
    dlLink.setAttribute("download", loadout.filename);
    dlLink.style.flex = "1";

    const selectBtn = el("button", "btn", "Customize");
    selectBtn.type = "button";
    selectBtn.addEventListener("click", () => {
      store.applyProfile(loadout.id);
      onJumpCustomize();
    });
    primaryRow.append(dlLink, selectBtn);

    const links = el("div", "loadout-links");
    const flashLink = el("a", null, "Flash in browser →");
    flashLink.href = XTEINK_FLASHER_URL;
    flashLink.target = "_blank";
    flashLink.rel = "noopener noreferrer";
    const relLink = el("a", null, "All releases →");
    relLink.href = downloads.releasesUrl;
    relLink.target = "_blank";
    relLink.rel = "noopener noreferrer";
    links.append(flashLink, relLink);

    actions.append(primaryRow, links);
    card.append(body, actions);
    gridEl.appendChild(card);
    cardRefs.set(loadout.id, card);
  }

  // Comparison table
  tableBodyEl.textContent = "";
  const profileMaps = {
    lean: profileToSelections("lean"),
    standard: profileToSelections("standard"),
    full: profileToSelections("full"),
  };
  for (const row of COMPARISON_ROWS) {
    const tr = document.createElement("tr");
    tr.appendChild(el("td", null, row.label));
    for (const id of ["lean", "standard", "full"]) {
      const on = row.check(profileMaps[id]);
      const td = el("td", null, on ? "●" : "○");
      td.dataset.presetCol = id;
      td.setAttribute("aria-label", on ? "Included" : "Not included");
      tr.appendChild(td);
    }
    tableBodyEl.appendChild(tr);
  }

  return {
    sync(snapshot) {
      const active = snapshot.matchingProfile;
      for (const [id, card] of cardRefs.entries()) {
        card.classList.toggle("is-active", id === active);
      }
      document.querySelectorAll("[data-preset-col]").forEach((cell) => {
        cell.classList.toggle("is-active-col", cell.dataset.presetCol === active);
      });
    },
  };
}

function initExportDialog({ dialogEl, store }) {
  const closeBtn = dialogEl.querySelector("#export-dialog-close");
  const overWarning = dialogEl.querySelector("#export-over-warning");
  const flagsArea = dialogEl.querySelector("#flags-output");
  const cmdArea = dialogEl.querySelector("#command-output");
  const iniArea = dialogEl.querySelector("#ini-output");
  const shareArea = dialogEl.querySelector("#share-output");

  const copyCmdBtn = dialogEl.querySelector("#copy-command");
  const copyFlagsBtn = dialogEl.querySelector("#copy-flags");
  const copyShareBtn = dialogEl.querySelector("#copy-share");
  const dlShBtn = dialogEl.querySelector("#download-build-sh");
  const dlIniBtn = dialogEl.querySelector("#download-ini");
  const ghLink = dialogEl.querySelector("#build-link");

  let latestSnapshot = store.getSnapshot();
  let latestOver = false;

  function sync(snapshot) {
    latestSnapshot = snapshot;
    const sizeMb = computeSizeMb(snapshot.selections, snapshot.selectedLanguages);
    latestOver = sizeMb > MAX_FLASH_MB;

    flagsArea.value = buildFlags(snapshot.selections);
    cmdArea.value = buildLocalBuildScript(snapshot);
    iniArea.value = buildIni(snapshot);
    shareArea.value = buildShareUrl(snapshot);
    ghLink.href = buildGitHubActionsUrl(snapshot);

    overWarning.hidden = !latestOver;
    dlShBtn.disabled = latestOver;
    dlIniBtn.disabled = latestOver;
    copyCmdBtn.disabled = latestOver;
    copyFlagsBtn.disabled = latestOver;
    ghLink.setAttribute("aria-disabled", latestOver ? "true" : "false");
    if (latestOver) {
      ghLink.style.pointerEvents = "none";
      ghLink.style.opacity = "0.5";
    } else {
      ghLink.style.pointerEvents = "";
      ghLink.style.opacity = "";
    }
  }

  copyCmdBtn.addEventListener("click", () => copyToClipboard(cmdArea.value, copyCmdBtn));
  copyFlagsBtn.addEventListener("click", () => copyToClipboard(flagsArea.value, copyFlagsBtn));
  copyShareBtn.addEventListener("click", () => copyToClipboard(shareArea.value, copyShareBtn));
  dlShBtn.addEventListener("click", () => {
    if (!latestOver) downloadTextFile("build.sh", cmdArea.value + "\n", "text/x-shellscript");
  });
  dlIniBtn.addEventListener("click", () => {
    if (!latestOver) downloadTextFile("platformio-custom.ini", iniArea.value, "text/plain");
  });

  closeBtn.addEventListener("click", () => dialogEl.close());
  dialogEl.addEventListener("click", (e) => {
    if (e.target === dialogEl) dialogEl.close();
  });

  return {
    sync,
    open() {
      sync(latestSnapshot);
      dialogEl.showModal();
    },
  };
}

function initBuildBars({ store, exportDialog }) {
  const desktopLoadout = document.querySelector("#desktop-bar-loadout");
  const desktopSize = document.querySelector("#desktop-bar-size");
  const desktopFill = document.querySelector("#desktop-bar-fill");
  const desktopSub = document.querySelector("#desktop-bar-sub");
  const desktopExportBtn = document.querySelector("#desktop-export-btn");

  const mobileLoadout = document.querySelector("#mobile-bar-loadout");
  const mobileSize = document.querySelector("#mobile-bar-size");
  const mobileFill = document.querySelector("#mobile-bar-fill");
  const mobileSub = document.querySelector("#mobile-bar-sub");
  const mobileToggleBtn = document.querySelector("#mobile-bar-toggle");
  const mobileDrawer = document.querySelector("#mobile-bar-drawer");
  const mobileExportBtn = document.querySelector("#mobile-export-btn");
  const mobileCopyBtn = document.querySelector("#mobile-copy-cmd-btn");
  const mobileDlIniBtn = document.querySelector("#mobile-dl-ini-btn");
  const mobileDlShBtn = document.querySelector("#mobile-dl-sh-btn");
  const mobileGhLink = document.querySelector("#mobile-gh-link");

  let currentSnap = store.getSnapshot();
  let currentOver = false;

  desktopExportBtn.addEventListener("click", () => exportDialog.open());
  mobileExportBtn.addEventListener("click", () => exportDialog.open());

  mobileToggleBtn.addEventListener("click", () => {
    const expanded = mobileToggleBtn.getAttribute("aria-expanded") === "true";
    mobileToggleBtn.setAttribute("aria-expanded", expanded ? "false" : "true");
    mobileDrawer.hidden = expanded;
    mobileToggleBtn.textContent = expanded ? "Export ▲" : "Close ▼";
  });

  mobileCopyBtn.addEventListener("click", () => {
    if (!currentOver) copyToClipboard(buildLocalBuildScript(currentSnap), mobileCopyBtn);
  });
  mobileDlIniBtn.addEventListener("click", () => {
    if (!currentOver) downloadTextFile("platformio-custom.ini", buildIni(currentSnap), "text/plain");
  });
  mobileDlShBtn.addEventListener("click", () => {
    if (!currentOver) downloadTextFile("build.sh", buildLocalBuildScript(currentSnap) + "\n", "text/x-shellscript");
  });

  function sync(snapshot) {
    currentSnap = snapshot;
    const sizeMb = computeSizeMb(snapshot.selections, snapshot.selectedLanguages);
    const pct = (sizeMb / MAX_FLASH_MB) * 100;
    const over = sizeMb > MAX_FLASH_MB;
    const near = !over && pct >= 90;
    currentOver = over;

    const enabledCount = Object.keys(FEATURES).filter((f) => snapshot.selections[f]).length;
    const loadoutText = snapshot.matchingProfile
      ? snapshot.matchingProfile.charAt(0).toUpperCase() + snapshot.matchingProfile.slice(1)
      : `Custom (${snapshot.baseProfile})`;
    const sizeLabel = `${formatFlashTotal(sizeMb)} / ${MAX_FLASH_MB.toFixed(1)} MB`;
    const subLabel = over
      ? `Over capacity (${formatFlashPercentage(pct)}) · ${enabledCount} features`
      : `${enabledCount} features · ${formatFlashFree(MAX_FLASH_MB - sizeMb)}`;

    const applyBar = (loadoutEl, sizeEl, fillEl, subEl) => {
      if (loadoutEl) loadoutEl.textContent = loadoutText;
      if (sizeEl) sizeEl.textContent = sizeLabel;
      if (subEl) subEl.textContent = subLabel;
      if (fillEl) {
        fillEl.style.width = `${Math.min(pct, 100)}%`;
        fillEl.classList.toggle("warn", near);
        fillEl.classList.toggle("over", over);
      }
    };

    applyBar(desktopLoadout, desktopSize, desktopFill, desktopSub);
    applyBar(mobileLoadout, mobileSize, mobileFill, mobileSub);

    desktopExportBtn.textContent = over ? "Over limit" : "Export build";
    desktopExportBtn.disabled = over;
    mobileExportBtn.disabled = over;
    mobileCopyBtn.disabled = over;
    mobileDlIniBtn.disabled = over;
    mobileDlShBtn.disabled = over;
    if (mobileGhLink) {
      mobileGhLink.href = buildGitHubActionsUrl(snapshot);
      mobileGhLink.style.pointerEvents = over ? "none" : "";
      mobileGhLink.style.opacity = over ? "0.5" : "";
    }
  }

  return { sync };
}

function boot() {
  const store = createStore();
  const preview = initPreview({ root: document.querySelector("#device-preview") });
  const exportDialog = initExportDialog({
    dialogEl: document.querySelector("#export-dialog"),
    store,
  });
  const buildBars = initBuildBars({ store, exportDialog });

  const hero = initHero({
    store,
    gridEl: document.querySelector("#loadout-grid"),
    tableBodyEl: document.querySelector("#compare-tbody"),
    onJumpCustomize: () => {
      document.querySelector("#customize")?.scrollIntoView({ behavior: "smooth" });
    },
  });

  const features = initFeatures({
    store,
    navRoot: document.querySelector("#cat-nav"),
    groupsRoot: document.querySelector("#feature-groups"),
    originFilterRoot: document.querySelector("#origin-filter-bar"),
    searchInput: document.querySelector("#feature-search"),
    searchClear: document.querySelector("#feature-search-clear"),
    searchStatus: document.querySelector("#feature-search-status"),
    noFontBanner: document.querySelector("#no-font-warning"),
    onHoverFeature: (id) => preview.hintFeature(id),
  });

  const setup = initSetupSection({
    root: document.querySelector("#setup"),
    onSettingsChange: (settings, opts) => preview.updateSettings(settings, opts),
    onWallpaperPreview: (dataUrl) => preview.setWallpaperPreview(dataUrl),
  });

  // Preset quick-switcher buttons inside Customize toolbar
  document.querySelectorAll("[data-quick-loadout]").forEach((btn) => {
    btn.addEventListener("click", () => store.applyProfile(btn.dataset.quickLoadout));
  });

  function syncAll(snapshot) {
    hero.sync(snapshot);
    features.sync(snapshot);
    preview.updateSelections(snapshot.selections);
    setup.updateSelections(snapshot.selections);
    buildBars.sync(snapshot);
    exportDialog.sync(snapshot);

    document.querySelectorAll("[data-quick-loadout]").forEach((btn) => {
      const active = btn.dataset.quickLoadout === snapshot.matchingProfile;
      btn.classList.toggle("is-active", active);
      btn.setAttribute("aria-pressed", active ? "true" : "false");
    });
  }

  store.subscribe(syncAll);
  syncAll(store.getSnapshot());

  // Clean read/write API for automated parity testing
  window.__CONFIGURATOR_API__ = {
    applyProfile: (name) => store.applyProfile(name),
    toggleFeature: (id, enabled) => store.toggleFeature(id, enabled),
    setLanguages: (codes) => store.setLanguages(codes),
    getSnapshot: () => store.getSnapshot(),
    getBuildOutputs: () => {
      const snap = store.getSnapshot();
      return {
        flags: buildFlags(snap.selections),
        ini: buildIni(snap),
        buildSh: buildLocalBuildScript(snap),
        ghUrl: buildGitHubActionsUrl(snap),
        sizeMb: computeSizeMb(snap.selections, snap.selectedLanguages),
      };
    },
    setup,
  };
}

if (document.readyState === "loading") {
  document.addEventListener("DOMContentLoaded", boot);
} else {
  boot();
}
