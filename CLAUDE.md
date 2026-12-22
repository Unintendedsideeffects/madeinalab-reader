# MADEINALAB · Crosspoint fork

E-reader firmware for the Xteink X4 (ESP32-C3, ~380 KB RAM, no PSRAM).

- Fast lints: `scripts/check_all.sh`; add `--full` for `vulture`, `pio check`
  (cppcheck), and `pytest` (which runs the host C++ unit tests via
  `test/run_host_tests.sh`, doctest files in `test/host/`).
- Firmware build: `scripts/pio-locked.sh run -e default`.
