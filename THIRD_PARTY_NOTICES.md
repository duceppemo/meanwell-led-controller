# Third-party software

This project's own code, documentation, drawings and enclosure files are under the
[MIT licence](LICENSE). The firmware binaries also contain the libraries below, each under
its own licence. PlatformIO downloads them when you build; the versions are pinned in
`platformio.ini` and `display/platformio.ini`.

| Library | Used by | Licence |
|---|---|---|
| [Arduino-ESP32 core](https://github.com/espressif/arduino-esp32) (via [pioarduino](https://github.com/pioarduino/platform-espressif32)) | controller, panel | LGPL-2.1 |
| [ESP-IDF](https://github.com/espressif/esp-idf) (precompiled in the core) | controller, panel | Apache-2.0 |
| [ESPAsyncWebServer](https://github.com/ESP32Async/ESPAsyncWebServer) | controller | LGPL-3.0 |
| [AsyncTCP](https://github.com/ESP32Async/AsyncTCP) | controller | LGPL-3.0 |
| [ArduinoJson](https://github.com/bblanchon/ArduinoJson) | controller, panel | MIT |
| [OneWire](https://github.com/PaulStoffregen/OneWire) | controller | MIT-style (Dallas Semiconductor / Jim Studt / Paul Stoffregen) |
| [DallasTemperature](https://github.com/milesburton/Arduino-Temperature-Control-Library) | controller | MIT |
| [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino) (`esp32dev-ble` only) | controller | Apache-2.0 |
| [LovyanGFX](https://github.com/lovyan03/LovyanGFX) | panel | FreeBSD, with parts under MIT and the Adafruit BSD licence |

The LGPL libraries are linked statically. Their source, and this project's full source
needed to rebuild and relink the firmware with a modified version of them, are public:
see [docs/BUILD.md](docs/BUILD.md).
