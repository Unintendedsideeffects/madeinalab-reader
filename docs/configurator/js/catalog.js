/* MADEINALAB Configurator — Authoritative UI catalog metadata.
   Feature keys, flags, dependencies, profiles, and sizes come from features.generated.js. */

export const CROSSINK_FEATURES = new Set([
  "lexenddeca_fonts",
  "bitter_fonts",
  "chareink_fonts",
  "reading_stats",
  "minimal_theme",
  "focus_reading",
  "guide_dots",
]);

export const CPR_VORTEX_FEATURES = new Set([
  "calibre_sync",
  "anki_support",
]);

export const FONT_FEATURES = [
  "bookerly_fonts",
  "notosans_fonts",
  "opendyslexic_fonts",
  "lexenddeca_fonts",
  "bitter_fonts",
  "chareink_fonts",
];

export const LOADOUTS = [
  {
    id: "lean",
    name: "Lean",
    tagline: "Fast core reader with maximum flash headroom.",
    recommended: false,
    filename: "crosspoint-lean.bin",
    highlights: [
      "Core e-ink reader with TXT support and BMP sleep screen",
      "Smallest footprint with wide flash margin for custom picks",
      "No extra fonts, sleep image decoders, or network sync",
    ],
  },
  {
    id: "standard",
    name: "Standard",
    tagline: "Recommended daily driver for most Xteink X4 readers.",
    recommended: true,
    filename: "crosspoint-standard.bin",
    highlights: [
      "EPUB, Hyphenation, Book Images, XTC, Dark Mode & Reading Stats",
      "Noto Serif & Noto Sans fonts, Lyra & Minimal themes, Custom Fonts",
      "Background Server, Smart Network, Web WiFi, OTA & Sleep Clocks",
    ],
  },
  {
    id: "full",
    name: "Full",
    tagline: "Everything compiled in: OPDS, KOReader Sync, Markdown, Notes & Tools.",
    recommended: false,
    filename: "crosspoint-full.bin",
    highlights: [
      "All Standard features plus Markdown, Notes, Todo Planner & Anki",
      "Integrations Base with OPDS catalog browsing & KOReader Sync",
      "Lexend Deca & Chare Ink fonts, SD Web Plugins & Pokemon themes",
    ],
  },
];

export const COMPARISON_ROWS = [
  { label: "Ext. Fonts", key: "notosans_fonts", check: (p) => Boolean(p.bookerly_fonts || p.notosans_fonts || p.lexenddeca_fonts || p.chareink_fonts) },
  { label: "Sleep Images", check: (p) => Boolean(p.image_sleep) },
  { label: "Markdown", check: (p) => Boolean(p.markdown) },
  { label: "Background Server", check: (p) => Boolean(p.background_server) },
  { label: "Media Picker", check: (p) => Boolean(p.home_media_picker) },
  { label: "KOReader / OPDS", check: (p) => Boolean(p.koreader_sync || p.calibre_sync) },
];

/* Category definitions and feature rows.
   Children are nested right under their parent so the UI renders hairline connectors
   and disables them with "Needs <parent>" when the parent is off. */
