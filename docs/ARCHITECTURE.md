# Architecture

![Firmware architecture](images/architecture_schematic.svg)

## Design rules

- **One source of truth per concern.** `Config` holds settings, `Schedule` holds the
  curves, `Engine` holds runtime state (mode, outputs). Nothing else caches them.
- **The main loop owns the hardware.** HTTP handlers run in the async TCP task, so
  `WebUi` only mutates in-memory structs and queues an action bitmask; `webLoop()` applies
  it from `loop()` (save to flash, reattach PWM pins, reconfigure time, connect Wi-Fi,
  reboot). BLE provisioning queues its Wi-Fi request the same way. The exceptions are the
  OTA upload, which writes flash from the web task as the data arrives, and
  `/api/time`, which stores the epoch in NVS directly.
- **A bad update rolls back.** A newly flashed firmware image is only marked valid once it
  has run for more than 60 s and a network (station connected or setup AP up) has stayed up
  for 15 s in a row. A crash or power cut before that makes the bootloader go back to the
  previous image at the next start. From 3 minutes on, the firmware rolls back and restarts
  by itself at the first moment no network is up, if none has yet stayed up for 15 s: a
  network that comes up just before 3 minutes, or a flapping link that is up at that
  moment, gets its chance first. A reboot or factory reset requested from the web UI or the
  button, and the start of a new web upload, mark the running image valid first. The web
  upload's `Update` calls and the loop's cleanup of an abandoned upload (no chunk for 30 s)
  share a mutex of their own, separate from the state lock.
- **One lock for shared state.** A recursive mutex (`stateLock()` / `StateGuard`) is held
  by the web middleware around every request, by `engineLoop()`, by `webLoop()` and by the
  knob's calls into the engine, so a handler never changes `cfg` or `profiles` while the
  engine is reading them. The action bitmask itself is updated atomically.
- **Outputs fail safe.** Channels are attached and set to 0 % before networking starts,
  disabled or unused channel pins, and pins a channel no longer uses, are parked at their
  "off" level. Thermal shutdown latches until the temperature drops below the dimming
  threshold, and a lost temperature reading holds the last thermal state instead of
  releasing it. Pins the chip cannot drive (flash, PSRAM, USB, input-only) are refused
  when settings are saved, so a bad backup cannot crash the board at boot.
- **Settings saves do not blink the lights.** `channelsReconfigure()` compares the PWM-related
  settings with what is applied and only detaches / re-attaches when they changed.
- **Everything is JSON.** Config and profiles are serialised with ArduinoJson and stored
  in NVS (namespace `cfg`, key `json`; namespace `prof`, one key per profile). The same
  functions back the REST API and the backup / restore file, so there is exactly one
  schema.
- **LittleFS only holds the web UI.** Settings never live there, so uploading a new UI
  image, over USB or from the browser, cannot erase them. Firmware from before 2026-12 kept
  `/config.json` and `/profiles.json` on LittleFS; the first boot of newer firmware moves
  them into NVS and deletes the files.
- **No dynamic allocation in the control path.** All structs are fixed size
  (`MAX_CHANNELS`, `MAX_PROFILES`, `MAX_POINTS` in `include/pins.h`).

## Runtime flow

`setup()` in [src/main.cpp](../src/main.cpp):

1. Mount LittleFS, load config and profiles from NVS (defaults if missing or corrupt).
   Saved pins that clash are settled by priority: knob, then sensors, then relay, then
   channels; a channel that loses its pin is disabled.
2. `channelsBegin()` attaches PWM at 0 %, `engineBegin()` resets state, `knobBegin()`
   starts the encoder sampler if knob pins are set.
3. `timeBegin()` restores the last persisted epoch from NVS (flagged approximate) and
   starts SNTP with the configured POSIX TZ.
4. `sensorsBegin()`, `wifiBegin()` (station if credentials exist, otherwise AP),
   `webBegin()`, `bleBegin()` (no-op unless built with `ENABLE_BLE`).

`loop()` polls every subsystem; the only blocking call is a 2 ms delay. `engineLoop()`
runs every 50 ms:

```
for each channel:
  level = schedule(active profile, minute of day)      # or manual / off / preview; a synced
                                                        # channel uses the first synced one's curve
  level = 0 if the channel is switched off              # stays off in every mode
  level *= cloud factor                                 # if channel.effects
  level  = max(level, lunarMax * moon illumination)     # if lunar enabled and channel.moon
  level *= master/100 * acclimation * thermal
  level  = 100 * thermal if lightning flash              # if channel.effects and not switched off
  output moves toward level at most slew %/s            # jumps at once for the knob,
                                                        # lightning, preview, shutdown
  channelWrite(output)  ->  min/max/gamma -> LEDC duty (inverted if configured)
relay = any output > 0 (off after delay)
```

