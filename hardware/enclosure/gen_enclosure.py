"""Two-part printed enclosure (base and cover) for the controller PCB in hardware/pcb.

Parametric rebuild of the Fusion 360 design led_controller_enclosure_v9.step (kept in this
folder as the reference), with these changes:
  - 8 mm deeper (76 x 64 mm), all of it at the front: the KY-040 encoder breakout behind the
    front wall sits in front of the board instead of over it;
  - USB opening 8.5 mm higher, for the XIAO on 8.5 mm female sockets;
  - hole in the left wall for the sensor probe's TRRS jack (Tensility 54-00082);
  - knob hole moved KNOB_X to the right, so the cable socket on the module's header clears the
    front-left screw boss;
  - no lettering on the top and no logo on the left wall (v9's pry notch in the left wall stays).

Generates STEP (for Fusion 360 or any CAD program) and STL files next to this script, and
prints a fit check against the PCB's STEP model (hardware/pcb, made by gen_pcb.py) and stand-ins
for the parts mounted in the walls. Without the PCB model it stops, unless run with --no-board.
If OpenSCAD is installed, it also renders three views (render_*.png).
Needs build123d (made with 0.14):  python -m pip install build123d   then   python gen_enclosure.py

With --three-channels it makes the enclosure for the three-channel board (../pcb-3ch) instead, in
../enclosure-3ch: 100 x 80 mm, with three RJ12 jacks in the right wall, one per driver. The board
and everything measured from it stay put: the box grows to the right, so the jacks sit beside the
board, and to the front, so the three fit between the corner screws.

Coordinates, as in v9: origin at the centre of the board, x to the right (the RJ12 wall),
y to the back (the USB wall), z up from the base's floor (z = 0). Millimetres.
The board sits on the bosses (BOSS_TOP) with its top face at BOARD_TOP = 4.6.
"""
import copy
import math
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from build123d import (Align, Axis, Box, Circle, Compound, Cylinder, Plane, Pos, Rectangle, RectangleRounded, Rot,
                       chamfer, export_step, export_stl, extrude, fillet, import_step, offset)

HERE = Path(__file__).resolve().parent
THREE = "--three-channels" in sys.argv[1:]
if set(sys.argv[1:]) - {"--three-channels", "--no-board"}:   # a mistyped flag must not rebuild the other enclosure
    sys.exit("usage: gen_enclosure.py [--three-channels] [--no-board]")
OUT = HERE.parent / "enclosure-3ch" if THREE else HERE
NAME = "led_controller_enclosure_v10" + ("_3ch" if THREE else "")
PCB_STEP = (HERE.parent / "pcb-3ch" / "meanwell_led_controller_3ch.step" if THREE
            else HERE.parent / "pcb" / "meanwell_led_controller.step")
STAMP = "2026-12-15T00:00:00"     # fixed STEP timestamp, so an unchanged design gives unchanged files
MIN3 = (Align.CENTER, Align.CENTER, Align.MIN)

# --- outside -----------------------------------------------------------------------------------
LEFT_X = -38.0                    # outer face of the left (sensor jack) wall
WIDTH = 100.0 if THREE else 76.0  # x
RIGHT_X = LEFT_X + WIDTH          # outer face of the right (RJ12) wall
MID_X = (LEFT_X + RIGHT_X) / 2
BACK_Y = 28.0                     # outer face of the back (USB) wall
DEPTH = 80.0 if THREE else 64.0   # y; v9 was 56
FRONT_Y = BACK_Y - DEPTH          # outer face of the front (knob) wall
MID_Y = (BACK_Y + FRONT_Y) / 2
CORNER_R = 4.0                    # outside vertical corners
EDGE_C = 0.5                      # chamfer on the outside edges: top of the cover, bottom of the base, openings

