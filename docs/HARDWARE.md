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
| XLG-100-H-AB | constant power, 100 W | 0–10 V / 10 V PWM 100 Hz–3 kHz / 10–100 kΩ | ~8 % | yes | source current 100 µA; as for all XLG, keep PWM ≤ 2 kHz |
| XLG-240-M-AB | constant power, 240 W | same | ~8 % | yes | **above 2 kHz PWM the output only starts at 10–15 % duty**, keep ≤ 2 kHz |
| HLG-320H-C1750-B | constant current 1750 mA, 91–183 V | same (0–10 V) | ~6 % | yes | newer "C" series, unlike HLG-xxxH-B |

Set each channel's **Min %** in Settings → Channels to the figure above (8 for the XLG
channels, 6 for the HLG-C channel). The firmware's 1 kHz default suits all three drivers
with option A or B below; option C without its pull-up needs 500 Hz or less.

These figures are from the Mean Well datasheets as summarised for this project. Check the
current datasheet of your exact model before relying on the minimum level or on dimming
to off.

The dimming input is isolated from the LED output on the XLG/ELG "AB" types and on the
HLG "B" types (check the block diagram of your exact model). Tie the ESP32 ground to
**DIM-** only, never to the LED output -V.

## Level shifting 3.3 V PWM to the 10 V input

The ESP32 outputs 3.3 V, and the driver interprets 3.3 V as ~33 %. Three common options (only A has been
built for this project so far):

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
channel, the current adds up (100 µA × N), which is fine for the transistor. To dim up to three
drivers separately from one XIAO, use a stage for each: that is what the
[three-channel board](../hardware/pcb-3ch/) has.

**Boot state matters.** Until the firmware configures the pins (a few hundred ms after
power-up, longer after a crash) the GPIOs are not driven; at most a weak internal pull is
active. With an open-collector stage an undriven GPIO means the transistor is off and the
driver runs at **100 %**. Add a **10 kΩ pull-up from the base/gate to 3.3 V** so the
transistor is on (driver at 0 %) whenever the GPIO is not driven. The firmware also parks
every unused channel pin at its "off" level.

The BC547 is the safer part at 3.3 V. A 2N7000's gate threshold can be as high as 3 V,
which is enough for one driver's 100 µA but leaves little margin with option B.

> **If the controller loses power, the light goes to full.** The boot pull-up takes its
> current from the controller's 3.3 V. Without it (5 V supply failed, USB unplugged,
> XIAO pulled from its socket) the transistor turns off and the driver's own source pulls
> DIM+ up to 100 %. A cut DIM cable does the same, and in all these cases thermal
> protection is gone too. Where that matters, feed the controller from the same switched
> mains as the driver, or fit the relay with a contact that is **open when its coil has no
> power**, so a dead controller also cuts mains to the driver. Option C behaves the same.

### B. Open-collector with an external pull-up (clean edges, many drivers per channel)

Same as A, plus a **10 kΩ resistor from DIM+ to a +10 V supply** whose ground is tied to
DIM-. Gives a crisp 0–10 V PWM. Mean Well specifies a 10 V PWM amplitude; use 12 V only if
your driver's datasheet lists it as allowed on DIM+. Still inverted → tick Invert.

### C. Optocoupler (galvanic isolation, e.g. long cable runs or multiple mains drivers)

![Optocoupler stage: the GPIO drives the PC817 LED through 330 Ω with a 1 kΩ boot pull-up to 3.3 V, the cathode returns to ESP32 ground; across the isolation barrier the phototransistor collector goes to DIM+ and the emitter to DIM-, with an optional 10 kΩ pull-up to an isolated 10 V supply. Waveforms, parts and the DIP-4 pinout are shown below the schematic.](images/optocoupler.svg)

The phototransistor replaces Q1 from option A, and the driver's own 100 µA source still
pulls DIM+ high. GPIO high lights the LED, which pulls DIM+ low, so this stage is also
**inverted**: tick Invert. ESP32 GND connects to the LED cathode only and must never be
joined to DIM-, otherwise the isolation is lost.

