# Bill of materials

Parts for one controller as built on the [perfboard layout](HARDWARE.md#perfboard-prototype-xiao-one-driver),
plus the optional knob, temperature sensor, relay, optocoupler stage and touch panel.
Quantities are per controller.

Digi-Key numbers were checked against Digi-Key's own listings in December 2026. Stock,
prices and lead times change, and a few of these parts were on backorder at the time:
check the cart before ordering. Generic items (wire, solder, enclosure) are not listed.

## Controller on perfboard

| Ref | Qty | Part | Manufacturer, part number | Digi-Key | Notes |
|---|---|---|---|---|---|
| U1 | 1 | XIAO ESP32-C3 | Seeed 113991054 | 1597-113991054-ND | includes the U.FL antenna; the 3-pack 102010572 does not |
| (U1 socket) | 2 | Female header, 1 × 7, 2.54 mm | Sullins PPPC071LFBN-RC | S7040-ND | the XIAO plugs in, so it can come out |
| Q1 | 1 | NPN transistor BC547B, TO-92 | onsemi BC547BTA | BC547BTACT-ND | flat face toward the bottom edge (C-B-E) |
| R1 | 1 | 1 kΩ, ¼ W, 5 % | Stackpole CF14JT1K00 | CF14JT1K00CT-ND | base resistor |
| R2 | 1 | 10 kΩ, ¼ W, 5 % | Stackpole CF14JT10K0 | CF14JT10K0CT-ND | boot pull-up: light off while the board starts |
| R3 | 1 | 4.7 kΩ, ¼ W, 5 % | Stackpole CF14JT4K70 | CF14JT4K70CT-ND | 1-Wire pull-up; only with the temperature sensor |
| C1 | 1 | 100 µF, 16 V, radial, 2.5 mm pitch | Panasonic ECA-1CM101I | 10-ECA-1CM101ICT-ND | optional; the "I" suffix is the 2.5 mm pitch (plain ECA-1CM101 is 2.0 mm) |
| D1 | 1 | Schottky diode 1N5819, 40 V 1 A | onsemi 1N5819RLG | 1N5819RLGOSCT-ND | band toward the top edge |
| J1, J2 | 2 | Screw terminal, 2 positions, 5.08 mm | Phoenix Contact 1729128 | 277-1247-ND | J1: 5 V in, J2: DIM+ / DIM− |
| J3 | 1 | Male header, cut 3 pins from a 40-pin strip | Sullins PRPC040SAAN-RC | S1011EC-40-ND | DS18B20; one strip covers many boards |
| J4 | 1 | Right-angle male header, cut 5 pins from a 40-pin strip | Sullins PRPC040SBAN-M71RC | S1111EC-40-ND | knob |
| PCB | 1 | Perfboard, plated holes, 2.54 mm, 2.0 × 2.8 in (51 × 71 mm) | SchmalzTech ST-PERF-MNT-2-2-FT | 3132-ST-PERF-MNT-2-2-FT-ND | 20 × 28 holes with mounting holes; the layout uses 20 × 18 |
| PSU | 1 | 5.1 V 3 A USB-C supply, North American plug | Raspberry Pi SC0218 | 2648-SC0218-ND | plugs straight into the XIAO's USB-C, so J1 can stay empty; not normally stocked, or use any 5 V ≥ 1 A supply on J1 |

### Transistor alternatives

Either replaces Q1 in the same holes, **turned around** (flat face toward the top edge),
because their pins run the other way:

| Part | Manufacturer, part number | Digi-Key | R1 |
|---|---|---|---|
| NPN 2N3904, TO-92 (E-B-C) | onsemi 2N3904BU | 2N3904FS-ND | 1 kΩ (as above) |
| N-MOSFET 2N7000, TO-92 (S-G-D) | onsemi 2N7000TA | 2N7000TACT-ND | 100 Ω: Stackpole CF14JT100R, CF14JT100RCT-ND |

The bipolar transistors are the sturdier choice: a 2N7000 is easily damaged by static or
soldering heat.

## Knob (optional)

| Qty | Part | Manufacturer, part number | Digi-Key | Notes |
|---|---|---|---|---|
| 1 | Rotary encoder with push switch, 24 detents, 6 mm shaft | Bourns PEC11R-4220F-S0024 | PEC11R-4220F-S0024-ND | wired to J4; add any knob for a 6 mm D-shaft |

A KY-040 encoder module (sold on Amazon, AliExpress and eBay, not at Digi-Key) works as
well; connect its + pin to 3.3 V.

## Temperature sensor (optional)

| Qty | Part | Manufacturer, part number | Digi-Key | Notes |
|---|---|---|---|---|
| 1 | Waterproof DS18B20 probe, stainless tube, 91 cm PVC cable | Adafruit 381 | 1528-1592-ND | keep the cable under 100 °C; comes with a 4.7 kΩ resistor |
| or 1 | DS18B20 sensor, TO-92 | Analog Devices / Maxim DS18B20+ | DS18B20+-ND | bare part, to mount on the heat sink yourself |

R3 on the board is the pull-up for either.

## Relay (optional)

Only for older HLG-B drivers that do not dim to off, or to cut the drivers' standby power.
It switches mains: follow local wiring rules.

| Qty | Part | Manufacturer, part number | Digi-Key | Notes |
|---|---|---|---|---|
| 1 | Solid-state relay, 3–32 V DC input, 24–280 V AC 25 A, zero-cross, panel mount | Sensata-Crydom D2425 | CC1006-ND | input straight from the relay GPIO and GND; normally open, so a controller without power leaves the light off. Not D2425-B, which is normally closed. |

## Optocoupler stage (alternative to Q1)

Only for option C in [HARDWARE.md](HARDWARE.md#c-optocoupler-galvanic-isolation-eg-long-cable-runs-or-multiple-mains-drivers),
which isolates the controller from the drivers.

| Qty | Part | Manufacturer, part number | Digi-Key | Notes |
|---|---|---|---|---|
| 1 | Optocoupler, rank C (CTR 200–400 %), DIP-4 | Lite-On LTV-817-C | LTV-817-C-ND | rank B or better is needed for the boot margin |

Its 330 Ω and 1 kΩ (or 470 Ω) resistors come from the same Stackpole CF14 series
(CF14JT330R, CF14JT1K00, CF14JT470R). Only the 1 kΩ number was checked here.

## Touch panel (optional)

| Qty | Part | Where | Notes |
|---|---|---|---|
| 1 | ESP32-2432S028 "cheap yellow display", 2.8" | Amazon, AliExpress, eBay, Elektor; not at Digi-Key | The project was built on the revision with one micro-USB and one USB-C port. See [DISPLAY.md](DISPLAY.md). |
| 1 | 5.1 V USB-C supply | Raspberry Pi SC0218, Digi-Key 2648-SC0218-ND | or any USB supply; the panel draws well under 1 A |
