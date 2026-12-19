# Controller PCB

A KiCad 10 project for the one-channel controller: a XIAO ESP32-C3 driving one Mean Well
driver through the open-collector stage. It replaces the
[60 × 40 mm perfboard](../../docs/HARDWARE.md#perfboard-prototype-xiao-one-driver) with the
same circuit and the same outline. It has the same four M2 holes, 56 × 36 mm apart, and every
part sits in the hole the perfboard layout gives it. On both boards, J2 is set three columns
in from the right edge, so the wire ends go into it without hitting the enclosure wall. It fits
[printed enclosure v10](../enclosure/), whose USB opening is placed for the XIAO on 8.5 mm
sockets, as here (v9's opening was 8.5 mm lower, for a XIAO soldered to the board). All the
parts are through-hole, for hand-soldering.

For three drivers on one controller, there is a separate [three-channel board](../pcb-3ch/).

![The assembled board in 3D: XIAO sockets at the top left, knob header J4 at the left edge, R1 and R2 lying, R3 to R5 standing, Q1, terminal J2 at the top right, set back from the edge, and sensor header J3 at the bottom](render_3d.png)

| File | What it is |
|---|---|
| `meanwell_led_controller.kicad_pro` | the project: open it in KiCad 10 |
| `meanwell_led_controller.kicad_sch` | schematic ([PDF](meanwell_led_controller_schematic.pdf)) |
| `meanwell_led_controller.kicad_pcb` | board: 60 × 40 mm, 2 layers, ground pour on both sides |
| `meanwell_led_controller.kicad_sym`, `.pretty/` | project library: the XIAO symbol and its socketed footprint, and two modified KiCad resistor footprints (horizontal and standing) |
| `fab/meanwell_led_controller_gerbers.zip` | Gerbers and drill files, ready to upload to a board maker |
| `meanwell_led_controller.step` | 3D model of the assembled board, for Fusion 360 or any CAD program (the XIAO itself has no model) |
| `render_top.png`, `render_bottom.png`, `render_3d.png` | renders |
| `gen_pcb.py` | the script that generates all of the above |

## Ordering the board

Upload `fab/meanwell_led_controller_gerbers.zip` to JLCPCB, PCBWay or a similar maker. The
standard options are fine:

- 2 layers, FR-4, 1.6 mm, 1 oz copper, any solder mask colour, HASL (lead-free) or ENIG
- 60 × 40 mm. Tracks are 0.3 mm or wider, with 0.2 mm clearance or more; the ground pour
  keeps 0.5 mm from pads, the board edge and the screw heads.
- Silkscreen text is 1.0 mm high with 0.15 mm strokes.
- Drills: 38 plated holes of 0.8, 1.0 and 1.3 mm, and 4 unplated 2.2 mm mounting holes

Makers usually sell five boards as their minimum order.

## Parts

The same parts as the perfboard build (see the [BOM](../../docs/BOM.md#controller-on-perfboard)),
except that the PCB replaces the perfboard and the insulated wire W1 is no longer needed.

| Ref | Part |
|---|---|
| U1 | XIAO ESP32-C3, on two 1 × 7 female headers (2.54 mm, 8.5 mm tall) |
| Q1 | BC547B, TO-92 |
| R1, R2 | 1 kΩ, 10 kΩ, ¼ W, lying flat |
| R3, R4, R5 | 4.7 kΩ ¼ W, 4.7 kΩ ¼ W, 47 Ω ½ W (a mini ½ W part, ¼ W size), standing on end: SDA and SCL pull-ups, and the sensor's 3.3 V feed |
| J2 | screw terminal, 2 positions, 5.08 mm (Phoenix 1729128, an MKDSN 1,5; the footprint's outline is the slightly deeper MKDS 1,5, with the same pins) |
| J3 | straight male header, 4 pins |
| J4 | straight male header, 5 pins |
| H1 to H4 | the enclosure's 4 × M2 × 4 mm screws |

## Assembly

1. Solder the resistors first. R1 is 1 kΩ and R2 is 10 kΩ, lying flat; the silkscreen gives
   each value (1k, 10k). R1 and R2 fit each other's holes, so check before soldering:
   swapped, they keep the light off. R3 and R4 (4.7 kΩ) and R5 (47 Ω) stand on end, with the
   body in the silkscreen circle and the other lead bent over its top; their values are listed
   on the silkscreen to their left. Keep them upright: they stand next to each other.
2. Fit Q1 as the silkscreen shows: flat face toward the USB edge, so the pins read E B C from
   left to right, as printed above them. The holes are 2.54 mm apart, so spread its legs slightly. A 2N3904 also fits,
   turned round with its flat face toward the bottom edge, because its pins run the other way.
3. Fit J3, then J4. J4 is a straight header: the knob cable's socket plugs on from above.
   There is no room beside the board for a socket on a right-angle header.
4. Fit J2 with its wire entries toward the right edge, where the silkscreen arrow points in.
   Turned round, it still fits the holes, but its entries would face the XIAO.
5. Solder the XIAO's two 1 × 7 male pin strips to it first, if it came without them. Then
   plug the two female headers onto its pins and solder them to the board with the XIAO in
   place, so they stay straight. The XIAO's USB-C goes to the top edge.
6. Wire the RJ12 jack to J2, the TRRS jack to J3 and the knob to J4, as for the perfboard.
   The silkscreen names each pin.

Differences from the perfboard:

- J4's pin numbers run from the bottom: pin 1 is GND and pin 5 is CLK. The order along the
  header is the same: CLK, DT, SW, + and GND from top to bottom.
- J2's pin 1 is DIM+ and pin 2 is DIM−. As on the perfboard, DIM− is the entry toward the
  USB edge and DIM+ the one below it.
- Ground pours on both sides join every GND pin, and Q1's emitter has its own track to J2.

## Checks

`gen_pcb.py` runs these checks every time it generates the files:

- **ERC:** no violations.
- **Netlist:** the parts list and placement in `gen_pcb.py` match the perfboard drawing's
  own (`docs/images/gen_perfboard.py`) hole for hole, and the schematic's netlist matches
  them pin for pin: 32 connected pins on 11 nets.
- **Placement:** every pad lands in its perfboard hole, within 0.001 mm.
- **DRC:** no violations, including the check that the board matches the schematic. It runs
  on the saved board, with the ground pour exactly as it goes into the Gerbers. The board also
  has no-parts zones where the RJ12 keystone and the probe's TRRS jack reach over it.

The exports go to `build/export/` first and are moved into place only when all of them
succeeded. If a check fails (ERC, DRC, the netlist or the hole check), an export fails or the
run is interrupted, the script exits with an error. `fab/`, the STEP model, the schematic PDF,
the renders and the KiCad project files all keep their last good version, so they still match
each other; the failing project is left in `build/failed/` to open in KiCad. The next
successful run removes it.

The enclosure's generator, [gen_enclosure.py](../enclosure/gen_enclosure.py), places this
board's STEP model on the base's bosses and checks it against the enclosure and stand-ins for
the XIAO (11 mm up: 8.5 mm sockets plus its pins' 2.5 mm spacer) and a USB-C plug in it, the
cable sockets on J3 and J4, the TRRS jack, the RJ12 keystone and the knob's breakout. Nothing collides; the nearest
board part is 1.1 mm from the enclosure. There is 14.9 mm between J2's wire entries and the
right wall.

The board has not been fabricated or tested yet.

## Changing it

The layout lives in `gen_pcb.py`: the netlist, the placement, which is in perfboard hole
coordinates, and the tracks. Edit it there and run it with KiCad's own Python:

```
"C:/Program Files/KiCad/10.0/bin/python.exe" gen_pcb.py
```

It rewrites the project, runs the checks and exports the fab files, the STEP model and the
renders. With `--three-channels` it makes the [three-channel board](../pcb-3ch/) in its own folder
instead, and leaves these files alone. Two runs of an unchanged script give identical KiCad files, once the project file
and the `.pretty` folder exist (a first run in an empty folder orders the board differently).
The STEP model, the PDF, the Gerber zip and the renders change on every run. If you would rather edit
in KiCad by hand, stop using the script for that change: running it again would overwrite
your edits.
