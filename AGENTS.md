# AGENTS.md

## Cursor Cloud specific instructions

This repo is **ESP32-C3 firmware** built with **PlatformIO** (Arduino framework). It contains two
separate firmware apps in one project, selected via two config files:

| Firmware | Source dir | Config | Build command |
|----------|------------|--------|---------------|
| WiFi Setup (default) | `esp32_c3_wifi_setup/` | `platformio.ini` | `pio run` |
| Feature Test | `esp32_c3_feature_test/` | `platformio-feature.ini` | `pio run -c platformio-feature.ini` |

### Toolchain

- PlatformIO CLI lives in a Python venv at `~/.pio-venv`. The update script creates it and installs
  `platformio` there; `~/.pio-venv/bin` is on `PATH` via `~/.bashrc`, so `pio` works directly in an
  interactive shell. In non-interactive contexts use `~/.pio-venv/bin/pio` or prepend the venv to `PATH`.
- The espressif32 platform + toolchains and the cppcheck tool are cached under `~/.platformio` (populated
  on first build/check).

### Build / lint / test / run

- **Build:** `pio run` (WiFi Setup) and `pio run -c platformio-feature.ini` (Feature Test). Success
  produces `.pio/build/<env>/firmware.bin` and `firmware.elf`.
- **Lint (static analysis):** `pio check -e esp32c3_wifi_setup --skip-packages`. Use
  `--skip-packages` — without it cppcheck tries to scan the Arduino/ESP framework headers and reports
  `cppcheck failed to perform check!`. cppcheck itself is auto-installed by PlatformIO on first run.
  The only findings are low-severity `unusedFunction` notes on Arduino/BLE callbacks (`setup`, `loop`,
  `onConnect`, etc.) — these are false positives (the callbacks are invoked by the framework).
  Note: `pio check` does not reliably resolve env names from the alternate config, so linting the
  feature-test env via `-c platformio-feature.ini` errors with `UnknownEnvNamesError`; lint the
  default env, which shares the same toolchain and proves the linter works.
- **Tests:** There is no automated test suite in this repo.
- **Run / flash:** `pio run -t upload` flashes over USB serial and requires a **physical ESP32-C3
  DevKitM-1 board**. There is no hardware in the cloud VM, so firmware cannot be flashed or run here;
  the meaningful verification in the cloud is a successful build (compile + link + `firmware.bin`).

### Gotcha: the two configs share one `.pio/` directory

Both configs build into the same `.pio/` folder. Running one config removes the other env's build
artifacts (PlatformIO prunes build dirs for envs not in the active configuration). They cannot coexist
on disk — rebuild whichever firmware you currently need rather than expecting both `firmware.bin`
files to be present simultaneously.
