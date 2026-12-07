<p align="center">
  <img src="docs/configurator/assets/madeinalab.svg" alt="MADEINALAB" width="96"/>
</p>

<h1 align="center">MADEINALAB</h1>

<p align="center">Crosspoint fork · modular firmware for the <a href="https://xteink.com">Xteink X4</a> e-ink reader</p>

<p align="center">
  <a href="https://unintendedsideeffects.github.io/madeinalab-reader/configurator/">Configurator</a> ·
  <a href="https://github.com/Unintendedsideeffects/madeinalab-reader/releases/latest">Download</a> ·
  <a href="USER_GUIDE.md">User guide</a> ·
  <a href="docs/contributing/README.md">Contributing</a>
</p>

<p align="center">
  <img src="docs/configurator/screen-previews/05_home_madeinalab.png" width="150" alt="Home screen"/>
  <img src="docs/configurator/screen-previews/11_reader_mock.png" width="150" alt="Reader"/>
  <img src="docs/configurator/screen-previews/09_settings.png" width="150" alt="Settings"/>
  <img src="docs/configurator/screen-previews/17_sleep_roman_clock.png" width="150" alt="Sleep screen"/>
</p>

Made in a Lab is a fork of [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader). It tracks upstream,
includes features from [CrossInk](https://github.com/uxjulia/CrossInk) and [cpr-vcodex](https://github.com/franssjz/cpr-vcodex), and adds its own. Every feature is a compile-time flag,
so a build only contains what you pick. The firmware is experimental. Some features are marked work in progress.

## Features

Grouped by where each feature comes from. Sizes, descriptions and status are in the Configurator.

| Origin | Features |
|---|---|
| **CrossPoint** (upstream) | EPUB, XTC, hyphenation, book images, EPUB GIF images, dictionary lookup, dark mode, Lyra theme, Bookerly / Noto Sans / OpenDyslexic fonts, user fonts, OPDS, KOReader sync, OTA updates, web Wi‑Fi setup, PNG/JPEG sleep images, BLE page turner |
| **CrossInk** | Minimal theme, focus reading, guide dots, Bitter / Chare Ink / Lexend Deca fonts |
| **cpr-vcodex** | Anki flashcards, reading stats, extended reading analytics, StarDict multi-dictionary, If Found screen, Favorites app, Ruby annotations, Turkish hyphenation, stable page numbers, transparent PNG sleep overlays |
| **Made in a Lab** | Visual covers home, Books tab, Flow theme, global landscape, per-book settings, text selection, annotations, Markdown / Obsidian vaults, notes, todo planner, home media picker, background server, smart network sessions, BLE Wi‑Fi provisioning, remote control and keyboard input, SD web plugins, Lua plugins, integrations (portal pairing, OPDS and KOReader sync setup), Wi‑Fi clock, Roman clock / Haiku clock / Terminus sleep screens, web wallpaper, Pokémon party and wallpaper, Claude Code questions |

## Install

1. Download a build from [Releases](https://github.com/Unintendedsideeffects/madeinalab-reader/releases/latest):
   `crosspoint-standard.bin` (recommended), `crosspoint-lean.bin` or `crosspoint-full.bin`.
2. Flash it from the browser with [Xteink Flasher](https://unintendedsideeffects.github.io/xteink-flasher/), or with `esptool`.
3. Later updates install over Wi‑Fi with the built-in OTA updater or from a `firmware.bin` on the SD card.

To choose features, use the [Configurator](https://unintendedsideeffects.github.io/madeinalab-reader/configurator/). It shows
each feature's flash cost, exports a build config and creates the setup files (`settings.json`, Wi‑Fi, OPDS, KOReader sync).
If a device stops booting, see [docs/fix-bricked-xteink.md](docs/fix-bricked-xteink.md).

## Build

Requires [uv](https://docs.astral.sh/uv/) and PlatformIO (installed by `uv`).

```bash
git clone --recursive https://github.com/Unintendedsideeffects/madeinalab-reader --branch main-lab
cd madeinalab-reader
uv run pio run                                                   # default build
uv run python scripts/generate_build_config.py --profile standard && uv run pio run -e custom
```

Profiles, flags and CI builds: [docs/BUILD_CONFIGURATION.md](docs/BUILD_CONFIGURATION.md).
Web server and HTTP API: [docs/webserver.md](docs/webserver.md), [docs/http-api.openapi.yaml](docs/http-api.openapi.yaml).
Tests and checks: `./test/run_host_tests.sh`, `./scripts/check_all.sh`.

## Contributing

Pull requests go to `main-lab`. See [docs/contributing](docs/contributing/README.md). Translations: [docs/translators.md](docs/translators.md).

## Credits and license

Built on [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader), with features from
[CrossInk](https://github.com/uxjulia/CrossInk) and [cpr-vcodex](https://github.com/franssjz/cpr-vcodex) (MIT).
The Pokédex plugin is based on [BOOX-Pokedex-Wallpaper-Generator](https://github.com/m86-tech/BOOX-Pokedex-Wallpaper-Generator).
Not affiliated with Xteink.

[MIT](LICENSE)
