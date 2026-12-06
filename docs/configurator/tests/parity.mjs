#!/usr/bin/env node
/**
 * Byte-for-byte output parity and runtime health test:
 * Compares OLD (git show fork-drift:docs/configurator/index.html) vs NEW (working tree)
 * across Lean, Standard, Full, and 2 custom configurations for:
 *   build flags, platformio-custom.ini, build.sh, settings.json, wifi.json, opds.json, koreader.json
 * Plus checks zero console errors, zero 404s, zero horizontal overflow at 1440px & 390px,
 * URL hash round-trip, and over-capacity export blocking.
 *
 * Usage: node docs/configurator/tests/parity.mjs
 */
import { execFileSync, spawn } from "node:child_process";
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import { fileURLToPath } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(__dirname, "../../..");
const docsRoot = path.join(repoRoot, "docs");

const oldIndexHtml = execFileSync(
  "git",
  ["show", "fork-drift:docs/configurator/index.html"],
  { cwd: repoRoot, encoding: "utf-8", maxBuffer: 10 * 1024 * 1024 },
);

const MIME = {
  ".html": "text/html; charset=utf-8",
  ".js": "application/javascript; charset=utf-8",
  ".mjs": "application/javascript; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".svg": "image/svg+xml",
  ".png": "image/png",
  ".md": "text/markdown; charset=utf-8",
};

function startServer() {
  return new Promise((resolve) => {
    const server = http.createServer((req, res) => {
      const reqUrl = new URL(req.url, "http://127.0.0.1");
      const pathname = decodeURIComponent(reqUrl.pathname);

      if (pathname === "/old/configurator/" || pathname === "/old/configurator/index.html") {
        res.writeHead(200, { "Content-Type": "text/html; charset=utf-8" });
        res.end(oldIndexHtml);
        return;
      }

      let rel = pathname;
      if (rel.startsWith("/old/")) rel = rel.slice("/old".length);
      else if (rel.startsWith("/new/")) rel = rel.slice("/new".length);

      if (rel.endsWith("/")) rel += "index.html";
      const filePath = path.resolve(docsRoot, "." + rel);
      if (!filePath.startsWith(docsRoot) || !fs.existsSync(filePath) || fs.statSync(filePath).isDirectory()) {
        res.writeHead(404, { "Content-Type": "text/plain" });
        res.end("Not Found: " + pathname);
        return;
      }

      const ext = path.extname(filePath).toLowerCase();
      res.writeHead(200, { "Content-Type": MIME[ext] || "application/octet-stream" });
      fs.createReadStream(filePath).pipe(res);
    });

    server.listen(0, "127.0.0.1", () => {
      const { port } = server.address();
      resolve({ server, port });
    });
  });
}

