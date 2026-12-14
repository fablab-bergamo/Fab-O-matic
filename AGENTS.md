# AGENTS.md

This file provides guidance to AI coding agents working with code in this repository. `CLAUDE.md` only imports it, so there is a single copy to maintain.

## Project overview

Fab-O-matic is an ESP32 firmware (PlatformIO + Arduino framework, C++23) for an RFID card reader that controls access to Fab Lab machines. Boards talk MQTT to a backend server (separate repo: fablab-bergamo/rfid-backend) and switch machine power via a relay or an MQTT switch (e.g. Shelly). The `hardware/` folder contains PCB designs only — all firmware lives in `src/`, `include/`, `conf/`.

## Build and test commands

First build requires `conf/secrets.hpp` — copy it from `conf/secrets.hpp.example`.

```shell
pio run -e wokwi                  # build (wokwi env needs no hardware; simulation flags on)
pio run -e hardware-rev0-en_US    # build a release hardware image
pio test -e qemu --without-testing --without-uploading -f test_logic    # build one test image
python tools/qemu_test.py --log test_logic.log                          # run it in QEMU (needs qemu-system-xtensa, see below)
pio check --environment wokwi --fail-on-defect=high                     # clang-tidy lint (as CI runs it)
```

Tests (Unity framework, in `test/test_*`) cannot run on the host: they execute either on real hardware over USB, or in Espressif's QEMU fork (`qemu-system-xtensa` from https://github.com/espressif/qemu/releases, Linux and Windows builds; point `QEMU_ESP32` at the executable or put it in PATH). CI (`tests_qemu.yml`) builds each test image with `pio test -e qemu --without-testing --without-uploading -f <test_name>` and runs it with `tools/qemu_test.py`, which assembles the flash image, reads the serial output and checks the Unity summary. Test suites: test_mqtt, test_logic, test_savedconfig, test_tasks, test_chrono. There is no local toolchain check besides these: after changing firmware code, build the affected environment and run the suites in QEMU (or let `tests_qemu.yml` do it on the pull request). Running a suite on attached hardware (`pio test -e <env> -f test_logic`) needs an environment with the simulation flags for that board: only `wokwi` (ESP32-S2) and `qemu` (ESP32) have them, the former `esp32-s3` test environment no longer exists. The Wokwi CI workflow was removed because of the CI-minute limits of the free Wokwi license; the `wokwi` environment remains for the interactive demo.

QEMU limits that shape the `qemu` environment: no WiFi (starting WiFi crashes the firmware, hence `WIFI_SIMULATION`), no RMT peripheral (a NeoPixel write blocks forever, hence the plain LED in `PINS_QEMU`), plain ESP32 only (no S2; the S3 console goes over USB).

Releases are semver-tagged (`git tag` lists them); the `release.yml` workflow (manual `workflow_dispatch`) tags, builds `hardware-rev0-it_IT`/`hardware-rev0-en_US`/`wokwi`, and publishes a GitHub release with the firmware zips (the tag is deleted again if the build fails). Other CI: `build.yml` (matrix build + firmware artifact upload on every PR; a variant which does not compile fails the check), `linter.yml` (clang-tidy via `pio check` on tag push only, informational: it never blocks a PR), `sizes.yml`/`tags_sizes.yml` (firmware size diff vs. previous commit/tag, posted as a PR comment), `docs.yml` (Doxygen → GitHub Pages on release).

## PlatformIO environments

Each environment selects GPIO pins via a `PINS_xx` define (mapped in `conf/pins.hpp`) and language via `FABOMATIC_LANG_xx_xx`. Key environments:

- `wokwi` — Wokwi emulator demo (ESP32-S2); sets `MQTT_SIMULATION=true` and `RFID_SIMULATION=true`
- `qemu` — test images for QEMU (plain ESP32); same mocks plus `WIFI_SIMULATION=true` and the `PINS_QEMU` pin table
- `hardware-rev0-it_IT` / `hardware-rev0-en_US` — release builds for real PCBs (ESP32-S3)
- `esp32-devboard`, `wrover-kit-it_IT` — prototyping/debugging boards

