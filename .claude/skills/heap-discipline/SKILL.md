---
name: heap-discipline
description: Memory allocation judgment for the ESP32-C3 (~380KB RAM, no PSRAM, single 48KB framebuffer). Use whenever writing or reviewing code that allocates: new / malloc / std::vector / std::string, buffers, caches, or anything held across a loop or an activity lifecycle.
---

# Heap Discipline (ESP32-C3)

`scripts/check_firmware_rules.py` already rejects bare `new`, `std::shared_ptr`
and non-constexpr lookup tables. This is the judgment it cannot make.

**Fragmentation, not total usage, kills this device.** Free heap can read fine
while the largest free block is too small for the next allocation. Optimize for
not leaving holes, not just for using fewer bytes.

## Allocation decision procedure

Ask in order; stop at the first yes.

1. **Stack?** Local, bounded, under ~256 bytes total: plain array/struct.
2. **Compile-time constant?** `static constexpr` lives in flash, zero DRAM.
3. **Allocated once and reused for an activity's lifetime?** Allocate in
   `onEnter()`, hold in a member, release in `onExit()`. Never per-frame or
   per-iteration.
4. **Dynamic and fallible?** `makeUniqueNoThrow` from `lib/Memory/Memory.h`.
   Null-check, `LOG_ERR` with the size, return false.
5. **A C/SDK API takes ownership?** Only then `new (std::nothrow)` / `malloc`,
   with a comment naming who frees it.

## Fragmentation rules

- `reserve(n)` before any `push_back` loop; unknown n: estimate high.
- No allocation inside a loop or render path that could be hoisted.
- Full-screen-class buffers use the chunked `storeBwBuffer` /
  `restoreBwBuffer` path in `GfxRenderer`; never a second 48KB block.
- `std::string` / `String` only on cold paths; `snprintf` into `char[]` on
  hot/render paths.

## Self-review before handoff

- [ ] Every allocation null-checked with `LOG_ERR` (size) before the error return.
- [ ] Nothing allocated per loop/render iteration that could be hoisted.
- [ ] Every `push_back` loop has a preceding `reserve`.
- [ ] `onEnter` allocations are released in `onExit`.
- [ ] Each new allocation carries a one-line size + why-not-stack/static note.