**Boot state.** R2 from the GPIO to 3.3 V keeps about 1.6 mA in the LED while the GPIO
floats, enough to hold DIM+ low against the driver's 100 µA, so the light stays off until
the firmware runs. If you fit the optional 10 V pull-up R3 (12 V only if your driver's datasheet
allows it on DIM+, as for option B), it draws 1 mA (1.2 mA at 12 V), so drop R2 to
470 Ω and use a PC817 of rank B or better (CTR ≥ 130 %): an unranked part can have half
that, which is not enough to hold DIM+ low at boot. A larger R3 (22–47 kΩ) also helps.

**Speed.** A PC817 turns off slowly, in tens of µs with a 100 µA load. Keep PWM at
**≤ 500 Hz** without R3 and **≤ 1 kHz** with it.

Pinout of the PC817 DIP-4, top view: **1 anode, 2 cathode, 3 emitter, 4 collector**, with
pin 1 marked by a dot. LTV-817 and EL817 use the same pinout.

### Non-inverting alternative
A low-side transistor or MOSFET always inverts. For a non-inverted signal put an inverting
gate in front of it, for example a 74HCT14 at 5 V. The firmware's Invert flag makes this
unnecessary: options A–C work just as well with Invert ticked.

## Default pin maps

| Target | PWM channels (GPIO) | Sensor | Button | Status LED |
|---|---|---|---|---|
| esp32dev (WROOM-32) | 25, 26, 27, 22, 32, 33, 13, 23 | 1-Wire 4 | 0 (BOOT) | 2 (on-board LED) |
| **xiao-c3** (Seeed XIAO ESP32-C3) | 3, 7, 10 (D1, D5, D10); 1 channel enabled by default | SHT31-D I2C: SDA 21 (D6), SCL 20 (D7); no 1-Wire | 9 (BOOT) | none; knob on D2/D3/D4 (GPIO 4/5/6); with one channel, D5 (GPIO 7) is free for a relay |
| **xiao-s3** (Seeed XIAO ESP32-S3) | 2, 6, 9 (D1, D5, D10); 1 channel enabled by default | SHT31-D I2C: SDA 43 (D6), SCL 44 (D7); no 1-Wire | 0 (BOOT, on the board) | orange user LED (GPIO 21, lit when low); knob on D2/D3/D4 (GPIO 3/4/5). Same D-pins as the xiao-c3, so it drops into the same board |
| esp32-c3-devkitm-1 | 3, 4, 5, 6, 7, 10 | 1-Wire 1 | 9 (BOOT) | on-board RGB LED (GPIO 8) |
| esp32-s3-devkitc-1 | 4, 5, 6, 7, 15, 16, 17, 18 | 1-Wire 8 | 0 (BOOT) | on-board RGB LED (GPIO 48 on v1.0; v1.1 moved it to GPIO 38, so the blink only works on v1.0) |

