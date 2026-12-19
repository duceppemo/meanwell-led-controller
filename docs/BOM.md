# Bill of materials

Parts for one controller as built on the [perfboard layout](HARDWARE.md#perfboard-prototype-xiao-one-driver)
(60 × 40 mm board in the printed enclosure), plus the optional knob, temperature sensor,
relay, optocoupler stage and touch panel. Quantities are per controller.

- **Digi-Key** numbers were checked against Digi-Key's own listings in December 2026.
  Stock, prices and lead times change, and a few parts were on backorder: check the cart.
- **Amazon** links are searches on amazon.ca, not particular listings: pick a seller with good
  reviews, and check values, pin order and dimensions against this list. Most of these
  come in assortments, which suits several controllers.
- Generic items (wire, solder, heat-shrink) are not listed.

## Controller on perfboard

| Ref | Qty | Part | Manufacturer, part number | Digi-Key | Amazon | Notes |
|---|---|---|---|---|---|---|
| U1 | 1 | XIAO ESP32-C3 | Seeed 113991054 | 1597-113991054-ND | [search](https://www.amazon.ca/s?k=Seeed+XIAO+ESP32C3) | includes the U.FL antenna; the 3-pack 102010572 does not |
| (U1 socket) | 2 | Female header, 1 × 7, 2.54 mm | Sullins PPPC071LFBN-RC | S7040-ND | [search](https://www.amazon.ca/s?k=2.54mm+female+header+strip) | the XIAO plugs in, so it can come out |
| Q1 | 1 | NPN transistor BC547B, TO-92 | onsemi BC547BTA | BC547BTACT-ND | [search](https://www.amazon.ca/s?k=BC547+transistor+TO-92) | flat face toward the **top** edge (E-B-C from left to right) |
| R1 | 1 | 1 kΩ, ¼ W, 5 % | Stackpole CF14JT1K00 | CF14JT1K00CT-ND | [search](https://www.amazon.ca/s?k=1%2F4W+resistor+assortment+kit) | base resistor |
| R2 | 1 | 10 kΩ, ¼ W, 5 % | Stackpole CF14JT10K0 | CF14JT10K0CT-ND | (same kit) | boot pull-up: light off while the board starts |
| R3, R4 | 2 | 4.7 kΩ, ¼ W, 5 % | Stackpole CF14JT4K70 | CF14JT4K70CT-ND | (same kit) | standing; extra SDA (R3) and SCL (R4) pull-ups for the SHT31-D's 1 m cable (R3 is the 1-Wire pull-up with a DS18B20) |
| R5 | 1 | 47 Ω, ½ W, 5 %, mini body (2.3 × 6.5 mm, the size of a ¼ W part) | Stackpole CFM12JT47R0 | S47HCT-ND | [search](https://www.amazon.ca/s?k=mini+1%2F2W+47+ohm+resistor) | standing; feeds the sensor's 3.3 V (J3 VIN), so a short in the plug or cable can't reset the XIAO. ½ W because a lasting short puts 0.23 W in it; a full-size ½ W part (3.2 mm or more across) is too fat for its spot |
| J2 | 1 | Screw terminal, 2 positions, 5.08 mm | Phoenix Contact 1729128 | 277-1247-ND | [search](https://www.amazon.ca/s?k=5.08mm+2+pin+PCB+screw+terminal+block) | at the back, three columns in from the right edge, for the RJ12 jack's wires: DIM− in the entry nearer the USB edge, DIM+ in the other |
| (jack) | 1 | RJ12 (6P6C) keystone jack, CAT3 | (generic) | | [NECABLES 5-pack](https://www.amazon.ca/dp/B0C3GCJGBY) | in the enclosure's 15 × 20 mm right-wall opening; pin 2 DIM+, pin 5 DIM− |
| J3 | 1 | Male header, cut 4 pins from a 40-pin strip | Sullins PRPC040SAAN-RC | S1011EC-40-ND | [search](https://www.amazon.ca/s?k=2.54mm+male+header+strip+breakaway) | sensor: wires to the TRRS jack (GND · SDA · VIN · SCL) |
| J4 | 1 | Straight male header, cut 5 pins from a 40-pin strip | Sullins PRPC040SAAN-RC | S1011EC-40-ND | [search](https://www.amazon.ca/s?k=2.54mm+male+header+strip) | knob; straight, since there is no room beside the board for a socket on a right-angle header |
| Board | 1 | Perfboard 60 × 40 mm, 20 × 14 holes, 2.54 mm, 4 mounting holes 56 × 36 mm apart | (generic "4 × 6 cm prototype PCB") | not stocked | [AUSTOR 36-piece kit, 5 sizes](https://www.amazon.ca/dp/B074X2GDH2) | the kit's 4 × 6 cm board; fits the enclosure's M2 bosses |
| PSU | 1 | 5.1 V 3 A USB-C supply, North American plug | Raspberry Pi SC0218 | 2648-SC0218-ND | [search](https://www.amazon.ca/s?k=Raspberry+Pi+USB-C+power+supply) | plugs into the XIAO's USB-C through the enclosure's back wall (the only power input); not normally stocked at Digi-Key |
| (cable) | 1 | Telephone cable, RJ11 6P4C plugs (pins 2–5 wired) | (generic) | | [6 ft, 3-pack](https://www.amazon.ca/dp/B0BG863P4N) | fits the RJ12 jack and carries pins 2 and 5; phone cables are often reversed end to end: check which far-end pin is DIM+ |

**Instead of the perfboard,** you can order the [controller PCB](../hardware/pcb/). It has
the same outline, the same holes and the same parts as above, but no wire W1. Upload
`hardware/pcb/fab/meanwell_led_controller_gerbers.zip` to a board maker such as JLCPCB or
PCBWay, with the standard 2-layer, 1.6 mm options.

The earlier, larger layout also had a 5 V screw terminal J1 with a protection diode D1,
and an optional 100 µF capacitor C1. The 60 × 40 mm layout leaves all three out: power
comes through the XIAO's USB-C, its only power input, and the XIAO has its own supply
capacitors.

### Transistor alternatives

Either replaces Q1 in the same holes, **flat face toward the bottom edge**, because their
pins run the other way round from the BC547's:

| Part | Manufacturer, part number | Digi-Key | Amazon | R1 |
|---|---|---|---|---|
| NPN 2N3904, TO-92 (E-B-C) | onsemi 2N3904BU | 2N3904FS-ND | [search](https://www.amazon.ca/s?k=2N3904+transistor) | 1 kΩ (as above) |
| N-MOSFET 2N7000, TO-92 (S-G-D) | onsemi 2N7000TA | 2N7000TACT-ND | [search](https://www.amazon.ca/s?k=2N7000+mosfet+TO-92) | 100 Ω: Stackpole CF14JT100R, CF14JT100RCT-ND |

The bipolar transistors are the sturdier choice: a 2N7000 is easily damaged by static or
soldering heat.

## Knob (optional)

The enclosure's front wall has a 7.3 mm hole for the encoder's M7 threaded bushing (printed
holes come out a little small; drill it to 7 mm or more if the bushing doesn't pass).

| Qty | Part | Manufacturer, part number | Digi-Key | Amazon | Notes |
|---|---|---|---|---|---|
| 1 | Rotary encoder with push switch, 24 detents, 6 mm shaft (bare part) | Bourns PEC11R-4220F-S0024 | PEC11R-4220F-S0024-ND | [search](https://www.amazon.ca/s?k=EC11+rotary+encoder+with+switch) | wired to J4; C and one switch pin to GND |
| or 1 | Encoder on a breakout board with a 5-pin header (CLK · DT · SW · + · GND) | KY-040 module (generic) | not stocked | [QWORK 5-pack with knob caps](https://www.amazon.ca/dp/B09R41C1HR) | plugs onto J4 with a 5-wire cable; its + pin **must** go to J4 +, the module's pull-ups need it |
| or 1 | Encoder module with switch, 3.3–5 V | DFRobot SEN0235 | SEN0235-ND | | 15 pulses per turn; check its pin order against J4 |
| 1 | Knob for a 6 mm D-shaft | (generic) | | [search](https://www.amazon.ca/s?k=6mm+D+shaft+knob) | |

## Temperature and humidity sensor

The SHT31-D hangs at canopy height from a 3.5 mm (1/8") jack on the enclosure, on about
1 m of cable, so its height can follow the plants. Use a **4-pole (TRRS)** jack and plug,
not a 3-pole stereo one: the SHT31-D needs all four contacts (GND, 3.3 V, SDA, SCL).
Wiring is in [HARDWARE.md](HARDWARE.md#sht31-d-temperature-and-humidity-i2c).

| Qty | Part | Manufacturer, part number | Digi-Key | Amazon | Notes |
|---|---|---|---|---|---|
| 1 | SHT31-D temperature and humidity breakout, I2C, with pull-ups | [Adafruit 2857](https://www.adafruit.com/product/2857) | [2857](https://www.digikey.ca/en/products/detail/adafruit-industries-llc/2857/5804106) | [search](https://www.amazon.ca/s?k=Adafruit+SHT31-D) | in a small printed housing; leave the sensor open to the air (vents or a mesh window), away from the lamp's direct light |
| 1 | 3.5 mm 4-pole (TRRS) panel-mount jack, solder eyelets, with nut | Tensility 54-00082 | [54-00082](https://www.digikey.ca/en/products/detail/tensility-international-corp/54-00082/7650217) | [search](https://www.amazon.ca/s?k=3.5mm+4+pole+TRRS+panel+mount+jack) | in the enclosure's 9.6 mm left-wall hole (v10, sized for the Tensility jack: M9 thread, panel 1.0–4.8 mm); Amazon's PJ-392 style jacks need a 6 mm hole instead (set `JACK = "PJ-392"` in `gen_enclosure.py` and print the cover again); wired to J3 |
| 1 | 3.5 mm 4-pole (TRRS) male-to-male cable, 1 m, cut in two | (generic) | | [search](https://www.amazon.ca/s?k=3.5mm+TRRS+4+pole+male+to+male+cable+1m) | one half gives the plug and the cable in one; solder the sensor to the cut end. Check the listing says 4-pole: many aux cables are 3-pole |

No good 1-Wire humidity sensor is still made (the old ones paired a DS2438 with an analog
Honeywell HIH sensor and are discontinued), hence I2C. A 3.5 mm plug briefly touches the
wrong contacts while it slides in; R5 limits the current, so the controller should keep
running, but plug or unplug the sensor with the USB power off when you can.
R5 also survives a lasting short in the cable (about 70 mA, 0.23 W in a ½ W part).

### DS18B20 instead (temperature only)

| Qty | Part | Manufacturer, part number | Digi-Key | Amazon | Notes |
|---|---|---|---|---|---|
| 1 | Waterproof DS18B20 probe, stainless tube, 91 cm PVC cable | Adafruit 381 | 1528-1592-ND | [search](https://www.amazon.ca/s?k=DS18B20+waterproof+probe) | keep the cable under 100 °C; comes with a 4.7 kΩ resistor |
| or 1 | DS18B20 sensor, TO-92 | Analog Devices / Maxim DS18B20+ | DS18B20+-ND | | bare part, to mount on the heat sink yourself |

On the XIAO it goes on J3 (GND, SDA = DQ, VIN = VDD) with R3 as its pull-up, after setting
the I2C pins to -1 and the 1-Wire pin to 21 in Settings → Sensors.

## Enclosure hardware

For the printed enclosure, v10 (base 76 × 64 × 8 mm, cover 76 × 64 × 34 mm).

| Qty | Part | Digi-Key | Amazon | Notes |
|---|---|---|---|---|
| 4 | M3 brass heat-set insert, 4.6 mm OD × 5.7 mm long | Adafruit 4255 (M3 × 4 mm, pack of 50) | [AIEX 100-pack, M3 × 4.6 × 5.7](https://www.amazon.ca/dp/B09TNK8GD6) | in the cover's four corner holes, which are 4.6 mm for this insert; with the shorter Adafruit one, check the hole first |
| 4 | M3 × 6 mm button-head socket screw | not stocked | [M3 kit](https://www.amazon.ca/dp/B0GHVDC8GD/) (below) | from under the base into the inserts; the heads sit in the 6 mm counterbores |
| 4 | M2 × 4 mm button-head socket screw | not stocked | [M2 kit](https://www.amazon.ca/dp/B0B291LTSN/) (below) | hold the board on the base's bosses (1.8 mm pilot holes: they cut their own thread) |
| 4 | Neodymium disc magnet, 6 mm × 3 mm | | [search](https://www.amazon.ca/s?k=6mm+x+3mm+neodymium+disc+magnets) | in the four 6.2 mm recesses under the base, to stick the enclosure to a metal surface; a drop of glue holds them |

The [SHT31-D sensor housing](../hardware/sensor-housing/) (29.8 × 30.1 × 11 mm) needs
4 × M2 × 8 mm button-head screws, from the same M2 kit, which hold both the board and the
cover, plus one 2.5 mm zip tie for the cable.

**Screws:** buy two button-head assortments, which cover many enclosures and give spare
lengths if a boss or insert comes out deeper than planned:

- M3: the [Fgruh 1255-piece kit](https://www.amazon.ca/dp/B0GHVDC8GD/) (used for the
  prototype).
- M2: a separate kit such as this [1021-piece stainless assortment](https://www.amazon.ca/dp/B0B291LTSN/)
  (used for the prototype).

Digi-Key stocks neither size in a button head.


## Three-driver controller

For the [three-channel board](../hardware/pcb-3ch/) in the
[three-driver enclosure](../hardware/enclosure-3ch/) (100 × 80 mm). It is not fabricated or tested
yet. Use the list for the [one-driver controller](#controller-on-perfboard), without the perfboard,
and change these quantities:

| Ref | Qty | Part | Notes |
|---|---|---|---|
| Q1, Q2, Q3 | 3 | BC547B | one per channel |
| R1, R6, R8 | 3 | 1 kΩ, ¼ W | standing |
| R2, R7, R9 | 3 | 10 kΩ, ¼ W | standing |
| J2 | 1 | Screw terminal, 6 positions, 5.08 mm: Phoenix Contact 1729160 (MKDSN 1,5/6-5,08) | replaces the 2-way one |
| (jack) | 3 | RJ12 (6P6C) keystone jack, CAT3 | body up to 20 mm wide |
| (cable) | 3 | Telephone cable, RJ11 6P4C plugs (pins 2–5 wired) | check the polarity of each one |
| Board | 1 | the [three-channel PCB](../hardware/pcb-3ch/) | upload `hardware/pcb-3ch/fab/meanwell_led_controller_3ch_gerbers.zip` |
| (knob cable) | 1 | 5-way socket cable, 10 cm or more | the knob is farther from J4 |

The [enclosure hardware](#enclosure-hardware) is the same.

## Parts used for the prototype

The Amazon.ca listings bought for the first build, besides the screw kits above:

- [AUSTOR double-sided prototype PCB kit, 36 pcs in 5 sizes](https://www.amazon.ca/dp/B074X2GDH2) (the 4 × 6 cm board)
- [AIEX M3 × 4.6 × 5.7 mm brass heat-set inserts, 100 pcs](https://www.amazon.ca/dp/B09TNK8GD6)
- [QWORK KY-040 rotary encoder modules with knob caps, 5 pcs](https://www.amazon.ca/dp/B09R41C1HR)
- [Telephone cable with RJ11 6P4C plugs, 6 ft, 3 pcs](https://www.amazon.ca/dp/B0BG863P4N)
- [NECABLES CAT3 telephone keystone jacks, 5 pcs](https://www.amazon.ca/dp/B0C3GCJGBY)

## Relay (optional)

Only for older HLG-B drivers that do not dim to off, or to cut the drivers' standby power.
It switches mains: follow local wiring rules.

| Qty | Part | Manufacturer, part number | Digi-Key | Amazon | Notes |
|---|---|---|---|---|---|
| 1 | Solid-state relay, 3–32 V DC input, 24–280 V AC 25 A, zero-cross, panel mount | Sensata-Crydom D2425 | CC1006-ND | [search](https://www.amazon.ca/s?k=Crydom+D2425) | input straight from the relay GPIO and GND; normally open, so a controller without power leaves the light off. Not D2425-B, which is normally closed. |

## Optocoupler stage (alternative to Q1)

Only for option C in [HARDWARE.md](HARDWARE.md#c-optocoupler-galvanic-isolation-eg-long-cable-runs-or-multiple-mains-drivers),
which isolates the controller from the drivers.

| Qty | Part | Manufacturer, part number | Digi-Key | Amazon | Notes |
|---|---|---|---|---|---|
| 1 | Optocoupler, rank C (CTR 200–400 %), DIP-4 | Lite-On LTV-817-C | LTV-817-C-ND | [search](https://www.amazon.ca/s?k=PC817+optocoupler+DIP-4) | rank B or better is needed for the boot margin; Amazon assortments often do not state the rank |

Its 330 Ω and 1 kΩ (or 470 Ω) resistors come from the same Stackpole CF14 series
(CF14JT330R, CF14JT1K00, CF14JT470R). Only the 1 kΩ number was checked here.

## Touch panel (optional)

| Qty | Part | Digi-Key | Amazon | Notes |
|---|---|---|---|---|
| 1 | ESP32-2432S028 "cheap yellow display", 2.8" | not stocked | [search](https://www.amazon.ca/s?k=ESP32-2432S028) | Either screen version works (ST7789 or ILI9341), with panel firmware 0.3.7 or later. See [DISPLAY.md](DISPLAY.md). |
| 1 | 5.1 V USB-C supply | Raspberry Pi SC0218, 2648-SC0218-ND | [search](https://www.amazon.ca/s?k=5V+USB-C+power+supply) | or any USB supply; the panel draws well under 1 A |
