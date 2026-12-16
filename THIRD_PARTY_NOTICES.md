# Third-party software

This project's own code, documentation, drawings and enclosure files are under the
[MIT licence](LICENSE). The firmware binaries also contain the libraries below, each under
its own licence. PlatformIO downloads them when you build: the controller's `platformio.ini` gives version
ranges (`^x.y.z`), `display/platformio.ini` exact versions.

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

## PCB libraries

The KiCad project in `hardware/pcb/` uses symbols, footprints and 3D models from the
[KiCad libraries](https://www.kicad.org/libraries/license/), under CC-BY-SA 4.0 with an
exception that leaves designs made with them under their own licence.
`hardware/pcb/meanwell_led_controller.pretty/R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal_PadCourtyard.kicad_mod`
is a modified copy of the KiCad footprint of the same name without `_PadCourtyard`, from
`Resistor_THT.pretty` (narrower courtyard at the lead ends).
`hardware/pcb/meanwell_led_controller.pretty/R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical_TightCourtyard.kicad_mod`
is a modified copy of `R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical` from the same library
(courtyard drawn tight round the body and the second pad, so standing resistors can sit
side by side). Both stay under CC-BY-SA 4.0 with that exception.

## 3D models

`hardware/sensor-housing/adafruit_2857_sht31d.step`, the 3D model of the SHT31-D breakout, is
copied unchanged from [Adafruit_CAD_Parts](https://github.com/adafruit/Adafruit_CAD_Parts).
`hardware/sensor-housing/sht31_housing_assembly.step` contains a placed and partly recoloured
copy of it. It is under the MIT licence, Copyright (c) 2016 Adafruit Industries; the full
text is in
[hardware/sensor-housing/LICENSE-Adafruit_CAD_Parts.txt](hardware/sensor-housing/LICENSE-Adafruit_CAD_Parts.txt).