# --- base: plate, floor island inside the cover, board bosses ----------------------------------
BASE_Z0, SPLIT_Z = -5.0, -2.0     # plate bottom, plate top = cover's bottom edge
FLOOR_Z = 0.0                     # top of the island that fits inside the cover
FIT = 0.25                        # island to the cover's inside walls
ISLAND_C = 0.5                    # lead-in chamfer on the island's top edge
ISLAND_R = 0.75                   # rounding where the island's edge meets a boss notch
BOARD_HOLES = [(x, y) for x in (-28.0, 28.0) for y in (-18.0, 18.0)]   # PCB's M2 holes, 56 x 36
BOSS_R, BOSS_TOP = 2.0, 3.0       # board underside at z 3
BOARD_TOP = BOSS_TOP + 1.6        # 1.6 mm board: top face at z 4.6
PCB_T = Pos(-130, 100, BOSS_TOP)  # board STEP: x = 100 + x_pcb, y = -(80 + y_pcb); here x = x_pcb - 30, y = 20 - y_pcb
BOSS_FLARE_R, BOSS_FLARE_H = 3.0, 1.0
PILOT_D = 1.8                     # M2 x 4 screws cut their own thread
MAGNET_D, MAGNET_TOP = 6.2, -1.8  # 6 x 3 mm magnets, glued into recesses under the base
MAGNET_DX, MAGNET_DY = (32.0, 20.0) if THREE else (20.0, 10.0)
MAGNETS = [(MID_X + x, MID_Y + y) for x in (-MAGNET_DX, MAGNET_DX) for y in (-MAGNET_DY, MAGNET_DY)]

# --- cover ------------------------------------------------------------------------------------
WALL = 2.0
TOP_Z = 32.0                      # outer top; the inside ceiling is at TOP_Z - WALL
CORNER_IN = 4.12                  # screw axis from the outside faces
SCREW_BOSS_R = 4.0                # column round each insert, merged with the walls
SCREW_BOSS_FILLET = 1.0
INSERT_D, INSERT_TOP = 4.6, 3.7   # M3 heat-set inserts, 4.6 OD x 5.7 mm
SCREW_CLEAR_D = 3.5               # above the insert (longer screws) and through the base
CBORE_D, CBORE_DEPTH = 6.0, 2.0   # under the base, for M3 x 6 button heads
INNER_C = 0.5                     # lead-in chamfer on the cover's inside bottom edge
PRY_W, PRY_H, PRY_D = 6.0, 2.0, 1.0   # notch at the bottom of the left wall, to lever the cover off

# --- openings ----------------------------------------------------------------------------------
USB_X, USB_W, USB_H, USB_R = -11.43, 14.0, 8.0, 1.0     # x: the XIAO's centre line
USB_Z = 18.4                      # centre, 0.2 above the receptacle's (sockets only ever sit higher);
                                  # v9 had 9.5 (XIAO soldered to the board)
RJ12_W, RJ12_Z0, RJ12_Z1 = 15.0, 6.5, 26.5                      # keystone cutouts, right wall
RJ12_PITCH = 21.0
RJ12_Y = [MID_Y + i * RJ12_PITCH for i in (1, 0, -1)] if THREE else [-11.5]    # their centres
# body allowed for behind the wall: width, length. Makers' sizes differ; the three-jack box takes larger ones
RJ12_BODY_W, RJ12_BODY_L = (20.0, 30.0) if THREE else (RJ12_W - 0.1, 26.0)
KNOB_X, KNOB_Z, KNOB_D = MID_X if THREE else 4.5, 17.0, 7.3     # front wall: M7 bushing; printed
                                                                # holes come out small, hence 7.3