Pins are only defaults and can be changed from the web UI. The SHT31-D's I2C pins are off
by default except on the XIAO; set them in Settings → Sensors on the other boards. Avoid GPIO 0, 2, 12, 15 on
the classic ESP32 for outputs (boot strapping pins), GPIO 14 (pulses during boot) and
GPIO 34–39 (input only). On the C3 avoid GPIO 2, 8, 9 (strapping) and 18/19 (USB).
On the S3 avoid GPIO 0, 45, 46 (strapping) and 19/20 (USB); GPIO 3 (the XIAO's D2) is a
strapping pin too, but only matters when a JTAG eFuse is burned, so the knob can use it.

The firmware refuses pins the chip cannot use for the job: the SPI flash pins (6–11 on the
classic ESP32, 12–17 on the C3, 26–37 on the S3), the USB pins, and input-only pins for
outputs. A refused pin keeps its previous value, which also protects a board from a backup
made on a different board type.

![Header pinouts of the XIAO ESP32-C3, XIAO ESP32-S3, ESP32-C3-DevKitM-1, ESP32-DevKitC V4 and ESP32-S3-DevKitC-1, each pin tagged with its firmware default: PWM channels, sensor (1-Wire or I2C), button, LEDs, UART, and pins to avoid](images/pin_maps.svg)

Header order is taken from the Espressif user guides (DevKitC V4, C3-DevKitM-1,
S3-DevKitC-1 v1.1) and the standard XIAO footprint. Many "ESP32 dev board" clones use a
30-pin layout with a different order, so wire those by GPIO number.

### XIAO ESP32-C3 build (one board per driver)

With a board at each light bar, each XIAO runs one channel: GPIO 3 (**D1**) drives the
transistor stage, **D2/D3/D4** take the optional knob, and **D6 / D7** (GPIO 21 / 20) are
the SHT31-D's SDA / SCL. With one channel, **D5** (GPIO 7) is free for a relay. Power it from
USB-C (the perfboard build) or the 5 V pad, not both at once unless a diode is in series
with the 5 V pad. Attach the u.FL antenna; the board has no PCB antenna.

D6 (GPIO 21) is also the chip's UART TX, so the ROM boot messages appear on SDA for a moment
at reset. The sensor ignores them, because SCL stays still. D7 (GPIO 20) is UART RX. There is no user LED, so Wi-Fi state is only visible in the UI and serial
log; the BOOT button still gives the 5 s access-point and 15 s factory-reset gestures.

### Perfboard prototype (XIAO, one driver)

![Perfboard layout on a 60 by 40 mm board with 20 by 14 holes and four M2 mounting holes: XIAO ESP32-C3 on female headers at the top left, straight knob header J4 on the left edge, SHT31-D sensor header J3 at the bottom edge, screw terminal J2 for the RJ12 jack's wires at the back, set in from the right edge, shaded zones where the RJ12 keystone jack and the TRRS probe jack reach over the board, with R1, R2, the standing resistors R3 to R5, Q1 and one insulated wire W1; the solder side is drawn mirrored with every wire coloured by net, plus the parts list and build checks](images/perfboard.svg)

One controller per light bar on a **60 × 40 mm perfboard** (20 × 14 holes, A–T and 1–14,
2.54 mm), the common "4 × 6 cm" prototype board with four mounting holes 56 × 36 mm apart.
It carries the open-collector stage from option A, the sensor header for the SHT31-D and a knob header,
and fits printed enclosure v10, which holds it with four M2 × 4 mm screws. Keep the dashed
circles round the mounting holes free of parts and wires.

The drawing shows the board with the XIAO's USB-C edge up, the way it sits in the
enclosure: its lettered edge goes toward the back wall, so the board is upside down
compared with its printing, and in the drawing the letters run T…A from left to right. The
column letters are the printed ones, so the XIAO goes in columns **L and R**, which lines
its USB-C up with the opening in the enclosure's back wall.

- **Power:** a 5 V USB supply (the BOM lists the Raspberry Pi one) plugs into the XIAO's
  USB-C through the back wall. The USB-C is the only power input: there is no screw
  terminal for power.
- **Driver:** the dimming pair leaves through an RJ12 (6P6C) keystone jack in the right
  wall, on its pins 2 and 5 (one pair): **pin 2 is DIM+** and **pin 5 is DIM−**. Those two
  wires go to the screw terminal J2 (DIM− in the entry nearer the back wall, DIM+ in the
  one in front of it). J2 sits at the back,
  three columns in from the right edge, so the wire ends go in without hitting the
  enclosure wall, clear of the keystone's body. At the driver end, wire the same pins.
  Telephone cables are often reversed end to end (pin 1 to pin 6, so 2 to 5), which swaps
  DIM+ and DIM−: before connecting the driver, check with a meter which pin at the far end
  is DIM+ (the collector of Q1) and which is DIM− (GND).
- **Keep-out zones:** the RJ12 keystone's body sits only about 2 mm above the board over
  the right-front corner, and the sensor probe's TRRS jack (left wall) reaches over the
  left-front corner. Both are shaded in the drawing: keep them free of anything taller than
  the wires. The knob's breakout board sits behind the front wall, in front of the board.

The enclosure itself is in [hardware/enclosure](../hardware/enclosure/).

Columns are lettered and rows numbered in the same way on both views, so a hole keeps its
name when you flip the board.

- Lay the wires with tinned copper wire or solder bridges, following the solder-side
  view. That view is mirrored left to right.
- Mount the XIAO on female headers so it can be unplugged for flashing or replacement.
- Q1 is a BC547 with its flat face toward the **top** edge. A 2N3904 or 2N7000 goes in the
  same holes with the flat face toward the **bottom** edge, because their pins run the
  other way; with a 2N7000, R1 becomes 100 Ω.
- The earlier, larger layout had an optional 100 µF capacitor C1. This one leaves it out:
  the XIAO has its own supply capacitors.
- The knob header J4 has a + pin at 3.3 V for a KY-040 module, fed through the insulated
  wire W1 on the component side. A bare encoder leaves it free.
- J3 goes to the enclosure's 3.5 mm 4-pole (TRRS) jack, and the SHT31-D hangs from it on
  about 1 m of cable (see [Temperature and humidity sensor](#temperature-and-humidity-sensor)).
  R3 and R4 (4.7 kΩ) are extra pull-ups on SDA and SCL, for the 1 m cable; the breakout has
  its own 10 kΩ on both lines. R5 (47 Ω, ½ W) feeds the sensor's 3.3 V (J3 VIN), so a short in
  the plug or the cable can't pull the XIAO's 3.3 V down and reset it. R3 stays on the XIAO's
  own 3.3 V: at 47 Ω the sensor's supply is at most about 0.14 V lower, which its inputs take.
  If R5 is ever raised (100 Ω or more), move R3 to the sensor's 3.3 V too. R3 to R5 stand on end,
  with the body over the hole the drawing circles; 3.3 V and the sensor's 3.3 V are separate
  wires, so leave holes M10 and M11 unbridged.
- There is no relay header. With one channel, D5 is free if you want to wire a relay
  module by hand.

Part numbers for everything on the board, and for the optional knob, sensor and relay,
are in [BOM.md](BOM.md).

The layout comes from `docs/images/gen_perfboard.py`, which also checks the wiring against
the netlist before drawing. Edit the layout there and rerun it rather than editing the SVG.

A [printed circuit board](../hardware/pcb/) (KiCad project and Gerbers) carries the same
circuit, with every part in the same hole. It fits the same enclosure and needs no wiring
on the board.

## Temperature and humidity sensor

A local sensor enables thermal protection (gradual dimming between two thresholds and a
latched shutdown) and shows in the web UI and on the touch panel. Two kinds are supported,
and any external system can also post a temperature / humidity to `POST /api/sensors`. The
firmware uses the SHT31-D first, then a DS18B20, then a posted value.

### SHT31-D (temperature and humidity, I2C)

A Sensirion **SHT31-D** breakout (Adafruit 2857: ±2 % RH, ±0.3 °C, 10 kΩ pull-ups on board)
hung at canopy height. On the XIAO it uses SDA = **D6** (GPIO 21) and SCL = **D7**
(GPIO 20) by default; on other boards set the pins in Settings → Sensors.

It plugs into a 3.5 mm 4-pole (TRRS) jack on the enclosure, with about 1 m of 4-wire cable,
so its height can follow the plants:

| Plug contact | Signal | XIAO | Breakout pin |
|---|---|---|---|
| tip | SDA | D6 | SDA |
| ring 1 (next to the tip) | SCL | D7 | SCL |
| ring 2 | 3.3 V | 3V3, through R5 (47 Ω) | VIN |
| sleeve | GND | GND | GND |

- A 3.5 mm plug briefly touches the wrong contacts while it slides in. R5 limits the current
  when ring 2 (3.3 V) brushes the sleeve (GND) to about 70 mA, so the controller should keep
  running. A crushed cable that shorts for good puts 3.3² / 47 ≈ 0.23 W in R5 for as long as
  it lasts: that is why R5 is a ½ W part, which takes it continuously (a ¼ W one would run
  near its limit, hot, in a closed box). The sensor stops answering, so the firmware shows
  no reading. Still, plug it in with the USB
  power off when you can: that has not been tried on hardware yet.
- The firmware reads it every 10 s at 100 kHz. R3 and R4 in parallel with the breakout's
  10 kΩ give each line about 3.2 kΩ, which keeps the rising edges well within the I2C limit
  on 1 m of cable. It finds a sensor
  plugged in later by itself, and drops the reading after three failed reads in a row.
- In its housing, leave the sensor open to the air (vents or a mesh window) and out of the
  lamp's direct light, which would read high. The printable
  [sensor housing](../hardware/sensor-housing/) does both when it hangs plumb.
- At canopy height, thermal protection follows the air temperature, not the heat sink's:
  lower the thresholds in Effects → Thermal protection to suit your plants (the defaults of
  45 / 55 / 65 °C are meant for a heat sink).
- Its address is 0x44 (the breakout's default) or 0x45; both are found.

### DS18B20 (temperature only, 1-Wire)

A **DS18B20** on the 1-Wire pin (4.7 kΩ pull-up to 3.3 V), for example on the LED bar's
heat sink. It is off by default on the XIAO, where D6 is the SHT31-D's SDA: to use one there,
set the I2C pins to -1 and the 1-Wire pin to 21 (D6), and wire it to J3's GND, SDA and VIN
pins; R3 is its pull-up.

![DS18B20 wiring: 3V3 to VDD, D6 (GPIO21) to DQ with a 4.7 kΩ pull-up to 3V3, GND to GND, over a 3-wire cable to the sensor on the LED bar heat sink; TO-92 pinout GND-DQ-VDD, waterproof probe wire colours, parts and settings](images/ds18b20.svg)

- Use powered mode with all three wires. The firmware does not support parasite power.
- Put the 4.7 kΩ pull-up at the controller end. Drop it to 2.2 kΩ for cables longer than
  about 5 m.
- With the flat face toward you and leads down, the TO-92 pins are **GND, DQ, VDD**.
  Swapping GND and VDD destroys the sensor. Probe wire colours vary by seller, so check
  them against that order before powering up.
- The firmware reads the first sensor on the bus every 10 s. The default thresholds of
  45 / 55 / 65 °C suit a sensor on the LED bar's heat sink. A local sensor takes
  priority over a temperature posted to the API.
- If the reading is lost (unplugged sensor, bad read, posted value older than 10 min), the
  firmware holds the last thermal state: a shutdown stays latched and derating stays where
  it was, so a lost sensor never sends a hot fixture back to full power. It recovers with
  the next good reading.

## Knob (optional rotary encoder)

A rotary encoder with a push switch dims the light at the fixture without the web UI.

![Rotary encoder wiring: encoder A to D2 (GPIO4), B to D3 (GPIO5), common C to GND, push switch between D4 (GPIO6) and GND, internal pull-ups; EC11 pinout from below, KY-040 header labels, and the knob behaviour](images/knob.svg)

- **Turn:** switches to Manual, starting from the level the light is at right now, and
  steps it by 2 % per click, with no slew delay. Fast spins in one direction move up to 4
  times further per click. On boards
  with several channels they all move together and keep their ratio.
  A channel that is switched off stays off.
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
swap A and B. Datasheets differ on whether the A-C-B pin order is drawn from above or
below, so the direction may come out reversed; that is all a swap does.

**If the knob does nothing,** open the System page and watch the *Knob* row while you
turn it (or type `knob` in the serial monitor). It shows the live pin levels and counters
since boot:

| What you see | Cause |
|---|---|
| no raw changes when turning | no signal reaches D2 / D3: wiring, or the common pin is not on GND |
| edges, and *skipped* equal to edges, no clicks | A and B change together: they are shorted (solder bridge between D2 and D3), or a KY-040's + pin is open |
| edges but few clicks | wrong *Steps per click* for the part |
| clicks counted but the light does not follow | report it: that is a firmware fault |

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

- Pick a module that switches reliably from 3.3 V logic: a "high-level trigger" module
  rated for 3.3 V, or an SSR with a 3–32 V input. A common 5 V **low-level trigger**
  module powered from 5 V may never release, because a 3.3 V high still leaves about 1.7 V
  across its input LED.
- If your module turns on when IN is low, tick *Active low* in Settings → Relay.
- Wire the contact so that mains reaches the driver only while the relay is energised (the
  normally-open contact). Then a controller without power also leaves the light off; see
  the warning under option A.
- On the XIAO with one channel, D5 (GPIO 7) is free (D7 is the SHT31-D's SCL). It is not driven during reset, so add a
  10 kΩ pull-down (or pull-up for an active-low module) to keep the relay off while the
  board boots.

## Power

Power the ESP32 from a separate 5 V supply (or a small buck converter from the pull-up
supply of option B). Do **not** power it from the LED output. Feeding it from the same
switched mains as the drivers means a controller power failure also turns the light off.

## Button

- Hold BOOT for **5 s**: start the Wi-Fi access point (a status LED, if the board has one, blinks fast).
- Hold for **15 s**: factory reset (erase config, schedules, Wi-Fi credentials).