const PY_RUNNER = `
import json, sys, difflib
from playwright.sync_api import sync_playwright

port = int(sys.argv[1])
old_url = f"http://127.0.0.1:{port}/old/configurator/"
new_url = f"http://127.0.0.1:{port}/new/configurator/"

SCENARIOS = [
    {"name": "lean", "profile": "lean", "toggles": [], "languages": None},
    {"name": "standard", "profile": "standard", "toggles": [], "languages": None},
    {"name": "full", "profile": "full", "toggles": [], "languages": None},
    {
        "name": "custom-1-reader-sync",
        "profile": "standard",
        "toggles": [
            ("markdown", True),
            ("integrations", True),
            ("koreader_sync", True),
            ("calibre_sync", True),
            ("notosans_fonts", False),
        ],
        "languages": ["EN", "DE", "IT"],
    },
    {
        "name": "custom-2-lean-minimal",
        "profile": "lean",
        "toggles": [
            ("epub_support", True),
            ("hyphenation", True),
            ("bookerly_fonts", True),
            ("dark_mode", True),
            ("background_server", True),
            ("web_wifi_setup", True),
        ],
        "languages": ["EN", "FRENCH"],
    },
]

BLOB_CAPTURE_INIT = """
window.__capturedDownloads = {};
(() => {
  const origCreate = URL.createObjectURL.bind(URL);
  const blobMap = new Map();
  URL.createObjectURL = (obj) => {
    const u = origCreate(obj);
    if (obj instanceof Blob) blobMap.set(u, obj);
    return u;
  };
  const origClick = HTMLAnchorElement.prototype.click;
  HTMLAnchorElement.prototype.click = function() {
    const dl = this.getAttribute("download");
    const blob = blobMap.get(this.href);
    if (dl && blob) {
      window.__capturedDownloads[dl] = blob.text();
    }
    return origClick.apply(this, arguments);
  };
})();
"""

def run_old(page, sc):
    page.goto(old_url + "?profile=" + sc["profile"], wait_until="domcontentloaded")
    page.wait_for_selector("#flags-output", state="attached")

    for feat, val in sc["toggles"]:
        page.evaluate("""([feat, val]) => {
          const cb = document.getElementById(feat);
          if (!cb) throw new Error("Missing old checkbox: " + feat);
          if (cb.checked !== val) {
            cb.checked = val;
            cb.dispatchEvent(new Event("change", { bubbles: true }));
          }
        }""", [feat, val])

    if sc["languages"] is not None:
        page.evaluate("""(langs) => {
          const keep = new Set(langs);
          document.querySelectorAll('#ui-language-grid input[type="checkbox"]').forEach((cb) => {
            if (cb.disabled) return;
            const want = keep.has(cb.dataset.language);
            if (cb.checked !== want) {
              cb.checked = want;
              cb.dispatchEvent(new Event("change", { bubbles: true }));
            }
          });
        }""", sc["languages"])

    # Trigger setup files downloads
    page.evaluate("""() => {
      // Wi-Fi: 2 networks (1 WPA, 1 open)
      document.getElementById("wifi-add-btn").click();
      document.getElementById("wifi-add-btn").click();
      const ssids = document.querySelectorAll(".wifi-ssid");
      const passes = document.querySelectorAll(".wifi-pass");
      ssids[0].value = "HomeNet"; ssids[0].dispatchEvent(new Event("input"));
      passes[0].value = "secret-pass-1"; passes[0].dispatchEvent(new Event("input"));
      ssids[1].value = "CafeOpen"; ssids[1].dispatchEvent(new Event("input"));
      passes[1].value = ""; passes[1].dispatchEvent(new Event("input"));
      document.getElementById("wifi-download-btn").click();

      // OPDS: 2 servers
      document.getElementById("opds-add-btn").click();
      document.getElementById("opds-add-btn").click();
      const onames = document.querySelectorAll(".opds-name");
      const ourls = document.querySelectorAll(".opds-url");
      const ousers = document.querySelectorAll(".opds-user");
      const opass = document.querySelectorAll(".opds-pass");
      onames[0].value = "Library"; onames[0].dispatchEvent(new Event("input"));
      ourls[0].value = "https://books.example.org/opds"; ourls[0].dispatchEvent(new Event("input"));
      ousers[0].value = "reader"; ousers[0].dispatchEvent(new Event("input"));
      opass[0].value = "pw123"; opass[0].dispatchEvent(new Event("input"));
      onames[1].value = "Public"; onames[1].dispatchEvent(new Event("input"));
      ourls[1].value = "https://public.example.org/feed"; ourls[1].dispatchEvent(new Event("input"));
      document.getElementById("opds-download-btn").click();

      // KOReader
      const ku = document.getElementById("ko-base-url");
      const kn = document.getElementById("ko-username");
      const kp = document.getElementById("ko-password");
      ku.value = "https://sync.example.org:8443/custom"; ku.dispatchEvent(new Event("input"));
      kn.value = "syncuser"; kn.dispatchEvent(new Event("input"));
      kp.value = "syncpass"; kp.dispatchEvent(new Event("input"));
      document.getElementById("ko-download-btn").click();

      // Settings: cycle sleepScreen via the rendered device Settings UI (0 -> 1 = Light)
      const ssRow = document.querySelector('#device-settings-editor [data-settings-key="sleepScreen"]');
      if (ssRow) {
        ssRow.click();
        ssRow.dispatchEvent(new MouseEvent("dblclick", { bubbles: true }));
      }
      document.getElementById("settings-download-btn").click();
    }""")

    return page.evaluate("""async () => ({
      flags: document.getElementById("flags-output").value,
      ini: document.getElementById("ini-output").value,
      buildSh: document.getElementById("command-output").value,
      settingsJson: await window.__capturedDownloads["settings.json"],
      wifiJson: await window.__capturedDownloads["wifi.json"],
      opdsJson: await window.__capturedDownloads["opds.json"],
      koreaderJson: await window.__capturedDownloads["koreader.json"],
    })""")

def run_new(page, sc):
    page.goto(new_url, wait_until="networkidle")
    page.evaluate("() => { localStorage.clear(); }")
    page.goto(new_url, wait_until="networkidle")

    page.evaluate("""(sc) => {
      const api = window.__CONFIGURATOR_API__;
      api.applyProfile(sc.profile);
      for (const [feat, val] of sc.toggles) {
        api.toggleFeature(feat, val);
      }
      if (sc.languages !== null) {
        api.setLanguages(sc.languages);
      }
      api.setup.setWifiNetworks([
        { ssid: "HomeNet", password: "secret-pass-1" },
        { ssid: "CafeOpen", password: "" },
      ]);
      api.setup.setOpdsServers([
        { name: "Library", url: "https://books.example.org/opds", username: "reader", password: "pw123" },
        { name: "Public", url: "https://public.example.org/feed", username: "", password: "" },
      ]);
      api.setup.setKoreader({
        baseUrl: "https://sync.example.org:8443/custom",
        username: "syncuser",
        password: "syncpass",
      });
      api.setup.setSetting("sleepScreen", 1);
    }""", sc)

    # Also trigger actual download clicks on the NEW page to test real Blob downloads
    page.evaluate("""() => {
      document.getElementById("wifi-download-btn").click();
      document.getElementById("opds-download-btn").click();
      document.getElementById("ko-download-btn").click();
      document.getElementById("settings-download-btn").click();
    }""")

    return page.evaluate("""async () => {
      const out = window.__CONFIGURATOR_API__.getBuildOutputs();
      return {
        flags: out.flags,
        ini: out.ini,
        buildSh: out.buildSh,
        settingsJson: await window.__capturedDownloads["settings.json"],
        wifiJson: await window.__capturedDownloads["wifi.json"],
        opdsJson: await window.__capturedDownloads["opds.json"],
        koreaderJson: await window.__capturedDownloads["koreader.json"],
      };
    }""")

failures = []

with sync_playwright() as p:
    browser = p.chromium.launch(executable_path="/usr/bin/chromium", headless=True)

    # 1. Byte-for-byte parity across 5 scenarios
    ctx_old = browser.new_context(viewport={"width": 1440, "height": 900})
    ctx_old.route("https://unpkg.com/**", lambda route: route.fulfill(status=200, body="window.lucide={createIcons:()=>{}};"))
    ctx_old.add_init_script(BLOB_CAPTURE_INIT)
    pg_old = ctx_old.new_page()

    ctx_new = browser.new_context(viewport={"width": 1440, "height": 900})
    ctx_new.add_init_script(BLOB_CAPTURE_INIT)
    pg_new = ctx_new.new_page()

    for sc in SCENARIOS:
        o = run_old(pg_old, sc)
        n = run_new(pg_new, sc)
        for key in ("flags", "ini", "buildSh", "settingsJson", "wifiJson", "opdsJson", "koreaderJson"):
            if o[key] != n[key]:
                diff = "\\n".join(difflib.unified_diff(
                    (o[key] or "").splitlines(),
                    (n[key] or "").splitlines(),
                    fromfile=f"old:{sc['name']}:{key}",
                    tofile=f"new:{sc['name']}:{key}",
                    lineterm="",
                ))
                failures.append(f"PARITY MISMATCH [{sc['name']}] {key}:\\n{diff}")
            else:
                print(f"PASS parity [{sc['name']}] {key} ({len(n[key])} bytes identical)")

    # 2. URL hash round-trip check
    pg_new.evaluate("""() => {
      const api = window.__CONFIGURATOR_API__;
      api.applyProfile("standard");
      api.toggleFeature("markdown", true);
      api.setLanguages(["EN", "DE", "IT"]);
    }""")
    shared_url = pg_new.evaluate("() => document.getElementById('share-output').value")
    before_out = pg_new.evaluate("() => window.__CONFIGURATOR_API__.getBuildOutputs()")
    pg_reload = browser.new_context(viewport={"width": 1440, "height": 900}).new_page()
    pg_reload.goto(shared_url, wait_until="networkidle")
    after_out = pg_reload.evaluate("() => window.__CONFIGURATOR_API__.getBuildOutputs()")
    if before_out["flags"] != after_out["flags"] or before_out["ini"] != after_out["ini"]:
        failures.append("URL hash round-trip failed to restore exact flags/ini")
    else:
        print("PASS URL hash round-trip restores exact selection")

    # 3. Over-capacity export blocking check
    pg_new.evaluate("""() => {
      const api = window.__CONFIGURATOR_API__;
      api.applyProfile("full");
      api.toggleFeature("bookerly_fonts", true);
      api.toggleFeature("notosans_fonts", true);
      api.toggleFeature("bitter_fonts", true);
    }""")
    over_disabled = pg_new.evaluate("() => document.getElementById('desktop-export-btn').disabled")
    if not over_disabled:
        failures.append("Over-capacity build did not disable export button")
    else:
        print("PASS over-capacity export blocking (>6.4 MB)")

    # 4. Zero console errors, zero 404s, zero horizontal overflow at 1440 & 390
    for label, vp in (("desktop-1440", {"width": 1440, "height": 900}), ("mobile-390", {"width": 390, "height": 844})):
        ctx = browser.new_context(viewport=vp)
        pg = ctx.new_page()
        console_errs = []
        page_errs = []
        http_errs = []
        pg.on("console", lambda m: console_errs.append(m.text) if m.type == "error" else None)
        pg.on("pageerror", lambda e: page_errs.append(str(e)))
        pg.on("response", lambda r: http_errs.append(f"{r.status} {r.url}") if r.status >= 400 else None)

        pg.goto(new_url, wait_until="networkidle")
        # Visit Sleep preview too to prove assets/madeinalabDark.svg loads with 200
        pg.click('[data-preview-mode="sleep"]')
        pg.wait_for_timeout(400)
        pg.click('[data-preview-mode="reader"]')
        pg.wait_for_timeout(200)
        pg.click('[data-preview-mode="gallery"]')
        pg.wait_for_timeout(400)
        pg.click('[data-preview-mode="home"]')
        pg.wait_for_timeout(200)

        overflow = pg.evaluate("() => document.documentElement.scrollWidth - window.innerWidth")
        if console_errs:
            failures.append(f"{label} console errors: {console_errs}")
        if page_errs:
            failures.append(f"{label} page errors: {page_errs}")
        if http_errs:
            failures.append(f"{label} HTTP >=400 errors: {http_errs}")
        if overflow > 0:
            failures.append(f"{label} horizontal overflow: +{overflow}px")
        if not (console_errs or page_errs or http_errs or overflow > 0):
            print(f"PASS health [{label}]: 0 console errs, 0 page errs, 0 404s, overflow={overflow}px")
        ctx.close()


    # 5. Round 2 assertions: 54-feature inventory, origin filter, polish fixes, import & nearest-loadout diff
    ctx_r2 = browser.new_context(viewport={"width": 1440, "height": 900})
    pg_r2 = ctx_r2.new_page()
    pg_r2.goto(new_url, wait_until="networkidle")

    # 5a. Brand + Build on GitHub repo rename check
    gh_url = pg_r2.evaluate("() => window.__CONFIGURATOR_API__.getBuildOutputs().ghUrl")
    if "https://github.com/Unintendedsideeffects/madeinalab-reader/actions/workflows/build-custom.yml?" not in gh_url:
        failures.append(f"Expected madeinalab-reader in ghUrl, got: {gh_url}")
    else:
        print("PASS rebrand ghUrl points to Unintendedsideeffects/madeinalab-reader")

    # 5b. All 54 features rendered with origin chips, zero count mismatch across presets, Book Images size, Storage count
    inv = pg_r2.evaluate("""() => {
      const api = window.__CONFIGURATOR_API__;
      const rows = Array.from(document.querySelectorAll("[data-feature]"));
      const missingChips = rows.filter((r) => !r.querySelector(".chip-origin")).map((r) => r.dataset.feature);
      const bookImgSize = document.querySelector("[data-feature=book_images] .feature-size")?.textContent?.trim() || "";
      const presetCounts = {};
      for (const name of ["lean", "standard", "full"]) {
        api.applyProfile(name);
        const allNav = document.querySelector("[data-cat=all] .cat-nav-count")?.textContent?.trim() || "";
        const storageNav = document.querySelector("[data-cat=storage] .cat-nav-count")?.textContent?.trim() || "";
        const barSub = document.getElementById("desktop-bar-sub")?.textContent?.trim() || "";
        const enabled = Object.values(api.getSnapshot().selections).filter(Boolean).length;
        presetCounts[name] = { allNav, storageNav, barSub, enabled };
      }
      return { totalFeatures: Object.keys(FEATURES).length, domRows: rows.length, missingChips, bookImgSize, presetCounts };
    }""")
    if inv["domRows"] != inv["totalFeatures"]:
        failures.append(f"DOM feature rows ({inv['domRows']}) != FEATURES ({inv['totalFeatures']})")
    elif inv["missingChips"]:
        failures.append(f"Features missing origin chips: {inv['missingChips']}")
    elif inv["bookImgSize"] != "~0 KB":
        failures.append(f"Book Images size expected ~0 KB, got {inv['bookImgSize']!r}")
    else:
        count_ok = True
        for pname, pc in inv["presetCounts"].items():
            expected_nav = f"{pc['enabled']} of {inv['totalFeatures']}"
            if pc["allNav"] != expected_nav or f"{pc['enabled']} features" not in pc["barSub"]:
                failures.append(f"Count mismatch on {pname}: nav={pc['allNav']!r}, bar={pc['barSub']!r}, expected={expected_nav!r}")
                count_ok = False
            if pc["storageNav"] == "0 of 0":
                failures.append(f"Storage count is 0 of 0 on {pname}")
                count_ok = False
        if count_ok:
            print(f"PASS inventory: {inv['domRows']}/{inv['totalFeatures']} features, origin chips on all rows, Book Images={inv['bookImgSize']}, sidebar==bar counts aligned")

    # 5c. Origin filter check
    for origin_id in ("crosspoint", "crossink", "cpr-vortex", "madeinalab"):
        pg_r2.click(f"[data-origin-filter='{origin_id}']")
        vis = pg_r2.evaluate("""(oid) => {
          const visible = Array.from(document.querySelectorAll(".feature-group:not([hidden]) .feature-row[data-origin]:not([hidden])"));
          const direct = visible.filter((r) => !r.classList.contains("is-context-parent"));
          const wrong = direct.filter((r) => r.dataset.origin !== oid).map((r) => r.dataset.feature || r.dataset.staticFeature);
          return { count: direct.length, wrong };
        }""", origin_id)
        if vis["count"] == 0 or vis["wrong"]:
            failures.append(f"Origin filter {origin_id} failed: count={vis['count']}, wrong={vis['wrong']}")
    pg_r2.click("[data-origin-filter='all']")
    print("PASS origin filters (CrossPoint, CrossInk, cpr-vortex, Made in a Lab)")

    # 5d. Nearest-loadout diff check (Standard + 3 / - 1)
    diff_res = pg_r2.evaluate("""() => {
      const api = window.__CONFIGURATOR_API__;
      api.applyProfile("standard");
      api.toggleFeature("markdown", true);
      api.toggleFeature("notes", true);
      api.toggleFeature("todo_planner", true);
      api.toggleFeature("notosans_fonts", false);
      return {
        label: api.formatNearestDiff(),
        barText: document.getElementById("desktop-bar-loadout")?.textContent?.trim(),
        stripText: document.getElementById("loadout-diff-label")?.textContent?.trim(),
      };
    }""")
    expected_diff = "Standard + 3 / \u2212 1"
    if diff_res["label"] != expected_diff or diff_res["barText"] != expected_diff or expected_diff not in (diff_res["stripText"] or ""):
        failures.append(f"Nearest-loadout diff mismatch: got {diff_res}, expected {expected_diff}")
    else:
        print(f"PASS nearest-loadout diff: {diff_res['label']}")

    # 5e. Config import round-trip (platformio-custom.ini, settings.json, share URL)
    imp_res = pg_r2.evaluate("""() => {
      const api = window.__CONFIGURATOR_API__;
      api.applyProfile("standard");
      api.toggleFeature("markdown", true);
      api.toggleFeature("lua_plugins", true);
      api.setLanguages(["EN", "DE", "IT"]);
      const before = api.getBuildOutputs();
      const shareUrl = document.getElementById("share-output").value;

      // Reset to lean, then import INI
      api.applyProfile("lean");
      api.importText(before.ini);
      const afterIni = api.getBuildOutputs();

      // Reset to lean, then import share URL
      api.applyProfile("lean");
      api.importText(shareUrl);
      const afterUrl = api.getBuildOutputs();

      // Import settings.json with legacy ForkDrift theme string migration
      const settingsRes = api.importText(JSON.stringify({ fontSize: 2, uiTheme: "ForkDrift", hideBatteryPercentage: 1 }));
      const exportedSettings = JSON.parse(api.setup.getExports().settingsJson);

      return {
        iniExact: before.flags === afterIni.flags && before.ini === afterIni.ini,
        urlExact: before.flags === afterUrl.flags && before.ini === afterUrl.ini,
        settingsApplied: settingsRes.applied,
        exportedSettings,
      };
    }""")
    if not imp_res["iniExact"] or not imp_res["urlExact"] or imp_res["settingsApplied"] < 2 or imp_res["exportedSettings"].get("fontSize") != 2:
        failures.append(f"Config import round-trip failed: {imp_res}")
    else:
        print("PASS config import round-trip (platformio-custom.ini, share URL, settings.json)")

    # 5f. Desktop build-bar vs header border clearance
    geom_desk = pg_r2.evaluate("""() => {
      const h = document.querySelector(".site-header").getBoundingClientRect();
      const b = document.querySelector(".build-bar-desktop").getBoundingClientRect();
      return { headerBottom: h.bottom, barBottom: b.bottom, gap: h.bottom - b.bottom };
    }""")
    if geom_desk["gap"] < 6:
        failures.append(f"Desktop build bar overlaps/touches header bottom border: gap={geom_desk['gap']}px")
    else:
        print(f"PASS desktop header/build-bar clearance: {geom_desk['gap']:.1f}px")
    ctx_r2.close()

    # 5g. Mobile 390px header Pokedex right edge (no clipping)
    ctx_mob = browser.new_context(viewport={"width": 390, "height": 844})
    pg_mob = ctx_mob.new_page()
    pg_mob.goto(new_url, wait_until="networkidle")
    geom_mob = pg_mob.evaluate("""() => {
      const links = Array.from(document.querySelectorAll(".top-nav a"));
      const pokedex = links.find((a) => a.textContent.includes("Pok"));
      const rect = pokedex ? pokedex.getBoundingClientRect() : null;
      return { right: rect ? rect.right : 999, vw: window.innerWidth, overflow: document.documentElement.scrollWidth - window.innerWidth };
    }""")
    if geom_mob["right"] > 386 or geom_mob["overflow"] > 0:
        failures.append(f"Mobile 390px header clips Pokedex or overflows: {geom_mob}")
    else:
        print(f"PASS mobile 390px header Pokedex fit: right={geom_mob['right']:.1f}px / {geom_mob['vw']}px")
    ctx_mob.close()

    browser.close()

if failures:
    print("\\nFAILURES:", len(failures))
    for f in failures:
        print(f)
    sys.exit(1)

print("\\nALL PARITY AND HEALTH CHECKS PASSED.")
`;

const { server, port } = await startServer();
try {
  const code = await new Promise((resolve, reject) => {
    const child = spawn(
      "uv",
      ["run", "--with", "playwright", "python3", "-c", PY_RUNNER, String(port)],
      { cwd: repoRoot, stdio: "inherit" },
    );
    child.on("error", reject);
    child.on("exit", (status) => resolve(status ?? 1));
  });
  process.exitCode = code;
} finally {
  server.close();
}