JACK_Y, JACK_Z = -12.5, 11.0                                    # left wall: the probe's TRRS jack
# Panel-mount TRRS jacks this fits, mm. hole: wall cutout; thread_r: through the wall; body_r and
# body_l: behind the wall (with the nut and washer on it); tabs: solder tabs and wires behind that;
# washer_r / nut_r / nut_t; flange_r / flange_t: outside. Set JACK to the one you have.
JACKS = {
    # Tensility 54-00082 (Digi-Key): M9 thread, panel 1.0-4.8 mm; the datasheet allows a 9.2-10.5 cutout
    "Tensility 54-00082": dict(hole=9.6, thread_r=4.5, body_r=4.5, body_l=17.0, tabs=4.0,
                               washer_r=7.0, nut_r=6.35, nut_t=2.0, flange_r=5.75, flange_t=1.5),
    # PJ-392 style (Amazon and others): M6 x 0.5 thread, metal body; sizes vary by seller, check yours
    "PJ-392": dict(hole=6.0, thread_r=2.95, body_r=3.0, body_l=14.0, tabs=4.0,
                   washer_r=4.5, nut_r=4.6, nut_t=2.0, flange_r=4.0, flange_t=1.0),
}
JACK = "Tensility 54-00082"
JACK_D = JACKS[JACK]["hole"]
# KY-040: shaft axis to the outer face of the plastic on its right-angle header, on the module
# (vendors' drawings disagree: measure yours). Up to about 19 mm fits; beyond that, raise KNOB_X.
# Measured on our module: 14 mm.
KY_HEADER_X = 14.0

CORNERS = [(x, y) for x in (LEFT_X + CORNER_IN, RIGHT_X - CORNER_IN) for y in (BACK_Y - CORNER_IN, FRONT_Y + CORNER_IN)]
IN_X0, IN_X1 = LEFT_X + WALL, RIGHT_X - WALL
IN_Y0, IN_Y1 = FRONT_Y + WALL, BACK_Y - WALL


def plan(x0, x1, y0, y1):
    """Rectangle from x0 to x1 and y0 to y1, as a face in the XY plane."""
    return Pos((x0 + x1) / 2, (y0 + y1) / 2) * Rectangle(x1 - x0, y1 - y0)


def outer_block(z0, z1):
    b = Pos(MID_X, MID_Y, z0) * Box(WIDTH, DEPTH, z1 - z0, align=MIN3)
    return fillet(b.edges().filter_by(Axis.Z), CORNER_R)


def edges_at_z(shape, z):
    """Horizontal edges lying in the plane z."""
    return [e for e in shape.edges() if abs(e.bounding_box().min.Z - z) < 1e-4 and abs(e.bounding_box().max.Z - z) < 1e-4]


# ================================================================================ base
def make_base():
    plate = outer_block(BASE_Z0, SPLIT_Z)
    plate = chamfer(edges_at_z(plate, BASE_Z0), EDGE_C)

    island2d = plan(IN_X0 + FIT, IN_X1 - FIT, IN_Y0 + FIT, IN_Y1 - FIT)
    for c in CORNERS:
        island2d -= Pos(*c) * Circle(SCREW_BOSS_R + FIT)
    island2d = fillet(island2d.vertices(), ISLAND_R)
    island = Pos(0, 0, SPLIT_Z) * extrude(island2d, FLOOR_Z - SPLIT_Z)
    island = chamfer(edges_at_z(island, FLOOR_Z), ISLAND_C)
    base = plate + island

    for x, y in BOARD_HOLES:
        base += Pos(x, y, FLOOR_Z) * Cylinder(BOSS_R, BOSS_TOP - FLOOR_Z, align=MIN3)
        flare = Pos(x, y, FLOOR_Z) * extrude(Circle(BOSS_FLARE_R), BOSS_FLARE_H, taper=math.degrees(math.atan((BOSS_FLARE_R - BOSS_R) / BOSS_FLARE_H)))
        base += flare
        base -= Pos(x, y, SPLIT_Z) * Cylinder(PILOT_D / 2, BOSS_TOP - SPLIT_Z, align=MIN3)
    for x, y in CORNERS:
        base -= Pos(x, y, BASE_Z0) * Cylinder(CBORE_D / 2, CBORE_DEPTH, align=MIN3)
        base -= Pos(x, y, BASE_Z0) * Cylinder(SCREW_CLEAR_D / 2, SPLIT_Z - BASE_Z0, align=MIN3)
    for x, y in MAGNETS:
        base -= Pos(x, y, BASE_Z0) * Cylinder(MAGNET_D / 2, MAGNET_TOP - BASE_Z0, align=MIN3)
        base -= Pos(x, y, BASE_Z0) * extrude(Circle(MAGNET_D / 2 + EDGE_C), EDGE_C, taper=45)
    base.label = "base"
    return base


