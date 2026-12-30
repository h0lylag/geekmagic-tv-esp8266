# Development

Branch from `dev` and open the pull request against `dev`. Commit titles follow [Conventional Commits](https://www.conventionalcommits.org/); the release notes are made from them.

## Build and install

Requires Python and [PlatformIO](https://docs.platformio.org/) (`pip install platformio`).

```bash
pio run                                                     # build
pio run -t upload                                           # install over USB, see docs/FLASHING.md
pio run -e ota -t upload --upload-port smartclock.local     # install over WiFi
pio device monitor                                          # serial log
```

The password for installing over WiFi is `admin`. To use your own, add `-D OTA_PASSWORD='"secret"'` to `build_flags` and the same password to `upload_flags`, without committing them. The page `/update` has no password, so this only protects port 8266.

## Test

The tests run the real firmware on Linux (or WSL, or Docker), with the emulator from the ESP8266 Arduino core and stand-ins for the display and WiFiManager. Requires `g++`, `make` and `git`.

```bash
pip install -r test/requirements.txt && playwright install chromium
pio run && test/host/build.sh
pytest test
```

`Clock` in `test/conftest.py` runs one clock. It can crash it, cut the power during a write, take away WiFi or the image storage, and read the flash memory and the firmware that the boot loader would install. The clock runs five times faster than normal; `start(speed=...)` changes that. `test/host/host.cpp` imitates those parts of the chip, `test/host/patch_core.py` corrects the emulator.

The emulator has no radio, display, button or flash timing, and never runs the installed firmware. Try changes to WiFi, display, button and updates on a clock as well.

CI also checks `clang-format --dry-run --Werror src/*.cpp src/*.h` and `ruff`.

## Structure

| File | Contents |
|---|---|
| `docs/` | HTTP API and first install over UART |
| `src/main.cpp` | Start sequence and main loop |
| `src/wifi_setup.cpp` | Connecting, the clock's own network, factory reset |
| `src/webserver.cpp` | HTTP API and firmware upload |
| `src/form_parser.cpp` | Receives uploads; replaces a part of the web server library that hangs when a connection is lost |
| `web/*.html` | The pages; `scripts/embed_web.py` puts them in the firmware |
| `src/display.cpp` | Clock, message, image and setup screens; the only file that uses the display library |
| `src/settings.cpp` | Settings and the power cycle counter, in two flash sectors |
| `src/startup.cpp` | Crash counter and safe mode |
| `src/firmware_check.cpp` | Checks an uploaded firmware file |
| `src/storage.cpp` | File system for images |
| `src/button.cpp` | Short and long presses |
| `src/logger.cpp` | Log on the serial port and at `/log` |
| `src/config.h` | Pins, times and limits |

Hardware: ESP8266 (built as NodeMCU v2), ST7789V 240 x 240. MOSI 13, SCLK 14, DC 0, RST 2, backlight 5 (PWM, inverted), button 4.

## Rules

- A new setting: add it with its default to `struct Settings`, and to `toJson()` and `fromJson()` in `src/settings.cpp`. Existing clocks keep their other settings.
- Restart with `restartClock()`, not `ESP.restart()`: that counts as a crash, and five in a row lead to safe mode.
- Keep new features out of `setupSafeMode()` and everything before it in `setup()`, so that a clock on which they crash can still be repaired without UART.
- The endpoints that geekmagic-hacs uses must keep working as `GET` and without a login: `/app.json`, `/space.json`, `/brt.json`, `/set`, `/delete`, and `POST /doUpload`.
- A handler that changes something is registered with `protect()`; upload callbacks check `fromOtherSite()` before writing.
- About 80 KB of RAM: keep texts in flash (`F()`, `PROGMEM`).

## Release

Merge `dev` into `main` and push a tag `vX.Y.Z` on it. `release-build.yml` puts that version in the firmware and publishes the release. In the source the version stays `dev`.
