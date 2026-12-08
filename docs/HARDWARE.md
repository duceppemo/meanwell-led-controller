# Hardware: driving Mean Well 3-in-1 dimming from an ESP32

## What the driver expects

Mean Well "B" (HLG, ELG) and "AB" (XLG, ELG, HLG) types have a **DIM+ / DIM-** pair
that accepts one of three signals, auto-detected (from the HLG-240H and XLG-240 datasheets):

| Signal | Range | Notes |
|---|---|---|
| DC voltage | 0–10 V (XLG-AB, HLG-C-B) / 1–10 V (older HLG-H-B) | 10 V = 100 % |
| **PWM, 10 V amplitude** | **100 Hz – 3 kHz** | duty cycle = output level. XLG: above 2 kHz the output only starts at 10–15 % duty |
| Resistance | 10 kΩ – 100 kΩ (100 kΩ = 100 %) | the driver sources ~100 µA (typ.) into DIM+ |

Minimum dimming level is about **8 % (XLG)** / **6 % (HLG-C)**; below that the output
current is "not defined". XLG "AB" and HLG "C" B-types **dim to off** at 0 % duty, 0 V or a
short. The older HLG-xxxH-B (non-C, 1–10 V input) units do not dim to off and sit at ~10 %
at 0 V; for those, or to kill the ~0.5 W standby draw, use the optional relay output
(Settings → Relay) to cut mains.

### Datasheet figures for the drivers this project was built around

| Driver | Type | Dimming input | Min. level | Dims to off | Notes |
|---|---|---|---|---|---|
| XLG-100-H-AB | constant power, 100 W | 0–10 V / 10 V PWM 100 Hz–3 kHz / 10–100 kΩ | ~8 % | yes | source current 100 µA |
| XLG-240-M-AB | constant power, 240 W | same | ~8 % | yes | **above 2 kHz PWM the output only starts at 10–15 % duty**, keep ≤ 2 kHz |
| HLG-320H-C1750-B | constant current 1750 mA, 91–183 V | same (0–10 V) | ~6 % | yes | newer "C" series, unlike HLG-xxxH-B |

Set each channel's **Min %** in Settings → Channels to the figure above (8 for the XLG
channels, 6 for the HLG-C channel). The firmware's 1 kHz default suits all three.

The dimming input is isolated from the LED output on the XLG/ELG "AB" types and on the
HLG "B" types (check the block diagram of your exact model). Tie the ESP32 ground to
**DIM-** only, never to the LED output -V.

## Level shifting 3.3 V PWM to the 10 V input

The ESP32 outputs 3.3 V, and the driver interprets 3.3 V as ~33 %. Three proven options:

### A. Open-collector / open-drain (simplest, 1 transistor per channel)

![Open-collector stage: the GPIO drives an NPN through a 1 kΩ base resistor with a 10 kΩ boot pull-up to 3.3 V; the collector goes to DIM+, the emitter to DIM- and ESP32 ground; inside the driver a 100 µA source pulls DIM+ to about 10 V when the transistor is off. Waveforms show the GPIO high 25 % of the time and DIM+ high 75 % with a slow rising edge.](images/open_collector.svg)

Pin order on the TO-92 package, flat face toward you, leads down, left to right:
**BC547 = C B E**, **2N7000 = S G D**. The PN2222A is E B C, the reverse of the BC547,
so it is not a drop-in swap.

The driver's own ~100 µA current source pulls DIM+ to ~10 V when the transistor is off and
the transistor shorts it to 0 V when on. The driver sees a 10 V PWM signal **inverted**
relative to the GPIO: GPIO high = 0 %. Tick **Invert** for the channel in
Settings → Channels so the firmware compensates. The `xiao-c3` build ticks it by default.