# ================================================================================ cover
def wall_hole(face, plane_pt, d=None, w=None, h=None, r=0.0, c=EDGE_C):
    """Cutter for an opening through one wall, with a 45-degree chamfer of c on the outside.
    face: 'L', 'R', 'F', 'B'. plane_pt: (u, z), u = position along the wall. Each plane's
    local y is world +z, so a profile keeps its way up."""
    u, z = plane_pt
    pl = {"L": Plane(origin=(LEFT_X, u, z), x_dir=(0, 1, 0), z_dir=(1, 0, 0)),
          "R": Plane(origin=(RIGHT_X, u, z), x_dir=(0, -1, 0), z_dir=(-1, 0, 0)),
          "F": Plane(origin=(u, FRONT_Y, z), x_dir=(-1, 0, 0), z_dir=(0, 1, 0)),
          "B": Plane(origin=(u, BACK_Y, z), x_dir=(1, 0, 0), z_dir=(0, -1, 0))}[face]
    prof = Circle(d / 2) if d else (RectangleRounded(w, h, r) if r else Rectangle(w, h))
    cut = extrude(pl * prof, WALL + 1, both=True)
    if c:
        big = Circle(d / 2 + c) if d else (RectangleRounded(w + 2 * c, h + 2 * c, r + c) if r else Rectangle(w + 2 * c, h + 2 * c))
        cut += extrude(pl * big, c, taper=45)
    return cut


def make_cover():
    cover = outer_block(SPLIT_Z, TOP_Z)
    cover = chamfer(edges_at_z(cover, TOP_Z), EDGE_C)

    cav2d = plan(IN_X0, IN_X1, IN_Y0, IN_Y1)
    for c in CORNERS:
        cav2d -= Pos(*c) * Circle(SCREW_BOSS_R)
    cav2d = fillet(cav2d.vertices(), SCREW_BOSS_FILLET)
    cavity = Pos(0, 0, SPLIT_Z) * extrude(cav2d, TOP_Z - WALL - SPLIT_Z)
    # lead-in chamfer on the inside bottom edge: a slightly larger copy of the cavity, tapered
    lead = Pos(0, 0, SPLIT_Z) * extrude(offset(cav2d, INNER_C), INNER_C, taper=45)
    cover -= cavity + lead

    for x, y in CORNERS:
        cover -= Pos(x, y, SPLIT_Z) * Cylinder(INSERT_D / 2, INSERT_TOP - SPLIT_Z, align=MIN3)
        cover -= Pos(x, y, SPLIT_Z) * extrude(Circle(INSERT_D / 2 + EDGE_C), EDGE_C, taper=45)
        cover -= Pos(x, y, INSERT_TOP) * Cylinder(SCREW_CLEAR_D / 2, TOP_Z - WALL - INSERT_TOP, align=MIN3)

    cover -= wall_hole("B", (USB_X, USB_Z), w=USB_W, h=USB_H, r=USB_R)
    for y in RJ12_Y:
        cover -= wall_hole("R", (y, (RJ12_Z0 + RJ12_Z1) / 2),
                           w=RJ12_W, h=RJ12_Z1 - RJ12_Z0, c=0)     # keystone snaps in: no chamfer
    cover -= wall_hole("F", (KNOB_X, KNOB_Z), d=KNOB_D)
    # no chamfer: the jack's 11.5 mm flange seats on the outside face round a 9.6 mm hole
    cover -= wall_hole("L", (JACK_Y, JACK_Z), d=JACK_D, c=0)
    cover -= Pos(LEFT_X, MID_Y, SPLIT_Z) * Box(2 * PRY_D, PRY_W, PRY_H, align=MIN3)

    cover.label = "cover"
    return cover