When `RFID_SIMULATION` is set, `RFIDWrapper<MockMrfc522>` replaces the real driver and fakes card taps from the whitelist; when `MQTT_SIMULATION` is set, a `MockMQTTBroker` runs in a separate thread on the ESP32. When `WIFI_SIMULATION` is set, `FabBackend` does not associate to WiFi: it only starts the TCP/IP stack and reaches the mock broker on `127.0.0.1`; `FabBackend::linkUp()` is the link check to use instead of `WiFi.status()`. The tests rely on these mocks.

## Architecture

- **Cooperative scheduler, no RTOS tasks**: `Tasks::Scheduler`/`Tasks::Task` (`include/Tasks.hpp`). `src/main.cpp` declares all periodic tasks (RFID polling, MQTT refresh, watchdog, poweroff/logoff checks, LED, etc.) as namespace-scope objects that self-register with the scheduler; `loop()` just calls the scheduler.
- **Global singletons** live in namespace `fabomatic::Board` (`include/globals.hpp`), instantiated only by `main.cpp` — `rfid`, `lcd`, `logic`, `scheduler` (+ `broker` under simulation).
- **`BoardLogic`** (`include/BoardLogic.hpp`) is the central state machine (`Status` enum: LoggedIn, MachineFree, MaintenanceNeeded, …). It owns the `Machine`, `AuthProvider`, `FabBackend` and drives LCD/LED/buzzer/relay from status changes.
- **`FabBackend`** handles MQTT request/response with the backend. Message types are the `Query`/`Response` class hierarchies in `include/MQTTtypes.hpp` (payloads are hand-built JSON in `src/MQTTtypes.cpp`); `BufferedMsg` queues important events (start/stop of use, maintenance) while the backend cannot be reached and replays them later, oldest first, with a `"replay":true` flag. Delivery is at-least-once: a query published but not answered is replayed too. `processQuery` is the only place which queues a failed query. Replies carry no correlation id, so a reply arriving after its timeout is taken as the answer to the next query — fixing that needs a backend protocol change.
- **`AuthProvider`** authenticates a card UID: backend first; if the backend gives no answer, the compile-time `whitelist` in `conf/secrets.hpp`, then `CachedCards` (cards recently accepted by the backend, persisted to flash). A refusal from the backend is final, even for a whitelisted card.
- **`SavedConfig`** persists settings (WiFi, MQTT, machine id, last machine name given by the backend, cached cards) as JSON in flash; the `magic_number` field versions the layout — bump it when changing persisted fields. Settings saved by an older layout are still loaded (missing fields keep their default, see the `>= 0x51` check in `fromJsonDocument`), so deployed boards keep their configuration across an update; only settings saved by a newer layout are discarded. The JSON text must fit in 4096 bytes (`MAX_JSON_SIZE`): `SaveToEEPROM()` refuses anything larger and `FabBackend::saveBuffer()` then persists only the most recent buffered messages.
- **`RFIDWrapper<Driver>`** is a template (implementation in `src/RFIDWrapper.tpp`) over `Mrfc522Driver` or `MockMrfc522`, chosen at compile time.
- **Configuration** is compile-time in `conf/`: `conf.hpp` (timeouts, behaviours), `pins.hpp` (per-board GPIO tables), `secrets.hpp` (credentials + RFID whitelist; gitignored). Some settings (grace period, autologoff) can be overridden at runtime by the backend, and WiFi/MQTT-broker/machine-id by the WiFiManager captive portal. The portal is opened by the factory-defaults button (`pins.buttons.factory_defaults_pin`, polled every 500 ms, must be held for `conf::tasks::FACTORY_DEFAULTS_HOLD_TIME`, 3 s): it first overwrites the saved settings with the compile-time defaults — cached cards and buffered messages included — then opens the portal. The board hostname (OTA/mDNS) is `BOARD<machine id>`.
- **Localization**: `include/language/` has one header per locale selected by `FABOMATIC_LANG_xx_xx`; to add a language, add a header and update `lang.hpp`.
- **Build scripts**: `tools/git_version.py` (pre) injects the git version; `tools/metrics_firmware.py` (post) produces firmware size metrics.
- **Platform**: uses a Tasmota-maintained fork of `platform-espressif32` (pinned release zip URL in `platformio.ini`, not the upstream Espressif platform) — relevant when bumping the ESP-IDF/Arduino-core version. This is deliberate: its slimmed framework keeps the firmware (~1.0 MB) inside the 1.3 MB app slots of `default.csv`, which deployed boards need for OTA updates. The official `platformio/espressif32@9.0.0` was tried (PR #52): the image grows to ~1.4 MB, needing a bigger partition table and therefore a USB reflash of every board. The platform installs `pioarduino-core` into PlatformIO's penv on first build.
- **Whitelist**: `tools/update_whitelist.py <users file>` imports active admins / Fab Staff from the backend user table into `conf/secrets.hpp` and adjusts `LEN` (the array size in `include/WhiteList.hpp` follows it).
- **Network security model**: MQTT to the backend is plaintext (`WiFiClient`, port 1883, username/password only — no TLS), so it is only as safe as the local network it runs on; the WiFiManager config portal (factory-defaults button) also opens an unprotected AP. ArduinoOTA (`src/OTA.cpp`) requires the password in `secrets::credentials::ota_password` (`conf/secrets.hpp`) since it can otherwise be used to push arbitrary firmware from anyone on the same Wi-Fi. The diagnostic port (`src/Diag.cpp`, TCP `conf::debug::DIAG_PORT`, default 23) sends a read-only status text to whoever connects, without authentication: it must never carry credentials or card numbers. It is serviced wherever ArduinoOTA is (`loop()` and `Tasks::delay()`), so it also answers in the hardware-failure loop of `setup()`. Flag before changing OTA/MQTT auth so the intended threat model is confirmed.

## Machine ID

`conf::default_config::machine_id` is 0 (`MachineID::NOT_ASSIGNED`) in every firmware build, simulated ones included, and 1 in test builds only (`PIO_UNIT_TESTING`): the test suites need a board which already has its machine. In the Wokwi demo the mock broker plays the backend and gives machine 1 to the board (`MockMQTTBroker::assignRequest`). A board with ID 0 stays in `Status::NotConfigured` and refuses every login (`BoardLogic::isAssigned()`). The ID is set by the WiFi portal or by an `assign` backend request (`BoardLogic::assignMachine`, `SavedConfig::SaveMachineID`) and must survive every path which replaces the saved settings by defaults (see `SavedConfig::LoadFromEEPROM`). `conf::debug::LOAD_EEPROM_DEFAULTS` resets the other settings at every boot but keeps the ID (`SavedConfig::DefaultConfigKeepingMachineID`); only the factory-defaults button clears it.

## Gotchas

- `.gitattributes` stores text files with LF and declares the hardware files (PDF, ZIP, pictures, CAD) binary. When adding a new kind of binary file under `hardware/`, add its extension there. If `git status` ever shows dozens of modified files, it is a line-ending problem: `git diff --stat --ignore-cr-at-eol` shows the real changes.
- Blocking code must wait with `Tasks::delay()`, not Arduino `delay()`: it keeps servicing ArduinoOTA. All scheduler tasks run in the loop task, which the 60 s task watchdog monitors; the `static_assert` at the end of `conf/conf.hpp` budgets the longest blocking sequence, so revisit it when adding waits or raising timeouts.
- A GPIO must be configured with `pinMode()` before `digitalWrite()` has any effect (the Arduino core ignores the write otherwise); to preset a level before enabling an output, use `gpio_set_level()` as `Machine::configure` does for the relay. `pinMode()` on a pin attached to another peripheral (the buzzer's LEDC tone on the PCB) detaches it.
- On the PCB (`PINS_HARDWARE_REV0`) the PSRAM of the ESP32-S3-WROOM-1-N4R8 must stay disabled: it shares GPIO35-37 with the RFID reader (`#error` in `conf/pins.hpp`).
- `include/globals.hpp` defines (not just declares) the `Board` globals, so it must be included by exactly one translation unit (`main.cpp`).