Because the pull-up is only 100 µA, the rising edge is slow (RC of the driver's input).
Keep the PWM frequency at **≤ 1 kHz** with this circuit. If several drivers share one
channel, the current adds up (100 µA × N), which is fine for the transistor.

**Boot state matters.** Until the firmware configures the pins (a few hundred ms after
power-up, longer after a crash) every GPIO floats. With an open-collector stage a floating
GPIO means the transistor is off and the driver runs at **100 %**. Add a **10 kΩ pull-up
from the base/gate to 3.3 V** so the transistor is on (driver at 0 %) whenever the GPIO is
not driven. The firmware also parks every unused channel pin at its "off" level.

### B. Open-collector with an external 12 V pull-up (clean edges, many drivers per channel)

Same as A, plus a **10 kΩ resistor from DIM+ to +12 V** (any 12 V supply whose ground is
tied to DIM-). Gives a crisp 0–12 V PWM; the drivers' dimming input is rated to accept
it. Still inverted → tick Invert.

### C. Optocoupler (galvanic isolation, e.g. long cable runs or multiple mains drivers)

![Optocoupler stage: the GPIO drives the PC817 LED through 330 Ω with a 1 kΩ boot pull-up to 3.3 V, the cathode returns to ESP32 ground; across the isolation barrier the phototransistor collector goes to DIM+ and the emitter to DIM-, with an optional 10 kΩ pull-up to an isolated 12 V supply. Waveforms, parts and the DIP-4 pinout are shown below the schematic.](images/optocoupler.svg)

The phototransistor replaces Q1 from option A, and the driver's own 100 µA source still
pulls DIM+ high. GPIO high lights the LED, which pulls DIM+ low, so this stage is also
**inverted**: tick Invert. ESP32 GND connects to the LED cathode only and must never be
joined to DIM-, otherwise the isolation is lost.

**Boot state.** R2 from the GPIO to 3.3 V keeps about 1.6 mA in the LED while the GPIO
floats, enough to hold DIM+ low against the driver's 100 µA, so the light stays off until
the firmware runs. If you fit the optional 12 V pull-up R3, it draws 1.2 mA, so drop R2 to
470 Ω to keep that margin.

**Speed.** A PC817 turns off slowly, in tens of µs with a 100 µA load. Keep PWM at
**≤ 500 Hz** without R3 and **≤ 1 kHz** with it.

Pinout of the PC817 DIP-4, top view: **1 anode, 2 cathode, 3 emitter, 4 collector**, with
pin 1 marked by a dot. LTV-817 and EL817 use the same pinout.

### Non-inverting alternative
A 74HCT125/74AHCT125 buffer at 5 V followed by a MOSFET with 12 V pull-up gives
non-inverted drive, but the firmware's Invert flag makes options A–C just as good.

## Default pin maps

| Target | PWM channels (GPIO) | 1-Wire | Button | Status LED |
|---|---|---|---|---|
| esp32dev (WROOM-32) | 25, 26, 27, 14, 32, 33, 13, 23 | 4 | 0 (BOOT) | 2 (on-board LED) |
| **xiao-c3** (Seeed XIAO ESP32-C3) | 3, 7, 10 (D1, D5, D10); 1 channel enabled by default | 21 (D6) | 9 (BOOT) | none; knob on D2/D3/D4 (GPIO 4/5/6), suggested relay pin D7 (GPIO 20) |
| esp32-c3-devkitm-1 | 3, 4, 5, 6, 7, 10 | 1 | 9 (BOOT) | on-board RGB LED (GPIO 8) |
| esp32-s3-devkitc-1 | 4, 5, 6, 7, 15, 16, 17, 18 | 8 | 0 (BOOT) | on-board RGB LED (GPIO 48 on v1.0; v1.1 moved it to GPIO 38, so the blink only works on v1.0) |

Pins are only defaults and can be changed from the web UI. Avoid GPIO 0, 2, 12, 15 on
the classic ESP32 for outputs (boot strapping pins) and GPIO 34–39 (input only). On the
C3 avoid GPIO 2, 8, 9 (strapping) and 18/19 (USB).

![Header pinouts of the XIAO ESP32-C3, ESP32-C3-DevKitM-1, ESP32-DevKitC V4 and ESP32-S3-DevKitC-1, each pin tagged with its firmware default: PWM channels, 1-Wire, button, LEDs, UART, and pins to avoid](images/pin_maps.svg)

Header order is taken from the Espressif user guides (DevKitC V4, C3-DevKitM-1,
S3-DevKitC-1 v1.1) and the standard XIAO footprint. Many "ESP32 dev board" clones use a
30-pin layout with a different order, so wire those by GPIO number.

### XIAO ESP32-C3 build (one board per driver)

With a board at each light bar, each XIAO runs one channel: GPIO 3 (**D1**) drives the
transistor stage, **D2/D3/D4** take the optional knob, **D6** (GPIO 21) takes the DS18B20,
and **D7** (GPIO 20) is free for a relay. Power it from the 5 V pad or USB-C. Attach the u.FL antenna; the board has no
PCB antenna. There is no user LED, so Wi-Fi state is only visible in the UI and serial
log; the BOOT button still gives the 5 s access-point and 15 s factory-reset gestures.

### Perfboard prototype (XIAO, one driver)

![Perfboard layout on 20 by 18 holes: XIAO ESP32-C3 on female headers at the top left, knob header J4 on the left edge, DS18B20 header J3, 5 V terminal J1 and driver terminal J2 along the bottom edge, with R1, R2, R3, Q1, C1 and one insulated wire W1; the solder side is drawn mirrored with every wire coloured by net, plus the parts list and build checks](images/perfboard.svg)

One controller per light bar on a 20 × 18 hole piece of 2.54 mm perfboard. It carries
the open-collector stage from option A, the DS18B20 pull-up, a knob header and a 5 V input.
Columns are lettered and rows numbered in the same way on both views, so a hole keeps its
name when you flip the board.

- Lay the wires with tinned copper wire or solder bridges, following the solder-side
  view. That view is mirrored left to right.
- Mount the XIAO on female headers. Two wires run underneath it, so it must not sit flat on
  the board.
- For a 2N7000 instead of the BC547, use the same holes with the flat face turned toward
  the top edge, and change R1 to 100 Ω.
- Power the board from J1 or from USB-C, never both at once.
- The knob header J4 has a + pin at 3.3 V for a KY-040 module, fed through the insulated
  wire W1 on the component side. A bare encoder leaves it free.
- There is no relay header. D7 is free if you want to wire a relay module by hand.

The layout comes from `docs/images/gen_perfboard.py`, which also checks the wiring against
the netlist before drawing. Edit the layout there and rerun it rather than editing the SVG.

## Temperature sensor

A **DS18B20** on the 1-Wire pin (4.7 kΩ pull-up to 3.3 V) enables heat-sink or canopy
thermal protection: gradual dimming between two thresholds and a latched shutdown. Any
external system can also post a temperature / humidity to `POST /api/sensors`.

![DS18B20 wiring: 3V3 to VDD, D6 (GPIO21) to DQ with a 4.7 kΩ pull-up to 3V3, GND to GND, over a 3-wire cable to the sensor on the LED bar heat sink; TO-92 pinout GND-DQ-VDD, waterproof probe wire colours, parts and settings](images/ds18b20.svg)

- Use powered mode with all three wires. The firmware does not support parasite power.
- Put the 4.7 kΩ pull-up at the controller end. Drop it to 2.2 kΩ for cables longer than
  about 5 m.
- With the flat face toward you and leads down, the TO-92 pins are **GND, DQ, VDD**.
  Swapping GND and VDD destroys the sensor. Probe wire colours vary by seller, so check
  them against that order before powering up.
- The firmware reads the first sensor on the bus every 10 s. The default thresholds of
  45 / 55 / 65 °C suit a sensor on the LED bar's heat sink.

## Knob (optional rotary encoder)

A rotary encoder with a push switch dims the light at the fixture without the web UI.

![Rotary encoder wiring: encoder A to D2 (GPIO4), B to D3 (GPIO5), common C to GND, push switch between D4 (GPIO6) and GND, internal pull-ups; EC11 pinout from below, KY-040 header labels, and the knob behaviour](images/knob.svg)

- **Turn:** switches to Manual, starting from the level the light is at right now, and
  steps it by 2 % per click, with no slew delay. Fast spins in one direction move up to 4
  times further per click. On boards
  with several channels they all move together and keep their ratio.
- **Press:** back to Auto, so the schedule takes over again.
- The web UI shows **MANUAL · KNOB** while the knob is in control. Thermal protection
  and the relay keep working.
- Optional: Settings → Knob can return to Auto by itself after a number of minutes.

| Encoder pin | XIAO pad | GPIO |
|---|---|---|
| A (often CLK) | D2 | 4 |
| B (often DT) | D3 | 5 |
| C, the middle encoder pin | GND | |
| push switch, one side | D4 | 6 |
| push switch, other side | GND | |

The firmware enables the internal pull-ups, so a bare encoder needs no resistors.

A **KY-040 module's + pin must go to 3V3**, never 5 V and never left open. The module has
10 kΩ pull-ups from CLK and DT to +. With + open, those two resistors join CLK and DT
together, so one contact closing drags the other signal low. The knob then skips, flickers
and steps the wrong way.

If the light dims when you turn clockwise, tick Reverse direction in Settings → Knob, or
swap A and B.

The firmware samples the encoder every 0.5 ms and accepts a level only after two equal
readings, so contact bounce is ignored. A click counts only when the encoder reaches its
rest position, which means a wobble around one detent never moves the light.

Suitable parts: Alps EC11 series or Bourns PEC11R series, **with switch** (5 pins), about
20 to 24 clicks per turn. Half-step encoders that produce two steps per click need
*Steps per click* set to 2. The knob is enabled by default only on the XIAO build; on the
other boards set its pins in Settings → Knob and reboot.

## Relay (optional)

Any spare GPIO can drive a relay module (or SSR) that switches the drivers' AC input. The
firmware turns it on when any channel is above 0 % and off after a configurable delay once
everything is at 0 %. Use an opto-isolated relay module; drive it through its IN pin.

## Power

Power the ESP32 from a separate 5 V supply (or a small buck converter from the 12 V
pull-up supply). Do **not** power it from the LED output.

## Button

- Hold BOOT for **5 s**: start the Wi-Fi access point (status LED blinks fast).
- Hold for **15 s**: factory reset (erase config, schedules, Wi-Fi credentials).
