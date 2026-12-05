# CrossPoint Reader (ForkDrift) — agent notes

E-reader firmware for the Xteink X4: ESP32-C3, single-core RISC-V, ~380 KB RAM,
no PSRAM, one 48 KB framebuffer. Stability on that heap is the product.

## Verify before you hand back

- `scripts/check_all.sh` — fast lints (seconds). `scripts/check_all.sh --full`
  adds `pytest` and the host C++ unit tests (`test/run_host_tests.sh`, doctest
  files in `test/host/`). A fix ships with a host test that reproduces the bug.
- `scripts/check_firmware_rules.py` already enforces: no bare `new`, no SdFat /
  SDK classes outside `lib/hal/`, no raw `HalGPIO::BTN_*`, no `std::shared_ptr`,
  no `std::function` in `lib/`, no 800/480 literals in UI code, no string
  literals in `drawText`, no unaligned casts, `static constexpr` tables,
  `#pragma once`. It is a ratchet: do not raise
  `scripts/firmware_rules_baseline.json` to make a change pass.
- Firmware builds: `scripts/pio-locked.sh run -e default` (never two pio builds
  at once). No device flashing from an agent session.

## Judgment the lints cannot make

- **Fragmentation, not total free heap, kills this device.** Allocate once
  (in `onEnter()` or at first use) and reuse; never allocate per
  loop iteration, per page, or per render. `reserve()` vectors before filling.
  Prefer stack/fixed buffers under ~256 bytes, `static constexpr` data, then
  `makeUniqueNoThrow` (null-check + `LOG_ERR` with the size). Justify every new
  heap allocation in a one-line comment (size, why not stack/static).
- No `std::string` / Arduino `String` on hot or render paths; `snprintf` into a
  fixed `char[]`.
- `HalFile` closes in its destructor; close explicitly only before
  `Storage.remove()`/reopen of the same path, and close member handles in
  `onExit()`. Delete FreeRTOS tasks before the owning activity is destroyed.
- Missing SDK capability? Add a method to the HAL (`lib/hal/`), never reach
  around it. User-facing text goes through `tr(STR_*)`; keys live in
  `lib/I18n/translations/english.yaml`. Never edit `*.generated.h`.
- Changing a serialized cache layout means bumping that file's version constant
  (e.g. `SECTION_FILE_VERSION`) and updating `docs/file-formats.md`.
- Scope: a dedicated reader, not a PDA (`SCOPE.md`). Keep diffs to one concern;
  report out-of-scope problems by appending to `docs/FINDINGS.md` instead of
  fixing them in passing.
