# Enclosure

A 3D-printable two-part enclosure for one controller on the 60 × 40 mm board: the
[controller PCB](../pcb/) or the
[perfboard](../../docs/HARDWARE.md#perfboard-prototype-xiao-one-driver). Both put every part in
the same place, so both fit. For three drivers on one controller, there is a separate, larger
[three-driver enclosure](../enclosure-3ch/).

`gen_enclosure.py` generates version 10 from parameters at the top of the script. It is a
rebuild of the Fusion 360 design `led_controller_enclosure_v9.step`, which stays here for
reference, with the same walls, corners, screws, inserts, magnets and pry notch. It is 8 mm
deeper and its openings suit the board on sockets.

| Front and left wall: knob, sensor jack | Back and right wall: USB cable, RJ12 jack |
|---|---|
| ![The closed enclosure from the front left: the knob hole in the front wall, right of centre, the sensor jack's hole low in the front half of the left wall, and the pry notch at the bottom edge of that wall](render_front.png) | ![The closed enclosure from the back right: the USB opening in the back wall and the RJ12 keystone opening in the right wall](render_back.png) |

![The base without the cover, with the controller PCB on its four bosses: XIAO on its sockets at the back left with its USB-C toward the back wall, knob header J4 on the left edge, sensor header J3 at the front, screw terminal J2 at the back right. The strip of base in front of the board is where the knob's breakout sits](render_open.png)

| File | |
|---|---|
| `led_controller_enclosure_v10.step` | base and cover, for Fusion 360 or any CAD program |
| `led_controller_enclosure_v10_base.step`, `_cover.step` | each part on its own |
| `led_controller_enclosure_v10_base.stl`, `_cover.stl` | for slicing; the cover is turned top down, the way it prints |
| `led_controller_enclosure_v10_assembly.step` | base, cover and the PCB's 3D model in place |
| `gen_enclosure.py` | the generator, with a fit check |
| `render_front.png`, `render_back.png`, `render_open.png` | the renders above (the XIAO is a plain block: it has no 3D model) |
| `ky040_measure.svg` | how to measure the knob module's `KY_HEADER_X` (see [Fit check](#fit-check)) |
| `led_controller_enclosure_v9.step` | the previous version, for reference only: it fits neither board as documented now (its USB opening is for a XIAO soldered to the board, and the knob's breakout would sit over the board) |

| Part | Size | |
|---|---|---|
| `base` | 76 × 64 × 8 mm | four M2 bosses for the board, four M3 screw holes with counterbores underneath, four 6.2 mm recesses for magnets |
| `cover` | 76 × 64 × 34 mm | four M3 heat-set insert holes, openings for the USB cable, the RJ12 jack, the knob and the sensor jack |

Both parts have R4 outside corners and 0.5 mm chamfers on the outside edges: the cover's top,
the base's bottom, and the USB and knob openings. The RJ12 opening has square edges, so the
keystone jack snaps in, and so does the sensor jack's hole, so the jack's 11.5 mm flange has a
flat seat round it.

Heights below are from the inside floor (the top of the base inside the cover), which is 5 mm
above the base's underside and 2 mm above the cover's bottom edge.

## What goes where

| Item | Where | Hardware |
|---|---|---|
| Board | on the base's four bosses, 56 × 36 mm apart, with its USB edge 8 mm from the back wall's outside face (6 mm from its inside face) | 4 × M2 × 4 mm button-head screws (1.8 mm pilot holes) |
| Base to cover | corners, from below | 4 × M3 × 6 mm button-head screws into 4 × M3 heat-set inserts in the cover (holes sized for 4.6 mm OD × 5.7 mm inserts) |
| Magnets | the four recesses under the base | 4 × 6 × 3 mm neodymium discs, glued |
| USB cable | back wall, 14 × 8 mm opening, centred 18.4 mm up (13.8 mm above the board's top face) | the XIAO on 8.5 mm female sockets, in columns **L and R** of the perfboard (as printed) |
| RJ12 jack (DIM+ / DIM− to the driver) | right wall, 15 × 20 mm opening | 6P6C keystone jack; pin 2 (DIM+) and pin 5 (DIM−) go to the board's screw terminal J2 |
| Knob | front wall, 7.3 mm hole (M7 bushing; printed holes come out small), centred 17 mm up, **4.5 mm right of centre** | KY-040 breakout, held by the encoder's bushing and nut, with its header toward the left wall; a 5-way socket cable to J4 |
| Sensor jack | left wall, 9.6 mm hole, centred 11 mm up, 12.5 mm in front of the board's centre line | Tensility 54-00082 TRRS jack with its nut, wired to J3; for a PJ-392 style jack (6 mm hole) set `JACK = "PJ-392"` |

The knob sits off centre so the cable socket on the breakout's header, and the bend of its
wires, clear the front-left corner's screw boss. With the knob centred they would hit it.

The sensor jack goes in from outside, and a 4-way Dupont housing will not pass through its
M9 nut. So fit the jack in the cover first, then solder the J3 cable's wires to its tabs. There
are about 4 mm behind the tabs for the wires to bend away, before J3's cable socket.

Inside, the board needs two no-parts zones, which both the PCB and the perfboard layout have:

- the RJ12 keystone's body over the right-front corner, about 2 mm above the board;
- the sensor jack, which reaches 11 mm over the left-front corner, and its solder tabs and
  wires to 15 mm, about 2 mm above the board; the zones go to 15.5 mm.

The knob's breakout is behind the front wall, about 4 mm in front of the board's edge, so it
needs no zone. All the parts are in the [BOM](../../docs/BOM.md#enclosure-hardware).

## Fit check

`gen_enclosure.py` places the PCB's 3D model (`../pcb/meanwell_led_controller.step`) on the
bosses and checks it, and simple stand-ins, against both parts and each other. The
stand-ins are:

- the XIAO on its sockets, and a USB-C plug (12.35 × 6.5 mm, the largest the standard allows)
  in it, out through the back wall;
- the cable sockets on J3 and J4;
- the TRRS jack with its nut, washer, the wires behind its tabs, its thread through the wall
  and its flange outside, sized from the `JACKS` table for the jack in `JACK`;
- a 26 mm deep RJ12 keystone, with its face in the opening;
- the KY-040 with its bushing through the front wall and the cable socket on its header.

They are blocks sized from data sheets and photos, not exact models. The parts in a wall go
through it at their own size, so an opening too small or in the wrong place shows up as a
collision. With the current parameters nothing collides.

Treat the KY-040 as the least certain one. It is modelled from a photo: 31 × 19 mm, shaft 9 mm
from the end without the header, encoder body 6.5 mm deep. The one number that matters,
`KY_HEADER_X`, is measured: the distance from the shaft's axis to the outer face of the
plastic on its header (the face the pins come out of): 14 mm on our module. Vendors'
drawings disagree, so check yours. Up to about 19 mm fits; beyond that, raise `KNOB_X` by the
difference.

![KY_HEADER_X on a KY-040 module: seen from the knob side, the distance from the centre of the shaft to the face of the header's black plastic that the pins come out of, 14 mm on our module. Seen from the side, the cable socket pushed onto the pins stops against that face. To measure it, measure A with calipers from the round side of the shaft nearest the header to that face, then add 3 mm, half the 6 mm shaft](ky040_measure.svg)

## Changing it

Edit the parameters at the top of `gen_enclosure.py` and run it with Python and build123d
(made with build123d 0.14 on Python 3.12):

```sh
python -m pip install build123d
python gen_enclosure.py
```

It prints the fit check, then rewrites the STEP and STL files. It needs the PCB's STEP model
(run `../pcb/gen_pcb.py` first): without it, it writes nothing, unless you pass `--no-board`. If OpenSCAD is installed, it
also redraws the three renders. If anything collides, it writes nothing and exits with an
error. With `--three-channels` it makes the [three-driver enclosure](../enclosure-3ch/) in its own folder
instead, and leaves these files alone. An unchanged script gives identical files, except that the assembly's colour records
can come out in a different order, so git may show that file as changed after a run.

Coordinates are those of v9: origin at the centre of the board, x toward the RJ12 wall, y
toward the USB wall, z up from the inside floor. The board's top face is at z = 4.6 mm
(`BOARD_TOP`). The STL files sit on z = 0 for the slicer.
