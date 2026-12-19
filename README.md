# Mean Well LED Controller

![The controller in a grow tent: a black 3D-printed box labelled "Mean Well Power Supply Controller", with its dimming knob, sits on an LED bar's heat sink next to a Mean Well XLG-240-M-AB driver; a white RJ12 keystone jack carries the dimming pair, and a Carolina Reaper pepper plant grows below](docs/images/hero_setup.jpg)

Programmable PWM dimming controller for Mean Well **3-in-1 dimmable** LED drivers
(HLG / XLG / ELG "B" and "AB" types) on an ESP32: sunrise and sunset schedules,
growth-phase profiles, lunar / cloud / lightning effects, thermal protection and a
Wi-Fi web interface. Think "Optic LED Master Controller V3 without the screen", plus
the effects found on reef-aquarium controllers.

## Current architecture

![Firmware architecture: Schedule, Effects, Sensors and TimeKeeper feed the Engine, which computes one target level per channel and slews the Channels (LEDC PWM) that drive the Mean Well DIM+/DIM- inputs and an optional relay; WebUi, WifiManager and BleProv drive dashed configuration paths into Config, Schedule and Engine; Config and Schedule persist to NVS](docs/images/architecture_schematic.svg)

`src/main.cpp` is intentionally small: it mounts the filesystem, loads config and
profiles, puts every PWM output at 0 %, then polls each subsystem from one loop. The
accent-colored path is the level computation from schedule to driver; dashed lines are
configuration paths (web UI, BLE, the knob). HTTP handlers never touch the outputs
directly: they change settings under a lock and queue actions that the main loop applies. See
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the component breakdown and the
per-channel formula.

### Wiring

![Wiring: a 5 V supply powers the ESP32; each PWM GPIO drives a 1 kΩ base resistor into an NPN transistor whose collector goes to the driver's DIM+ and emitter to DIM- and ESP32 ground, with a 10 kΩ pull-up from base to 3.3 V so the driver sits at 0 % while the GPIO floats at boot and an optional 10 kΩ pull-up from DIM+ to 10 V for sharper edges; a DS18B20 with 4.7 kΩ pull-up on the 1-Wire pin; an optional relay on another GPIO breaks the drivers' AC line; the driver's +V/-V feeds the LED fixture](docs/images/wiring_diagram.svg)

Mean Well's DIM+ / DIM- input accepts a **10 V PWM signal at 100 Hz – 3 kHz**, and the
driver itself sources about 100 µA into DIM+. One NPN (or small MOSFET) per channel in
open-collector configuration therefore gives a 0–10 V PWM from a 3.3 V GPIO with no
extra supply; the firmware's per-channel **Invert** flag compensates for the inversion.
The base pull-up matters: a floating GPIO at boot would otherwise leave the transistor
off and the driver at 100 %. XLG "AB" and HLG "C" B-types dim to off (minimum 8 % / 6 %);
the older HLG-xxxH-B units stop at ~10 %, which is what the optional relay is for. See
[docs/HARDWARE.md](docs/HARDWARE.md)
for the datasheet figures, alternative level-shifting stages (10 V pull-up,
optocoupler), pin maps per board and the sensor and relay hookups.

### Web UI

A single-page app served from LittleFS, usable from a phone over the controller's own
access point or from the LAN: live channel bars and manual sliders, an interactive 24 h
curve editor with a sunrise/sunset wizard, effects and protection settings, Wi-Fi
onboarding, OTA update and backup/restore. Everything the UI does is also a JSON
endpoint under `/api/`. See [docs/WEB_UI.md](docs/WEB_UI.md).

### Touch panel (optional)

A 2.8" ESP32 touch display (ESP32-2432S028, "cheap yellow display") can sit anywhere on
the same Wi-Fi network and control every controller without a phone: mode, channel levels
and master for one controller at a time, switching between them with two arrows. It uses
the same REST API as the web UI, so the controllers need no change. See
[docs/DISPLAY.md](docs/DISPLAY.md); its firmware is in [display/](display/).

## Implemented features

- Up to 8 LEDC PWM channels (6 on the ESP32-C3 DevKit, 3 on the XIAO), 8–14 bit, 100 Hz – 3 kHz, per-channel
  invert, driver minimum / maximum %, gamma curve, global master, slew-rate limiting,
  unused pins parked at "off"
- Up to 5 profiles (growth phases) with one 24 h curve per channel of up to 16 points,
  linear or cosine interpolation, curves that wrap past midnight, sunrise/sunset wizard,
  60 s whole-day preview on the real fixture
- Modes Auto / Manual / Off plus timed pause (feeding, maintenance, spraying) that
  returns to Auto by itself
- Several drivers on one controller, each on its own channel: switch one off without touching the
  others, or sync any of them to share one schedule and one slider
- Optional rotary-encoder knob at the fixture: turn to dim, press to return to Auto
- Optional touch panel on the network that controls every controller (separate firmware
  in `display/`)
- Lunar cycle from the real moon phase, random passing clouds, on-demand lightning
  storms, each opt-in per channel
- Acclimation ramp for new plants or corals (start % → 100 % over N days)
- Temperature and humidity from an SHT31-D (or temperature from a DS18B20), or posted
  from outside. Thermal protection from that temperature: proportional
  dimming between two thresholds, latched shutdown, automatic recovery
- Optional relay / SSR output for a true off with older HLG-B drivers and to cut standby power
- Clock persisted to NVS every 5 min so a power cut without NTP resumes the schedule at
  approximately the right time; configurable fallback level when time was never known
- AP-first Wi-Fi onboarding with captive portal, automatic fallback to AP when the home
  network is lost, mDNS (`ledctrl-xxxx.local`, unique per board), optional BLE provisioning build
- REST API for everything (Home Assistant RESTful integration, Node-RED, curl), browser
  OTA for firmware and UI, ArduinoOTA, one-file backup and restore
- Builds for the Seeed XIAO ESP32-C3 (one board per driver), the XIAO ESP32-S3 as a
  drop-in replacement ([flashing it](docs/BUILD.md#flashing-a-xiao-esp32-s3)), classic
  ESP32, ESP32-C3 DevKit and ESP32-S3 DevKit; Node unit tests for the UI's curve math and a
  PC test of the engine's channel sync and off switches

See [docs/FEATURES.md](docs/FEATURES.md) for the market survey behind these choices and
the ideas not implemented yet.

**Tested on hardware so far:** XIAO ESP32-C3 controllers driving Mean Well XLG and HLG
drivers through the open-collector stage (option A, with a 2N7000 or a 2N3904), the KY-040
knob, and both touch panel versions. **Not tested yet:** DS18B20 thermal protection, the
relay output, a real SHT31-D, the PCBs (not fabricated yet), the three-driver enclosure, channel sync
and off switches on real drivers, and the new XIAO ESP32-S3 build.

## Documentation

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — design rules, runtime flow and
  component responsibilities
- [docs/HARDWARE.md](docs/HARDWARE.md) — Mean Well dimming specs, level-shifting
  circuits, pin maps, perfboard layout, temperature sensor, knob and relay wiring
- [docs/WEB_UI.md](docs/WEB_UI.md) — first start, UI pages, security, REST API with
  Home Assistant examples, BLE provisioning
- [hardware/enclosure](hardware/enclosure/) — 3D-printable enclosure (STEP, STL, from a
  build123d script) for the 60 × 40 mm board, perfboard or PCB, with what goes where
- [hardware/sensor-housing](hardware/sensor-housing/) — 3D-printable hanging housing
  (STEP, STL) for the SHT31-D sensor
- [hardware/pcb](hardware/pcb/) — KiCad project and Gerbers for a printed circuit board that
  replaces the perfboard in the same enclosure
- [hardware/pcb-3ch](hardware/pcb-3ch/) and [hardware/enclosure-3ch](hardware/enclosure-3ch/) —
  a separate board and enclosure for three drivers on one controller, each with its own channel
  and RJ12 jack
- [docs/BOM.md](docs/BOM.md) — bill of materials with Digi-Key part numbers: controller
  on perfboard, knob, SHT31-D sensor, relay, optocoupler stage, touch panel
- [docs/DISPLAY.md](docs/DISPLAY.md) — the optional touch panel: install, Wi-Fi setup,
  dashboard, settings, touch pressure, troubleshooting
- [docs/BUILD.md](docs/BUILD.md) — prebuilt binaries and how to flash them, compiling the
  controller and touch panel firmware, OTA, tests, publishing a release
- [docs/FEATURES.md](docs/FEATURES.md) — survey of comparable controllers and the
  resulting feature list / roadmap

## Getting the firmware

Ready-made binaries for the XIAO ESP32-C3 controller and the touch panel are on the
[releases page](https://github.com/duceppemo/meanwell-led-controller/releases). To build
them yourself, or for another board, see [docs/BUILD.md](docs/BUILD.md). Changes are
listed in [CHANGELOG.md](CHANGELOG.md).

## Contributing

Bug reports, build reports and pull requests are welcome: see
[CONTRIBUTING.md](CONTRIBUTING.md) and the [code of conduct](CODE_OF_CONDUCT.md). Report
security problems privately as described in [SECURITY.md](SECURITY.md).

## Licence

[MIT](LICENSE) © 2026 Marc-Olivier Duceppe. The firmware also includes third-party
libraries under their own licences, listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
