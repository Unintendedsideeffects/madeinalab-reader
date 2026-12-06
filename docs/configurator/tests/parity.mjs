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
        # Visit Sleep preview too to prove assets/forkdriftDark.svg loads with 200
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
