# geekmagic-tv-esp8266

ESP8266 clock firmware (PlatformIO, Arduino). Read [CONTRIBUTING.md](CONTRIBUTING.md) for commands, structure and rules, and [docs/API.md](docs/API.md) for the endpoints.

- Work from and to `dev`. Never push tags or create releases: a tag publishes firmware.
- Never upload to a device without being asked; most changes can be tested with `test/host/build.sh` and `pytest test`.
- `src/web_pages.h` is generated. Edit `web/*.html`.
- Use TFT_eSPI in `src/display.cpp` only, after the other libraries: it switches off the global names `File` and `FS` that they need.
- `WiFi.disconnect(true)` erases the saved network. Use it for a factory reset only.
- Quick power cycles also count as failed starts, so `setup()` checks for the factory reset first.