`timeKnown()` gates the schedule: with no NTP and no restored epoch the engine holds
`fallbackLevel` instead of running a curve at a wrong time.

## Components

| Component | Files | Responsibility |
|---|---|---|
| Config | `src/Config.*` | `Config` struct, defaults, JSON in/out, NVS storage and the one-time move from LittleFS, `deviceId()` (last 4 hex digits of the MAC, used for the default AP name and hostname). Passwords are masked in the API unless `includeSecrets`. |
| Schedule | `src/Schedule.*` | `Profiles` (up to 5), per-channel sorted `(minute, level)` points, `scheduleLevelAt()` with linear or cosine interpolation and midnight wrap. |
| Effects | `src/Effects.*` | Moon phase from a known new-moon epoch; `CloudSim` random smooth dips; `LightningSim` random pulse groups. Pure functions / small state machines, no hardware. |
| Engine | `src/Engine.*` | Mode state machine (auto, manual, off, preview, timed return to auto), combines all inputs, slew limiter, thermal latch, relay, status JSON. Also keeps synced channels on one manual level and one curve, and switched-off channels at 0 (tested in `test/engine`). |
| Channels | `src/Channels.*` | LEDC attach/detach, logical % → driver % mapping, inversion, parking of unused pins. |
| TimeKeeper | `src/TimeKeeper.*` | SNTP with TZ, epoch persisted to NVS every 5 min, manual set from browser, synced / approximate / unknown flags. |
| Sensors | `src/Sensors.*` | SHT31-D on I2C (0x44 or 0x45, read every 10 s), non-blocking DS18B20 polling, and externally posted temperature and humidity with a 10 min staleness window. The reported temperature is the SHT31-D's, else the DS18B20's, else the posted one; thermal protection uses the hottest valid, fresh reading of the three. A posted temperature outside −50…125 °C is refused (`/api/sensors` answers 400). A lone DS18B20 reading of exactly 85 °C (its power-on value) is ignored until the next reading confirms it, unless the previous reading was already 80 °C or more: a real climb through 85 °C is taken at once. |
| WifiManager | `src/WifiManager.*` | Station with 20 s timeout → AP `LEDctrl-xxxx` (`xxxx` = `deviceId()`) with captive DNS; retries station every 2 min; closes the AP 3 min after it started and at least 30 s after the station connected, or 60 s after connecting when new Wi-Fi details were just saved in the portal (`POST /api/wifi/apclose` closes it at once); mDNS and ArduinoOTA once connected. |
| WebUi | `src/WebUi.*` | ESPAsyncWebServer: static files from `/www`, JSON API, captive-portal probes, OTA upload, deferred action queue. |
| Knob | `src/Knob.*` | Optional rotary encoder: sampled every 0.5 ms by an `esp_timer`, debounced, one click counted per rest position reached, direction-aware acceleration, debounced push switch. Knob changes bypass the slew limit. Calls `engineKnobTurn()` / `engineKnobPress()`. |
| BleProv | `src/BleProv.*` | NimBLE service 0xFFF0: write SSID / password / connect, notify Wi-Fi status. Compiled only in `esp32dev-ble`. |
| Web UI | `data/www/` | Single-page vanilla JS app polling `/api/status` every 2 s; schedule editor draws curves with the same interpolation as the firmware (tested in `test/ui`). |

## Memory and flash

Partition table `min_spiffs.csv`: two 1.9 MB OTA app slots, a 128 KB LittleFS for the web
UI and a 20 KB NVS for settings, schedules and the clock. The UI is ~40 KB uncompressed;
settings take about 1–2 KB of NVS and each profile 0.5–1.7 KB depending on channels. Static RAM use is about 60 KB on esp32dev; profiles are the
largest static block (~5.4 KB).

## Extending

- A new effect: add a simulator to `Effects.*`, a factor in `engineLoop()`, flags in
  `Config` (+ JSON in/out) and inputs in the Effects tab.
- A new sensor: feed `sensorsSetExternal()` or extend `Sensors.cpp`; the engine only
  calls `sensorTemperature()`.
- A new board: add a block to `include/pins.h` and an `[env:...]` to `platformio.ini`.