export const CATEGORIES = [
  {
    id: "reader",
    title: "Reader",
    items: [
      {
        id: "epub_support",
        name: "EPUB Support",
        desc: "EPUB e-book reader with CSS and chapter navigation",
        children: [
          {
            id: "hyphenation",
            name: "Hyphenation",
            desc: "Language-aware hyphenation for justified EPUB text",
          },
        ],
      },
      {
        id: "book_images",
        name: "Book Images",
        desc: "Inline image rendering in EPUB and Markdown readers",
      },
      {
        id: "markdown",
        name: "Markdown",
        desc: "Markdown and Obsidian vault reading support",
      },
      {
        id: "todo_planner",
        name: "Todo Planner",
        desc: "Standalone daily TODO/agenda planner with /files quick-entry and .md/.txt fallback",
      },
      {
        id: "notes",
        name: "Notes",
        desc: "Line-based notes API, optional home app, and notes sleep screen",
      },
      {
        id: "xtc_support",
        name: "XTC Images",
        desc: "XTC format reader with chapter navigation and image support",
      },
      {
        id: "anki_support",
        name: "Anki Support",
        desc: "Select a word or phrase while reading; browse, edit, and export flashcards from the web UI",
      },
      {
        id: "dictionary_lookup",
        name: "Dictionary Lookup",
        desc: "In-reader SD dictionary lookup",
      },
      {
        id: "text_selection",
        name: "Text Selection",
        desc: "In-reader highlight cursor: select words or spans for dictionary, Anki, or notes",
      },
      {
        id: "annotations",
        name: "Annotations",
        desc: "Persistent per-book highlights (inspired by Inx)",
      },
      {
        id: "per_book_settings",
        name: "Per-Book Settings",
        desc: "Per-book reader setting overrides (inspired by Inx)",
      },
      {
        id: "reading_stats",
        name: "Reading Stats",
        desc: "Per-book and global stats, completion tracking, stats sleep screen, and finish prompt",
      },
      {
        id: "focus_reading",
        name: "Focus Reading",
        desc: "Bolds the first ~45% of each word to anchor the eye while reading",
      },
      {
        id: "guide_dots",
        name: "Guide Dots",
        desc: "Inserts a middle dot between words to make word boundaries clear",
      },
    ],
  },
  {
    id: "interface",
    title: "Interface",
    items: [
      {
        id: "bookerly_fonts",
        name: "Noto Serif",
        desc: "Noto Serif 12–18pt, 4 styles (lean build default)",
      },
      {
        id: "notosans_fonts",
        name: "Noto Sans",
        desc: "12/16/18pt Noto Sans family",
      },
      {
        id: "opendyslexic_fonts",
        name: "OpenDyslexic",
        desc: "OpenDyslexic 8–14pt (requires at least one full-charset font)",
        anyParentLabel: "any built-in reading font",
      },
      {
        id: "lexenddeca_fonts",
        name: "Lexend Deca",
        desc: "Reading-optimised sans-serif from the Lexend project, 12–18pt",
      },
      {
        id: "bitter_fonts",
        name: "Bitter",
        desc: "Slab serif designed for on-screen reading, 12–18pt",
      },
      {
        id: "chareink_fonts",
        name: "Chare Ink",
        desc: "Monospaced reading font tuned for e-ink panels, 12–18pt",
      },
      {
        id: "user_fonts",
        name: "Custom Fonts",
        desc: "Load custom .cpfont families from SD with runtime rescan",
      },
      {
        id: "dark_mode",
        name: "Dark Mode",
        desc: "System-wide inverted color scheme for reading in the dark",
      },
      {
        id: "home_media_picker",
        name: "Home UI",
        desc: "Streamlined home UI with horizontal book shelf and vertical menu",
        children: [
          {
            id: "lyra_theme",
            name: "Lyra (Default)",
            desc: "Alternative UI theme with refined spacing and layout",
          },
          {
            id: "minimal_theme",
            name: "Minimal Theme",
            desc: "Stripped-down skin with tighter spacing and no decorative borders (requires Lyra)",
          },
          {
            id: "visual_cover_picker",
            name: "Visual Covers",
            wip: true,
            desc: "Grid-based book explorer with cached cover art thumbnails",
          },
          {
            staticId: "fork_drift_theme",
            alwaysOn: true,
            name: "Fork Drift Theme",
            reason: "Always included in fork-drift",
            desc: "Theme branch isolating upstream drift and ForkDrift additions",
          },
        ],
      },
      {
        id: "image_sleep",
        name: "Sleep Customization",
        desc: "PNG and JPEG sleep screen support (BMP always included)",
        children: [
          {
            id: "web_wallpaper_plugin",
            name: "Wallpaper Converter",
            desc: "Browser-side image converter at /plugins/wallpaper — dithers any photo to 1-bit BMP",
          },
          {
            id: "pokemon_wallpaper_plugin",
            name: "Pokédex Wallpaper",
            desc: "Browser-side Pokémon wallpaper generator at /plugins/pokemon-wallpaper",
          },
          {
            id: "pokemon_party",
            name: "Pokémon Party",
            desc: "Enables the Pokémon Party UI theme and per-book party metadata API",
          },
        ],
      },
    ],
  },
  {
    id: "network",
    title: "Network",
    items: [
      {
        id: "background_server",
        name: "Background Server",
        desc: "Background web server for file management and remote access",
        children: [
          {
            id: "smart_network",
            name: "Smart Network Sessions",
            desc: "Wi-Fi comes up when a book closes or USB is plugged in, syncs and serves files, then sleeps",
          },
          {
            id: "web_wifi_setup",
            name: "Web Wi-Fi",
            desc: "Manage Wi-Fi networks directly from the device web interface",
          },
          {
            id: "ble_wifi_provisioning",
            name: "BLE Wi-Fi Provisioning",
            desc: "Initial Wi-Fi setup over Bluetooth LE",
          },
        ],
      },
      {
        id: "integrations",
        name: "Integrations Base",
        desc: "Shared runtime hooks for remote sync and catalog capabilities",
        children: [
          {
            id: "koreader_sync",
            name: "KOReader Sync",
            desc: "Sync reading progress with any KOSync-compatible server (configured via Pair with Portal, WebUI, or koreader.json)",
          },
          {
            id: "calibre_sync",
            name: "OPDS Support",
            desc: "Browse and download OPDS catalogs with configurable Author/Title filename order",
          },
          {
            staticId: "booklore_support",
            coupledTo: "calibre_sync",
            name: "BookLore / OPDS Bridge",
            reason: "Included automatically with OPDS Support",
            desc: "OPDS-to-KOSync bridge and BookLore compatibility enabled alongside OPDS Support",
          },
          {
            id: "books_tab_ui",
            name: "Books Tab UI",
            desc: "Opt-in Books tab container for the recent-books grid and OPDS browser",
          },
        ],
      },
      {
        id: "remote_control",
        name: "Remote Control",
        desc: "HTTP and USB APIs for open-book and page-turn commands",
        children: [
          {
            staticId: "open_book_remote",
            coupledTo: "remote_control",
            name: "Open Book",
            reason: "Included with Remote Control",
            desc: "Companion apps can open books on the device remotely",
          },
          {
            staticId: "page_turn_remote",
            coupledTo: "remote_control",
            name: "Page Turn",
            reason: "Included with Remote Control",
            desc: "Companion apps can turn pages on the device remotely",
          },
          {
            id: "remote_keyboard_input",
            name: "Keyboard Input",
            desc: "Android keyboard first; falls back to QR/browser with optional hotspot",
          },
        ],
      },
      {
        id: "ota_updates",
        name: "OTA Updates",
        desc: "Over-the-air firmware updates over Wi-Fi",
      },
      {
        id: "sd_web_plugins",
        name: "SD Web Plugins",
        wip: true,
        desc: "Browser-side plugins loaded from /.crosspoint/webplugins on the SD card",
      },
      {
        id: "wifi_clock",
        name: "Wi-Fi Clock",
        desc: "24-hour Roman numeral clock label that refreshes every 15 minutes on Wi-Fi",
        children: [
          {
            id: "roman_clock_sleep",
            name: "Roman Clock Sleep Screen",
            desc: "Block-style Roman numeral sleep screen backed by the Wi-Fi clock",
          },
          {
            id: "haiku_clock_sleep",
            name: "Haiku Clock Sleep Screen",
            desc: "Quarter-hourly, syllable-accurate time-mentioning haiku sleep screen",
          },
        ],
      },
      {
        id: "terminus_sleep",
        name: "Terminus Sleep Screen",
        desc: "Fetch TRMNL/Terminus dashboards on a timer and show them while the device sleeps",
      },
    ],
  },
  {
    id: "storage",
    title: "Storage",
    items: [
      {
        id: "ble_beacon",
        name: "BLE Beacon",
        wip: true,
        disabled: true,
        reason: "Work in progress — not yet selectable in firmware builds",
        desc: "Presence and companion-app beacon while charging",
      },
      {
        staticId: "usb_serial_maintenance",
        alwaysOn: true,
        name: "USB Serial Maintenance",
        reason: "Always available",
        desc: "Firmware OTA and test automation over the always-available USB-CDC command channel",
      },
    ],
  },
  {
    id: "languages",
    title: "UI Languages",
    isLanguages: true,
    items: [],
  },
];

/* Build a flat feature-key -> display-name lookup for dependency messages. */
export const FEATURE_NAMES = (() => {
  const map = new Map();
  for (const cat of CATEGORIES) {
    for (const item of cat.items) {
      if (item.id) map.set(item.id, item.name);
      for (const child of item.children || []) {
        if (child.id) map.set(child.id, child.name);
      }
    }
  }
  return map;
})();