# ================================================================================ fit check
def standins():
    """Simplified solids for what sits inside, to check clearances (not exact models). The
    parts mounted in a wall go through it at their own size, so an opening that is too small
    or in the wrong place shows up as a collision with the cover."""
    s = {}
    # XIAO on 8.5 mm sockets plus its pins' 2.5 mm spacer
    s["XIAO module"] = Pos(-11.43, 6.35, BOARD_TOP + 11.0) * Box(17.8, 21.0, 4.3, align=MIN3)
    # USB-C plug in its receptacle (mouth at y 19.6, centre z BOARD_TOP + 13.6): overmould
    # 12.35 x 6.5 mm (the USB-C maximum), out through the back wall
    s["USB-C plug"] = Pos(-11.43, 19.6, BOARD_TOP + 13.6) * Box(12.35, BACK_Y + 15.0 - 19.6, 6.5,
                                                                  align=(Align.CENTER, Align.MIN, Align.CENTER))
    # knob cable's socket on J4 (straight header, column 0 rows 3..7) and room for the wires to bend
    s["J4 socket + cable"] = Pos(-24.13, 3.81, BOARD_TOP + 2.6) * Box(6.0, 12.8, 14.0 + 8.0, align=MIN3)
    # sensor cable's socket on J3 (columns 5..8, row 12)
    s["J3 socket + cable"] = Pos(-7.62, -13.97, BOARD_TOP + 2.6) * Box(10.2 + 2.6, 2.6, 14.0 + 6.0, align=MIN3)
    # TRRS jack (JACKS[JACK]): body inside the wall with the nut and lock washer on it, its solder
    # tabs and wires behind it (9 x 9 mm), the thread through the wall and the flange outside
    j = JACKS[JACK]
    ix, ox = IN_X0, LEFT_X
    jack = Pos(ix, JACK_Y, JACK_Z) * Rot(0, 90, 0) * Cylinder(j["body_r"], j["body_l"], align=MIN3)
    jack += Pos(ix, JACK_Y, JACK_Z) * Rot(0, 90, 0) * Cylinder(j["washer_r"], 0.6, align=MIN3)
    jack += Pos(ix + 0.6, JACK_Y, JACK_Z) * Rot(0, 90, 0) * Cylinder(j["nut_r"], j["nut_t"], align=MIN3)
    jack += Pos(ix + j["body_l"], JACK_Y, JACK_Z) * Box(j["tabs"], 9.0, 9.0,
                                                       align=(Align.MIN, Align.CENTER, Align.CENTER))
    jack += Pos(ox, JACK_Y, JACK_Z) * Rot(0, 90, 0) * Cylinder(j["thread_r"], WALL, align=MIN3)
    jack += Pos(ox, JACK_Y, JACK_Z) * Rot(0, -90, 0) * Cylinder(j["flange_r"], j["flange_t"], align=MIN3)
    s["TRRS jack"] = jack
    # RJ12 keystones: body behind the right wall, and its face in the opening (0.05 mm under the
    # opening each side)
    for i, y in enumerate(RJ12_Y, 1):
        rj = Pos(RIGHT_X, y, (RJ12_Z0 + RJ12_Z1) / 2) * Box(
            WALL, RJ12_W - 0.1, RJ12_Z1 - RJ12_Z0 - 0.1, align=(Align.MAX, Align.CENTER, Align.CENTER))
        rj += Pos(IN_X1, y, (RJ12_Z0 + RJ12_Z1) / 2) * Box(
            RJ12_BODY_L, RJ12_BODY_W, RJ12_Z1 - RJ12_Z0 - 0.1, align=(Align.MAX, Align.CENTER, Align.CENTER))
        s[f"RJ12 keystone {i}" if THREE else "RJ12 keystone"] = rj
    # KY-040: encoder body against the front wall, M7 bushing through it, module board behind
    # (31 x 19, shaft 9 mm from its right end), solder side, right-angle header on the left end
    # with a cable socket
    fy = FRONT_Y + WALL
    ky = Pos(KNOB_X, fy, KNOB_Z) * Box(12.5, 6.5, 13.5, align=(Align.CENTER, Align.MIN, Align.CENTER))
    ky += Pos(KNOB_X, FRONT_Y - 1.0, KNOB_Z) * Rot(-90, 0, 0) * Cylinder(6.9 / 2, WALL + 1.0, align=MIN3)
    ky += Pos(KNOB_X + 9.0, fy + 6.5, KNOB_Z) * Box(31.0, 1.6 + 2.0, 19.0, align=(Align.MAX, Align.MIN, Align.CENTER))
    ky += Pos(KNOB_X - KY_HEADER_X, fy + 6.5, KNOB_Z) * Box(14.0, 3.0, 12.8, align=(Align.MAX, Align.MAX, Align.CENTER))
    ky += Pos(KNOB_X - KY_HEADER_X - 14.0, fy + 6.5, KNOB_Z) * Box(3.0, 5.0, 12.8,
                                                                   align=(Align.MAX, Align.MAX, Align.CENTER))  # wire bend
    s["KY-040 + socket + bend"] = ky
    return s


