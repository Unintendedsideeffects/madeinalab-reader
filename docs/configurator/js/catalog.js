/* MADEINALAB Configurator — Authoritative UI catalog metadata.
   Feature keys, flags, dependencies, origins, profiles, and sizes come from features.generated.js. */

export const ORIGIN_ORDER = ["all", "crosspoint", "crossink", "cpr-vcodex", "madeinalab"];

export const ORIGIN_META = {
  all: { id: "all", label: "All origins" },
  crosspoint: { id: "crosspoint", label: "CrossPoint" },
  crossink: { id: "crossink", label: "CrossInk" },
  "cpr-vcodex": { id: "cpr-vcodex", label: "cpr-vcodex" },
  madeinalab: { id: "madeinalab", label: "Made in a Lab" },
};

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
    tagline: "Core reader with maximum flash headroom.",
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
      "EPUB, Hyphenation, Book Images, GIFs, XTC, Dark Mode & Reading Stats",
      "Noto Serif & Noto Sans fonts, Lyra & Minimal themes, Custom Fonts",
      "Background Server, Smart Network, Web Wi-Fi, OTA & Sleep Clocks",
    ],
  },
  {
    id: "full",
    name: "Full",
    tagline: "All standard features plus OPDS, KOReader Sync, Markdown, Notes & Tools.",
    recommended: false,
    filename: "crosspoint-full.bin",
    highlights: [
      "All Standard features plus Markdown, Notes, Todo Planner & Anki",
      "Integrations Base with OPDS catalog browsing, Portal Pairing & KOReader Sync",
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
   Every feature in config/features.yaml (54 keys) appears here so the inventory
   and feature counts match 1:1 with features.generated.js. */
export const CATEGORIES = [
  {
    id: "reader",
    title: "Reader",
    items: [
      {
        id: "epub_support",
        name: "EPUB Support",
        desc: "EPUB e-book reader with CSS styling and chapter navigation",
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
        children: [
          {
            id: "epub_gif",
            name: "EPUB GIF Images",
            desc: "Static first-frame GIF rendering in EPUB and Markdown (no animation)",
          },
        ],
      },
      {
        id: "markdown",
        name: "Markdown",
        desc: "Markdown and Obsidian vault reading support",
      },
      {
        id: "xtc_support",
        name: "XTC Images",
        desc: "XTC format reader with chapter navigation and image support",
      },
      {
        id: "todo_planner",
        name: "Todo Planner",
        desc: "Standalone daily TODO/agenda planner with /files quick-entry and .md/.txt fallback",
      },
      {
        id: "notes",
        name: "Notes",
        desc: "Line-based /notes.txt store, API, optional home app, and notes sleep screen",
      },
      {
        id: "text_selection",
        name: "Text Selection",
        desc: "In-reader highlight cursor: select words or spans for dictionary, Anki, or notes",
        children: [
          {
            id: "anki_support",
            name: "Anki Support",
            desc: "Create flashcards from selected reader text; browse, edit, and export from the web UI",
          },
          {
            id: "annotations",
            name: "Annotations",
            desc: "Persistent per-book highlights that re-anchor after font or margin changes (inspired by Inx)",
          },
        ],
      },
      {
        id: "dictionary_lookup",
        name: "Dictionary Lookup",
        desc: "In-reader dictionary lookup over an SD card dictionary",
      },
      {
        id: "per_book_settings",
        name: "Per-Book Settings",
        desc: "Override font, size, spacing, margins, and alignment per book without changing globals (inspired by Inx)",
      },
      {
        id: "reading_stats",
        name: "Reading Stats",
        desc: "Per-book and global stats, completion tracking, stats sleep screen, and finish prompt",
      },
      {
        id: "focus_reading",
        name: "Focus Reading",
        desc: "Bolds word beginnings (bionic reading) to anchor the eye while reading",
      },
      {
        id: "guide_dots",
        name: "Guide Dots",
        desc: "Inserts an interpunct between words to make word boundaries explicit",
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
        desc: "Noto Serif 12–18pt, 4 styles (built-in serif reading family)",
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
        desc: "Monospaced reading font tuned for e-ink displays, 12–18pt",
      },
      {
        id: "user_fonts",
        name: "Custom Fonts",
        desc: "Load custom .cpfont families from SD with runtime rescan",
      },
      {
        id: "dark_mode",
        name: "Dark Mode",
        desc: "System-wide inverted color scheme with scheduled dark mode support",
      },
      {
        id: "global_landscape",
        name: "Global Landscape",
        desc: "Rotate the entire UI (menus, settings, library) to landscape, not just the reader",
      },
      {
        id: "home_media_picker",
        name: "Home UI",
        desc: "Streamlined home UI with horizontal book shelf and vertical menu",
        children: [
          {
            id: "lyra_theme",
            name: "Lyra Theme",
            desc: "Alternative UI theme with refined spacing and layout",
          },
          {
            id: "minimal_theme",
            name: "Minimal Theme",
            desc: "Minimal UI theme with tighter spacing and no decorative borders (requires Lyra)",
          },
          {
            id: "visual_cover_picker",
            name: "Visual Covers",
            wip: true,
            desc: "Grid-based book explorer with cached cover art thumbnails",
          },
          {
            id: "flow_theme",
            name: "Flow Theme",
            wip: true,
            disabled: true,
            reason: "Non-functional — disabled pending rework",
            desc: "Flow UI theme (currently disabled in firmware builds pending rework)",
          },
          {
            staticId: "madeinalab_theme",
            alwaysOn: true,
            origin: "madeinalab",
            name: "Made in a Lab Theme",
            reason: "Always included in main-lab",
            desc: "Default 6-book grid home layout for Made in a Lab builds",
          },
        ],
      },
      {
        id: "image_sleep",
        name: "Sleep Images",
        desc: "PNG and JPEG sleep screen decoders (BMP sleep screens are always included)",
        children: [
          {
            id: "web_wallpaper_plugin",
            name: "Web Wallpaper",
            desc: "Browser-side converter at /plugins/wallpaper to resize, dither, and upload 1-bit BMP sleep screens",
          },
          {
            id: "pokemon_wallpaper_plugin",
            name: "Pokemon Wallpaper",
            desc: "Browser-side Pokemon sleep wallpaper generator at /plugins/pokemon-wallpaper",
          },
        ],
      },
      {
        id: "pokemon_party",
        name: "Pokemon Party",
        desc: "Per-book Pokemon metadata and REST API for recent-book party home layouts",
      },
    ],
  },
  {
    id: "connectivity",
    title: "Connectivity",
    items: [
      {
        id: "background_server",
        name: "Background Server",
        desc: "Web server for file management, Quick Connect pairing, and on-device settings",
        children: [
          {
            id: "smart_network",
            name: "Smart Network Sessions",
            desc: "Bring Wi-Fi up for short sessions when a book closes or USB is plugged in, then turn the radio off",
          },
          {
            id: "web_wifi_setup",
            name: "Web Wi-Fi",
            desc: "Manage saved Wi-Fi networks directly from the device web interface",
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
        desc: "Shared runtime hooks for OPDS, KOSync, and Portal Pairing (QR code, one-time claim, Quick Connect)",
        children: [
          {
            id: "koreader_sync",
            name: "KOReader Sync",
            desc: "Sync reading progress with KOSync servers (configured via Pair with Portal, Quick Connect, or koreader.json)",
          },
          {
            id: "calibre_sync",
            name: "OPDS Support",
            desc: "Browse and download OPDS catalogs, Calibre libraries, and self-hosted portals with Pair with Portal",
          },
          {
            id: "opds",
            coupledTo: "calibre_sync",
            name: "BookLore / OPDS Bridge",
            reason: "Included automatically with OPDS Support",
            desc: "OPDS-to-KOSync bridge and BookLore catalog support enabled alongside OPDS Support",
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
            origin: "madeinalab",
            name: "Open Book",
            reason: "Included with Remote Control",
            desc: "Companion apps can open books on the device remotely",
          },
          {
            staticId: "page_turn_remote",
            coupledTo: "remote_control",
            origin: "madeinalab",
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
        id: "ble_page_turner",
        name: "BLE Page Turner",
        desc: "BLE HID keyboard mode to remotely turn pages on iOS or Android devices",
      },
      {
        id: "claude_bridge",
        name: "Claude Code Questions",
        desc: "Answer Claude Code multiple-choice questions from the device",
      },
      {
        id: "if_found_screen",
        name: "If Found Screen",
        desc: "Owner contact screen read from /if_found.txt with web API editor",
      },
      {
        id: "favorites_app",
        name: "Favorites App",
        desc: "Lazy-loaded favorite books list with reader launch and web API",
      },
      {
        id: "reading_stats_extended",
        name: "Extended Reading Stats",
        desc: "14-day chart, 8-week activity heatmap, streaks and top books dashboard",
      },
      {
        id: "stardict_dictionary",
        name: "StarDict Multi-Dictionary",
        desc: "Multi-dictionary StarDict (.ifo/.idx/.dict) lookup with suggestions and history",
      },
      {
        id: "ota_updates",
        name: "OTA Updates",
        desc: "Over-the-air firmware updates over Wi-Fi",
      },
      {
        id: "wifi_clock",
        name: "Wi-Fi Clock",
        desc: "NTP-backed 24-hour Roman numeral clock label that refreshes every 15 minutes on Wi-Fi",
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
        desc: "Fetch TRMNL/Terminus dashboard images on a timer and show them while sleeping",
      },
    ],
  },
  {
    id: "storage",
    title: "Storage & Plugins",
    items: [
      {
        id: "sd_web_plugins",
        name: "SD Web Plugins",
        wip: true,
        desc: "Browser-side plugins loaded from /.crosspoint/webplugins on the SD card at /plugins/sd",
      },
      {
        id: "lua_plugins",
        name: "Lua Plugins",
        desc: "Dynamic Lua 5.4 scripting VM and plugin system loaded from the SD card",
      },
      {
        staticId: "ble_beacon",
        origin: "madeinalab",
        name: "BLE Beacon",
        wip: true,
        disabled: true,
        reason: "Work in progress — not yet selectable in firmware builds",
        desc: "Presence and companion-app beacon while charging",
      },
      {
        staticId: "usb_serial_maintenance",
        origin: "crosspoint",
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
