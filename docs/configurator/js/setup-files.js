/* MADEINALAB Configurator — Section 03: Device Setup Files
   Settings (settings.json), Wi-Fi (wifi.json), Catalogs (opds.json),
   Reading Sync (koreader.json), Wallpaper Studio, Plugins, and Fonts. */

import { downloadTextFile } from "./export.js";
import { initWallpaperStudio } from "./wallpaper.js";

const EXTRA_DEFAULTS = {
  frontButtonLayout: 0,
  frontButtonBack: 0,
  frontButtonConfirm: 1,
  frontButtonLeft: 2,
  frontButtonRight: 3,
};

function el(tag, className, text) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text != null) node.textContent = text;
  return node;
}

export function deriveKoreaderSyncUrl(raw) {
  let v = (raw || "").trim();
  if (v === "") return "";
  if (!/^https?:\/\//i.test(v)) v = "http://" + v;
  try {
    return new URL(v).origin + "/api/koreader";
  } catch {
    return "";
  }
}

export function initSetupSection({ root, onSettingsChange, onWallpaperPreview }) {
  const tabButtons = Array.from(root.querySelectorAll('[role="tab"][data-setup-tab]'));
  const tabPanels = Array.from(root.querySelectorAll('[role="tabpanel"][data-setup-panel]'));

  function selectTab(tabId, { focus = false } = {}) {
    tabButtons.forEach((btn) => {
      const selected = btn.dataset.setupTab === tabId;
      btn.setAttribute("aria-selected", selected ? "true" : "false");
      btn.tabIndex = selected ? 0 : -1;
      if (selected && focus) btn.focus();
    });
    tabPanels.forEach((panel) => {
      panel.hidden = panel.dataset.setupPanel !== tabId;
    });
  }

  tabButtons.forEach((btn, idx) => {
    btn.addEventListener("click", () => selectTab(btn.dataset.setupTab));
    btn.addEventListener("keydown", (e) => {
      let nextIdx = null;
      if (e.key === "ArrowRight") nextIdx = (idx + 1) % tabButtons.length;
      else if (e.key === "ArrowLeft") nextIdx = (idx - 1 + tabButtons.length) % tabButtons.length;
      else if (e.key === "Home") nextIdx = 0;
      else if (e.key === "End") nextIdx = tabButtons.length - 1;
      if (nextIdx !== null) {
        e.preventDefault();
        selectTab(tabButtons[nextIdx].dataset.setupTab, { focus: true });
      }
    });
  });

  /* ── 1. Settings (settings.json) ──────────────────────────── */
  const schemaSettings = Array.isArray(window.CONFIGURATOR_SETTINGS_SCHEMA?.settings)
    ? window.CONFIGURATOR_SETTINGS_SCHEMA.settings
    : [];
  const SETTINGS_UI = window.ConfiguratorSettingsDeviceUi;
  const DEFAULTS = {
    ...Object.fromEntries(schemaSettings.map((s) => [s.key, s.default])),
    ...EXTRA_DEFAULTS,
  };
  let settingsValues = { ...DEFAULTS };
  let currentSelections = {};
  let activeSettingsSubtab = 0;

  const settingsSubtabsRoot = root.querySelector("#settings-subtabs");
  const settingsFormRoot = root.querySelector("#settings-form-root");
  const settingsDownloadBtn = root.querySelector("#settings-download-btn");
  const settingsResetBtn = root.querySelector("#settings-reset-btn");

  function getSettingDefault(setting, active) {
    if (setting.key === "backgroundServerMode") {
      return active.smart_network ? 1 : 0;
    }
    return DEFAULTS[setting.key];
  }

  function getAllowedEnumValues(setting, active) {
    return (setting.options || [])
      .filter((opt) => !opt.featureKey || active[opt.featureKey])
      .map((opt) => opt.value);
  }

  function sanitizeSettings(raw, selections) {
    const normalized = { ...DEFAULTS, ...raw };
    const active = selections || {};

    schemaSettings.forEach((setting) => {
      const featureEnabled = !setting.featureKey || active[setting.featureKey];
      const defVal = getSettingDefault(setting, active);
      if (!featureEnabled) {
        normalized[setting.key] = defVal;
        return;
      }
      if (setting.type === "enum") {
        const allowed = getAllowedEnumValues(setting, active);
        if (!allowed.includes(normalized[setting.key])) {
          normalized[setting.key] = allowed.includes(defVal) ? defVal : (allowed[0] ?? defVal);
        }
      }
      if (setting.visibleWhen) {
        const parentVal = normalized[setting.visibleWhen.key];
        if (
          (setting.visibleWhen.eq !== undefined && parentVal !== setting.visibleWhen.eq) ||
          (setting.visibleWhen.ne !== undefined && parentVal === setting.visibleWhen.ne) ||
          (setting.visibleWhen.eqAnyOf && !setting.visibleWhen.eqAnyOf.includes(parentVal))
        ) {
          normalized[setting.key] = defVal;
        }
      }
    });
    return normalized;
  }

  function readSettings() {
    return sanitizeSettings({ ...settingsValues, ...EXTRA_DEFAULTS }, currentSelections);
  }

  function buildSettingsPayload(settings = readSettings(), selections = currentSelections) {
    const out = {};
    const defaults = sanitizeSettings({ ...DEFAULTS }, selections);

    schemaSettings.forEach((setting) => {
      const key = setting.key;
      const val = settings[key];
      const def = defaults[key];
      if (val === undefined) return;
      if (typeof val === "number" && val === def) return;
      if (typeof val === "string" && val === def) return;

      if (Array.isArray(setting.emits) && setting.emits.length > 0) {
        setting.emits.forEach((emit) => {
          out[emit.key] = emit.values[val] ?? emit.values[0];
        });
        return;
      }
      out[key] = val;
    });
    return out;
  }

  function renderSettingsForm() {
    const values = readSettings();
    const active = currentSelections || {};
    const tabs = SETTINGS_UI?.SETTINGS_TABS || [];
    const topicsByTab = SETTINGS_UI?.SETTINGS_TAB_TOPICS || [];

    settingsSubtabsRoot.textContent = "";
    tabs.forEach((tab, idx) => {
      const btn = el("button", "settings-subtab", tab.label);
      btn.type = "button";
      btn.setAttribute("role", "tab");
      btn.setAttribute("aria-selected", idx === activeSettingsSubtab ? "true" : "false");
      btn.addEventListener("click", () => {
        activeSettingsSubtab = idx;
        renderSettingsForm();
      });
      settingsSubtabsRoot.appendChild(btn);
    });

    settingsFormRoot.textContent = "";
    const byKey = new Map(schemaSettings.map((s) => [s.key, s]));
    const tabMeta = tabs[activeSettingsSubtab];
    const topics = topicsByTab[activeSettingsSubtab] || [];

    const renderSettingRow = (setting) => {
      if (!SETTINGS_UI.isSettingVisible(setting, values, active)) return null;
      if (setting.featureKey && !active[setting.featureKey]) return null;

      const row = el("div", "settings-row");
      const labelWrap = el("div", null);
      const inputId = `setting-input-${setting.key}`;
      const label = document.createElement("label");
      label.className = "settings-row-label";
      label.htmlFor = inputId;
      label.textContent = setting.label;
      labelWrap.appendChild(label);

      const controlWrap = el("div", null);
      if (setting.type === "enum") {
        const select = document.createElement("select");
        select.id = inputId;
        const allowed = SETTINGS_UI.getAllowedOptions(setting, active);
        allowed.forEach((opt) => {
          const o = document.createElement("option");
          o.value = String(opt.value);
          o.textContent = opt.label;
          if (values[setting.key] === opt.value) o.selected = true;
          select.appendChild(o);
        });
        select.addEventListener("change", () => {
          settingsValues[setting.key] = Number(select.value);
          renderSettingsForm();
          if (onSettingsChange) {
            onSettingsChange(readSettings(), { showSleep: setting.key.startsWith("sleep") });
          }
        });
        controlWrap.appendChild(select);
      } else if (setting.type === "toggle") {
        const sw = el("button", "switch");
        sw.type = "button";
        sw.id = inputId;
        sw.setAttribute("role", "switch");
        sw.setAttribute("aria-checked", values[setting.key] ? "true" : "false");
        sw.addEventListener("click", () => {
          settingsValues[setting.key] = values[setting.key] ? 0 : 1;
          renderSettingsForm();
          if (onSettingsChange) onSettingsChange(readSettings(), {});
        });
        controlWrap.appendChild(sw);
      } else if (setting.type === "int" || setting.type === "number") {
        const inp = document.createElement("input");
        inp.type = "number";
        inp.id = inputId;
        if (setting.min !== undefined) inp.min = String(setting.min);
        if (setting.max !== undefined) inp.max = String(setting.max);
        if (setting.step !== undefined) inp.step = String(setting.step);
        inp.value = String(values[setting.key] ?? "");
        inp.addEventListener("input", () => {
          const n = Number(inp.value);
          if (!Number.isNaN(n)) {
            settingsValues[setting.key] = n;
            if (onSettingsChange) onSettingsChange(readSettings(), {});
          }
        });
        controlWrap.appendChild(inp);
      } else {
        const inp = document.createElement("input");
        inp.type = "text";
        inp.id = inputId;
        if (setting.maxLength) inp.maxLength = setting.maxLength;
        inp.value = String(values[setting.key] ?? "");
        inp.addEventListener("input", () => {
          settingsValues[setting.key] = inp.value;
          if (onSettingsChange) onSettingsChange(readSettings(), {});
        });
        controlWrap.appendChild(inp);
      }

      row.appendChild(labelWrap);
      row.appendChild(controlWrap);
      return row;
    };

    const placedKeys = new Set();
    if (topics.length > 0) {
      topics.forEach((topic) => {
        if (topic.headerOnly) return;
        const rows = [];
        for (const key of topic.keys) {
          const s = byKey.get(key);
          if (!s) continue;
          placedKeys.add(key);
          const row = renderSettingRow(s);
          if (row) rows.push(row);
        }
        if (rows.length === 0) return;
        const box = el("div", "settings-topic");
        if (topic.label) box.appendChild(el("div", "settings-topic-head", topic.label));
        rows.forEach((r) => box.appendChild(r));
        settingsFormRoot.appendChild(box);
      });
    }

    // Any remaining visible settings in this tab's categories
    if (tabMeta) {
      const extraRows = [];
      for (const s of schemaSettings) {
        if (placedKeys.has(s.key)) continue;
        if (!tabMeta.categories.includes(s.category)) continue;
        const row = renderSettingRow(s);
        if (row) extraRows.push(row);
      }
      if (extraRows.length > 0) {
        const box = el("div", "settings-topic");
        box.appendChild(el("div", "settings-topic-head", tabMeta.label));
        extraRows.forEach((r) => box.appendChild(r));
        settingsFormRoot.appendChild(box);
      }
    }
  }

  settingsDownloadBtn.addEventListener("click", () => {
    const json = JSON.stringify(buildSettingsPayload(), null, 2);
    downloadTextFile("settings.json", json, "application/json");
  });

  if (settingsResetBtn) {
    settingsResetBtn.addEventListener("click", () => {
      settingsValues = { ...DEFAULTS };
      renderSettingsForm();
      if (onSettingsChange) onSettingsChange(readSettings(), {});
    });
  }

  /* ── 2. Wi-Fi (wifi.json) ─────────────────────────────────── */
  const wifiListEl = root.querySelector("#wifi-network-list");
  const wifiEmptyEl = root.querySelector("#wifi-empty-hint");
  const wifiAddBtn = root.querySelector("#wifi-add-btn");
  const wifiDownloadBtn = root.querySelector("#wifi-download-btn");
  let wifiNetworks = [];

  function buildWifiPayload() {
    return {
      lastConnectedSsid: "",
      credentials: wifiNetworks
        .filter((n) => n.ssid.trim())
        .map((n) => ({ ssid: n.ssid, password: n.password })),
    };
  }

  function renderWifiList() {
    wifiListEl.querySelectorAll(".entry-card").forEach((n) => n.remove());
    wifiEmptyEl.hidden = wifiNetworks.length > 0;
    wifiDownloadBtn.disabled = wifiNetworks.length === 0;
    wifiAddBtn.disabled = wifiNetworks.length >= 8;

    wifiNetworks.forEach((net, idx) => {
      const card = el("div", "entry-card");
      const head = el("div", "entry-card-head");
      head.appendChild(el("span", "entry-card-title", `Network ${idx + 1}`));
      const rmBtn = el("button", "btn btn-sm", "Remove");
      rmBtn.type = "button";
      rmBtn.addEventListener("click", () => {
        wifiNetworks.splice(idx, 1);
        renderWifiList();
      });
      head.appendChild(rmBtn);
      card.appendChild(head);

      const grid = el("div", "form-grid");
      const ssidField = el("div", "field");
      const ssidId = `wifi-ssid-${idx}`;
      const ssidLbl = el("label", null, "SSID");
      ssidLbl.htmlFor = ssidId;
      const ssidInp = document.createElement("input");
      ssidInp.id = ssidId;
      ssidInp.className = "wifi-ssid";
      ssidInp.type = "text";
      ssidInp.maxLength = 32;
      ssidInp.placeholder = "Network name";
      ssidInp.autocomplete = "off";
      ssidInp.spellcheck = false;
      ssidInp.value = net.ssid;
      ssidInp.addEventListener("input", () => { wifiNetworks[idx].ssid = ssidInp.value; });
      ssidField.append(ssidLbl, ssidInp);

      const passField = el("div", "field");
      const passId = `wifi-pass-${idx}`;
      const passLbl = el("label", null, "Password");
      passLbl.htmlFor = passId;
      const passInp = document.createElement("input");
      passInp.id = passId;
      passInp.className = "wifi-pass";
      passInp.type = "password";
      passInp.maxLength = 63;
      passInp.placeholder = "Leave blank for open networks";
      passInp.autocomplete = "new-password";
      passInp.value = net.password;
      passInp.addEventListener("input", () => { wifiNetworks[idx].password = passInp.value; });
      passField.append(passLbl, passInp);

      grid.append(ssidField, passField);
      card.appendChild(grid);
      wifiListEl.appendChild(card);
    });
  }

  wifiAddBtn.addEventListener("click", () => {
    if (wifiNetworks.length >= 8) return;
    wifiNetworks.push({ ssid: "", password: "" });
    renderWifiList();
    const inputs = wifiListEl.querySelectorAll(".wifi-ssid");
    if (inputs.length) inputs[inputs.length - 1].focus();
  });

  wifiDownloadBtn.addEventListener("click", () => {
    downloadTextFile("wifi.json", JSON.stringify(buildWifiPayload(), null, 2), "application/json");
  });

  /* ── 3. Catalogs / OPDS (opds.json) ───────────────────────── */
  const opdsListEl = root.querySelector("#opds-server-list");
  const opdsEmptyEl = root.querySelector("#opds-empty-hint");
  const opdsAddBtn = root.querySelector("#opds-add-btn");
  const opdsDownloadBtn = root.querySelector("#opds-download-btn");
  let opdsServers = [];

  function buildOpdsPayload() {
    return {
      servers: opdsServers
        .filter((s) => s.url.trim())
        .map((s) => ({ name: s.name, url: s.url, username: s.username, password: s.password })),
    };
  }

  function renderOpdsList() {
    opdsListEl.querySelectorAll(".entry-card").forEach((n) => n.remove());
    opdsEmptyEl.hidden = opdsServers.length > 0;
    opdsDownloadBtn.disabled = opdsServers.length === 0;
    opdsAddBtn.disabled = opdsServers.length >= 8;

    opdsServers.forEach((srv, idx) => {
      const card = el("div", "entry-card");
      const head = el("div", "entry-card-head");
      head.appendChild(el("span", "entry-card-title", `Catalog ${idx + 1}`));
      const actions = el("div", "btn-row");
      const testBtn = el("button", "btn btn-sm", "Test feed");
      testBtn.type = "button";
      const rmBtn = el("button", "btn btn-sm", "Remove");
      rmBtn.type = "button";
      rmBtn.addEventListener("click", () => {
        opdsServers.splice(idx, 1);
        renderOpdsList();
      });
      actions.append(testBtn, rmBtn);
      head.appendChild(actions);
      card.appendChild(head);

      const grid = el("div", "form-grid");
      const makeField = (labelText, cls, type, placeholder, key) => {
        const f = el("div", "field");
        const id = `opds-${key}-${idx}`;
        const l = el("label", null, labelText);
        l.htmlFor = id;
        const inp = document.createElement("input");
        inp.id = id;
        inp.className = cls;
        inp.type = type;
        inp.placeholder = placeholder;
        inp.autocomplete = type === "password" ? "new-password" : "off";
        inp.spellcheck = false;
        inp.value = srv[key];
        inp.addEventListener("input", () => { opdsServers[idx][key] = inp.value; });
        f.append(l, inp);
        return f;
      };

      grid.append(
        makeField("Name", "opds-name", "text", "My Library", "name"),
        makeField("OPDS URL", "opds-url", "url", "https://example.org/opds", "url"),
        makeField("Username", "opds-user", "text", "Optional", "username"),
        makeField("Password", "opds-pass", "password", "Optional", "password"),
      );
      card.appendChild(grid);

      const testOut = el("div", "feature-desc", "");
      testOut.setAttribute("role", "status");
      card.appendChild(testOut);

      testBtn.addEventListener("click", async () => {
        const url = (opdsServers[idx].url || "").trim();
        if (!url) {
          testOut.textContent = "Enter an OPDS URL first.";
          return;
        }
        testOut.textContent = "Testing feed…";
        try {
          const headers = {};
          if (opdsServers[idx].username) {
            headers.Authorization = "Basic " + btoa(`${opdsServers[idx].username}:${opdsServers[idx].password}`);
          }
          const resp = await fetch(url, { headers, signal: AbortSignal.timeout(8000), mode: "cors", credentials: "omit" });
          if (!resp.ok) throw new Error(resp.status === 401 ? "Unauthorized — check credentials" : `HTTP ${resp.status}`);
          const xml = await resp.text();
          const doc = new DOMParser().parseFromString(xml, "application/xml");
          if (doc.querySelector("parsererror") || !doc.documentElement || !/feed$/i.test(doc.documentElement.localName || doc.documentElement.nodeName)) {
            throw new Error("Response is not a valid OPDS Atom feed");
          }
          const entries = doc.getElementsByTagNameNS("http://www.w3.org/2005/Atom", "entry").length;
          testOut.textContent = `Valid OPDS feed (${entries} entries).`;
        } catch (err) {
          if (err.name === "AbortError") testOut.textContent = "Timed out reaching feed.";
          else if (err instanceof TypeError) testOut.textContent = "Unreachable or blocked by browser CORS (the X4 fetches directly without CORS).";
          else testOut.textContent = err.message || "Feed validation failed.";
        }
      });

      opdsListEl.appendChild(card);
    });
  }

  opdsAddBtn.addEventListener("click", () => {
    if (opdsServers.length >= 8) return;
    opdsServers.push({ name: "", url: "", username: "", password: "" });
    renderOpdsList();
    const inputs = opdsListEl.querySelectorAll(".opds-url");
    if (inputs.length) inputs[inputs.length - 1].focus();
  });

  opdsDownloadBtn.addEventListener("click", () => {
    downloadTextFile("opds.json", JSON.stringify(buildOpdsPayload(), null, 2), "application/json");
  });

  /* ── 4. Reading Sync / KOReader (koreader.json) ───────────── */
  const koBaseInput = root.querySelector("#ko-base-url");
  const koUserInput = root.querySelector("#ko-username");
  const koPassInput = root.querySelector("#ko-password");
  const koDownloadBtn = root.querySelector("#ko-download-btn");
  const koDerivedEl = root.querySelector("#ko-derived-url");

  function buildKoreaderPayload() {
    const syncUrl = deriveKoreaderSyncUrl(koBaseInput.value);
    if (!syncUrl) return null;
    return {
      username: koUserInput.value,
      password: koPassInput.value,
      serverUrl: syncUrl,
      matchMethod: 1,
    };
  }

  function refreshKoreader() {
    const syncUrl = deriveKoreaderSyncUrl(koBaseInput.value);
    koDownloadBtn.disabled = !syncUrl;
    if (koDerivedEl) {
      koDerivedEl.textContent = syncUrl ? `Exported serverUrl: ${syncUrl}` : "";
    }
  }

  koBaseInput.addEventListener("input", refreshKoreader);
  koDownloadBtn.addEventListener("click", () => {
    const payload = buildKoreaderPayload();
    if (!payload) return;
    downloadTextFile("koreader.json", JSON.stringify(payload, null, 2), "application/json");
  });

  /* ── 5. Wallpaper Studio ──────────────────────────────────── */
  const wallpaperPanel = root.querySelector('[data-setup-panel="wallpaper"]');
  if (wallpaperPanel) {
    initWallpaperStudio({ root: wallpaperPanel, onPreviewChange: onWallpaperPreview });
  }

  /* Initial render */
  selectTab("settings");
  renderSettingsForm();
  renderWifiList();
  renderOpdsList();
  refreshKoreader();

  return {
    updateSelections(selections) {
      currentSelections = { ...selections };
      settingsValues = sanitizeSettings(settingsValues, currentSelections);
      renderSettingsForm();
      if (onSettingsChange) onSettingsChange(readSettings(), {});
    },
    // Clean test/API hooks for parity verification
    importSettings(rawObj) {
      const knownKeys = new Set(schemaSettings.map((s) => s.key));
      let applied = 0;
      const next = { ...DEFAULTS };
      for (const [key, value] of Object.entries(rawObj || {})) {
        if (knownKeys.has(key)) {
          next[key] = value;
          applied += 1;
        }
      }
      settingsValues = sanitizeSettings(next, currentSelections);
      selectTab("settings");
      renderSettingsForm();
      if (onSettingsChange) onSettingsChange(readSettings(), {});
      return { applied };
    },
    setSetting(key, value) {
      settingsValues[key] = value;
      renderSettingsForm();
      if (onSettingsChange) onSettingsChange(readSettings(), {});
    },
    setWifiNetworks(list) {
      wifiNetworks = list.map((n) => ({ ssid: n.ssid || "", password: n.password || "" }));
      renderWifiList();
    },
    setOpdsServers(list) {
      opdsServers = list.map((s) => ({
        name: s.name || "",
        url: s.url || "",
        username: s.username || "",
        password: s.password || "",
      }));
      renderOpdsList();
    },
    setKoreader({ baseUrl, username, password }) {
      koBaseInput.value = baseUrl || "";
      koUserInput.value = username || "";
      koPassInput.value = password || "";
      refreshKoreader();
    },
    getExports() {
      return {
        settingsJson: JSON.stringify(buildSettingsPayload(), null, 2),
        wifiJson: JSON.stringify(buildWifiPayload(), null, 2),
        opdsJson: JSON.stringify(buildOpdsPayload(), null, 2),
        koreaderJson: buildKoreaderPayload() ? JSON.stringify(buildKoreaderPayload(), null, 2) : "",
      };
    },
  };
}