def fit_check(base, cover, board=True):
    """Collisions between the enclosure, the PCB model and the stand-ins. A missing or empty PCB
    model counts as one, unless board is False (--no-board)."""
    parts = dict(standins())
    bad = 0
    pcb = import_step(PCB_STEP).children if board and PCB_STEP.exists() else []
    for i, c in enumerate(pcb):     # labels repeat: number them
        parts[f"PCB {i}: {c.label}"] = PCB_T * c
    if board and not pcb:
        bad += 1
        print(f"fit check: no PCB model at {PCB_STEP} (run hardware/pcb/gen_pcb.py{' --three-channels' if THREE else ''}, or pass --no-board)")
    shell = [("base", base), ("cover", cover)]
    print("fit check (clearance to the enclosure, mm):")
    for name, p in parts.items():
        for sn, sh in shell:
            r = p & sh
            if r and r.volume > 1e-3:
                bad += 1
                print(f"  COLLISION {name} with {sn}: {r.volume:.2f} mm3")
        d = min(p.distance_to(sh) for _, sh in shell)
        print(f"  {name:40s} {d:5.2f}")
    print("  (0.00 for the parts mounted in a wall: they go through it)")
    mated = {("J4 socket + cable", "PinHeader_1x05_P2.54mm_Vertical"),     # the pins go into the socket
             ("J3 socket + cable", "PinHeader_1x04_P2.54mm_Vertical")}

    def is_mated(a, b):
        return any((a == s and p in b) or (b == s and p in a) for s, p in mated)
    names = list(parts)
    for i, a in enumerate(names):
        for b in names[i + 1:]:
            if (a.startswith("PCB") and b.startswith("PCB")) or is_mated(a, b):
                continue
            r = parts[a] & parts[b]
            if r and r.volume > 1e-3:
                bad += 1
                print(f"  COLLISION {a} with {b}: {r.volume:.2f} mm3")
    print("collisions:", bad)
    return bad, parts


# ================================================================================ renders
OPENSCAD = shutil.which("openscad") or next((p for p in (r"C:/Program Files/OpenSCAD/openscad.exe",
                                                          "/Applications/OpenSCAD.app/Contents/MacOS/OpenSCAD")
                                             if Path(p).exists()), None)
PCB_COLOURS = [("PCB", "#1f7a3a"), ("TerminalBlock", "#2da44e"), ("R_Axial", "#e0c58f"), ("TO-92", "#24292f"),
               ("Pin", "#24292f")]


def render(base, cover, board=True):
    """Three PNG views through OpenSCAD: the closed enclosure from the front-left and from the
    back-right, and the base with the board on it, without the cover (for three channels,
    with the stand-ins for the jacks too)."""
    if not OPENSCAD:
        print("renders skipped: OpenSCAD not found")
        return
    with tempfile.TemporaryDirectory() as tmp:
        t = Path(tmp)
        export_stl(base, t / "base.stl")
        export_stl(cover, t / "cover.stl")
        parts = []
        if board:
            for i, c in enumerate(import_step(PCB_STEP).children):
                colour = next((col for key, col in PCB_COLOURS if key in (c.label or "")), "#57606a")
                export_stl(PCB_T * c, t / f"pcb{i}.stl")
                parts.append(f'color("{colour}") import("pcb{i}.stl");')
            # the XIAO (no 3D model): module and USB-C on its sockets
            export_stl(Pos(-11.43, 6.35, BOARD_TOP + 11.0) * Box(17.8, 21.0, 1.0, align=MIN3), t / "xiao.stl")
            export_stl(Pos(-11.43, 15.85, BOARD_TOP + 12.0) * Box(9.0, 7.5, 3.2, align=MIN3), t / "usbc.stl")
            parts += ['color("#24292f") import("xiao.stl");', 'color("#c9d1d9") import("usbc.stl");']
        if THREE:
            for i, p in enumerate(p for n, p in standins().items() if n.startswith("RJ12")):
                export_stl(p, t / f"jack{i}.stl")
                parts.append(f'color("#f0ede4") import("jack{i}.stl");')
        shell = 'color("#d0d7de") import("cover.stl"); color("#8c959f") import("base.stl");'
        opened = 'color("#8c959f") import("base.stl");' + "".join(parts)
        cx, cy = f"{MID_X:g}", f"{MID_Y:g}"
        far = 290 if THREE else 230
        views = {"render_front.png": (shell, f"{cx},{cy},12,62,0,325,{far}"),
                 "render_back.png": (shell, f"{cx},{cy},12,62,0,145,{far}"),
                 "render_open.png": (opened, f"{cx},{MID_Y - 2:g},4,48,0,335,{far - 30}")}
        for name, (scad, cam) in views.items():
            (t / "v.scad").write_text(scad, encoding="utf-8")
            subprocess.run([OPENSCAD, "-o", str(OUT / name), "--imgsize=1600,1200", f"--camera={cam}",
                            "--projection=perspective", "--colorscheme=Tomorrow", str(t / "v.scad")],
                           check=True, capture_output=True)
            print("rendered", name)


def main():
    board = "--no-board" not in sys.argv[1:]
    base = make_base()
    cover = make_cover()
    print(f"base  {base.volume:8.0f} mm3, cover {cover.volume:8.0f} mm3, jack: {JACK}")
    bad, parts = fit_check(base, cover, board)
    if bad:
        print("nothing written: fix the collisions first")
        return bad
    OUT.mkdir(exist_ok=True)
    export_step(Compound(label=NAME, children=[copy.copy(base), copy.copy(cover)]), OUT / f"{NAME}.step", timestamp=STAMP)
    export_step(base, OUT / f"{NAME}_base.step", timestamp=STAMP)
    export_step(cover, OUT / f"{NAME}_cover.step", timestamp=STAMP)
    export_stl(Pos(0, 0, -BASE_Z0) * base, OUT / f"{NAME}_base.stl")              # on z = 0 for the slicer
    export_stl(Pos(0, 0, TOP_Z) * Rot(180, 0, 0) * cover, OUT / f"{NAME}_cover.stl")   # printed top down
    if board:
        pcb = PCB_T * import_step(PCB_STEP)
        pcb.label = "controller PCB"
        export_step(Compound(label=f"{NAME}_assembly", children=[copy.copy(base), copy.copy(cover), pcb]),
                    OUT / f"{NAME}_assembly.step", timestamp=STAMP)
    render(base, cover, board)
    return bad


if __name__ == "__main__":
    sys.exit(1 if main() else 0)
