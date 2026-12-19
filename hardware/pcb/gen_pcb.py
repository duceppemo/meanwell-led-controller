"""KiCad project for the one-channel XIAO ESP32-C3 controller: schematic, PCB and fab files.

The board is a drop-in for the 60 x 40 mm perfboard (docs/HARDWARE.md, "Perfboard prototype"):
same outline, same M2 holes 56 x 36 mm apart, and every part in the hole the perfboard layout
gives it, so it fits printed enclosure v10 (hardware/enclosure), made for either board.
Through-hole parts, hand-soldered.

With --three-channels it makes the three-channel board instead, in ../pcb-3ch: the same outline,
holes, XIAO, knob and sensor parts, with three output stages (D1, D5, D10) and a 6-way terminal,
for the enclosure with three RJ12 jacks. It has no perfboard version.

Run with KiCad's own Python (it needs pcbnew), from any folder:
    "C:/Program Files/KiCad/10.0/bin/python.exe" gen_pcb.py
It writes the project next to this script (or to ../pcb-3ch), checks it (ERC, the netlist against the perfboard's
in docs/images/gen_perfboard.py, DRC with schematic parity) and exports Gerbers, drill files, a
STEP model and renders. The exports are written to build/export and moved into place only when
all of them succeeded. If a check fails (ERC, DRC, or the netlist or hole check), an export
fails or the run is interrupted, it exits with status 1: the project files are put back as they
were, fab/, the STEP model and the renders are untouched, and the failing project is left in
build/failed to open in KiCad. A successful run removes an old build/failed.
Made with KiCad 10.0.
"""
import json
import math
import os
import re
import runpy
import shutil
import subprocess
import sys
import uuid
import zipfile
from pathlib import Path

import pcbnew

HERE = Path(__file__).resolve().parent
THREE = "--three-channels" in sys.argv[1:]
if set(sys.argv[1:]) - {"--three-channels"}:          # a mistyped flag must not rebuild the other board
    sys.exit("usage: gen_pcb.py [--three-channels]")
OUT = HERE.parent / "pcb-3ch" if THREE else HERE
NAME = "meanwell_led_controller" + ("_3ch" if THREE else "")
LIB = "meanwell_led_controller"              # project library nickname (symbols and footprints)
KICAD_BIN = Path(sys.executable).parent
CLI = str(KICAD_BIN / "kicad-cli.exe")
SHARE = KICAD_BIN.parent / "share" / "kicad"
REV, DATE = "1.0", "2026-12-19" if THREE else "2026-12-15"
NS = uuid.UUID("6f1c2a52-6b0e-4d1e-9f39-2b8f0c7d5a10")


def uid(*parts):
    """Stable UUIDs, so an unchanged design gives unchanged files."""
    return str(uuid.uuid5(NS, "/".join(map(str, parts))))


def q(s):
    return '"' + str(s).replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


def run(*args, check=True, env=None):
    r = subprocess.run([CLI, *map(str, args)], capture_output=True, text=True, env=env)
    if check and r.returncode:
        sys.exit(f"kicad-cli {' '.join(map(str, args[:3]))} failed:\n{r.stdout}\n{r.stderr}")
    return r


# ============================================================================ netlist
# The perfboard's netlist (docs/images/gen_perfboard.py). Pin numbers are the KiCad symbols'.
# XIAO pins count round the module: 1-7 = D0-D6 down the left side, 8-14 = D7, D8, D9, D10,
# 3V3, GND, 5V up the right side (USB-C at the top).
XIAO_PINS = [("D0/GPIO2", "bidirectional"), ("D1/GPIO3", "bidirectional"), ("D2/GPIO4", "bidirectional"),
             ("D3/GPIO5", "bidirectional"), ("D4/GPIO6", "bidirectional"), ("D5/GPIO7", "bidirectional"),
             ("D6/GPIO21", "bidirectional"), ("D7/GPIO20", "bidirectional"), ("D8/GPIO8", "bidirectional"),
             ("D9/GPIO9", "bidirectional"), ("D10/GPIO10", "bidirectional"), ("3V3", "power_out"),
             ("GND", "power_in"), ("5V", "power_in")]

NETS = {   # ref -> {pin: net}; None = not connected
    "U1": {"1": None, "2": "PWM", "3": "KNOB_A", "4": "KNOB_B", "5": "KNOB_SW", "6": None,
           "7": "SDA", "8": "SCL", "9": None, "10": None, "11": None, "12": "+3V3", "13": "GND",
           "14": None},
    "R1": {"1": "PWM", "2": "BASE"},                 # base resistor
    "R2": {"1": "+3V3", "2": "BASE"},                # boot pull-up: Q1 on, light off, until D1 is driven
    "R3": {"1": "SDA", "2": "+3V3"},                 # extra SDA pull-up (1-Wire pull-up with a DS18B20)
    "R4": {"1": "SENSOR_3V3", "2": "SCL"},           # extra SCL pull-up, for 1 m of cable
    "R5": {"1": "+3V3", "2": "SENSOR_3V3"},          # sensor feed: a short in the cable can't pull 3V3 down
    "Q1": {"1": "DIM+", "2": "BASE", "3": "GND"},    # BC547: 1 C, 2 B, 3 E
    "J2": {"1": "DIM+", "2": "GND"},                 # RJ12 jack pin 2 (DIM+) to J2.1, pin 5 (DIM-) to J2.2
    "J3": {"1": "GND", "2": "SDA", "3": "SENSOR_3V3", "4": "SCL"},    # to the TRRS jack
    "J4": {"1": "GND", "2": "+3V3", "3": "KNOB_SW", "4": "KNOB_B", "5": "KNOB_A"},  # knob, KY-040
}
# Three channels: stage n is (base resistor, boot pull-up, transistor, XIAO pin, top row on the
# board). J2 carries DIM- and DIM+ of channels 1 to 3 from the USB edge down.
STAGES = [("R1", "R2", "Q1", "2", 1), ("R6", "R7", "Q2", "6", 5), ("R8", "R9", "Q3", "11", 9)]
if THREE:
    NETS["J2"] = {}
    for n, (rb, rp, qn, pin, _) in enumerate(STAGES, 1):
        NETS["U1"][pin] = f"PWM{n}"
        NETS[rb] = {"1": f"PWM{n}", "2": f"BASE{n}"}
        NETS[rp] = {"1": "+3V3", "2": f"BASE{n}"}
        NETS[qn] = {"1": f"DIM{n}+", "2": f"BASE{n}", "3": "GND"}
        NETS["J2"].update({str(8 - 2 * n): "GND", str(7 - 2 * n): f"DIM{n}+"})
POWER = {"GND", "+3V3"}

# ============================================================================ symbols
SYM_LIBS = SHARE / "symbols"


def tokenize(text):
    return re.findall(r'\(|\)|"(?:[^"\\]|\\.)*"|[^\s()"]+', text)


def parse(text):
    stack = [[]]
    for t in tokenize(text):
        if t == "(":
            stack.append([])
        elif t == ")":
            node = stack.pop()
            stack[-1].append(node)
        else:
            stack[-1].append(t)
    return stack[0][0]


def dump(node, ind=1):
    if not isinstance(node, list):
        return node
    if not any(isinstance(c, list) for c in node):
        return "(" + " ".join(node) + ")"
    pad = "\n" + "\t" * ind
    return "(" + " ".join(c for c in node if not isinstance(c, list)) + "".join(
        pad + dump(c, ind + 1) for c in node if isinstance(c, list)) + "\n" + "\t" * (ind - 1) + ")"


_lib_cache = {}


def lib_symbol(lib_id):
    """The symbol as a schematic caches it: named 'Lib:Name', derived symbols flattened."""
    lib, name = lib_id.split(":")
    if lib not in _lib_cache:
        path = OUT / f"{LIB}.kicad_sym" if lib == LIB else SYM_LIBS / f"{lib}.kicad_sym"
        _lib_cache[lib] = {n[1].strip('"'): n for n in parse(path.read_text(encoding="utf-8"))
                           if isinstance(n, list) and n[0] == "symbol"}
    syms = _lib_cache[lib]
    node = syms[name]
    ext = next((c for c in node if isinstance(c, list) and c[0] == "extends"), None)
    if ext is None:
        out = [c for c in node]
    else:
        base_name = ext[1].strip('"')
        base = syms[base_name]
        own = {c[0] if c[0] != "property" else ("property", c[1]): c
               for c in node[2:] if isinstance(c, list) and c[0] != "extends"}
        out = ["symbol", node[1]]
        for c in base[2:]:
            if not isinstance(c, list):
                out.append(c)
                continue
            key = c[0] if c[0] != "property" else ("property", c[1])
            if c[0] == "symbol":     # units are named after the symbol
                c = [c[0], c[1].replace(base_name, name, 1)] + c[2:]
            out.append(own.pop(key, c))
        out[2:2] = list(own.values())   # anything the derived symbol adds
    out[1] = q(lib_id)
    return out


def symbol_pins(sym):
    pins = {}

    def walk(n):
        for c in n:
            if isinstance(c, list):
                if c[0] == "pin":
                    at = next(x for x in c if isinstance(x, list) and x[0] == "at")
                    num = next(x for x in c if isinstance(x, list) and x[0] == "number")[1].strip('"')
                    pins[num] = (float(at[1]), float(at[2]), int(float(at[3])))
                else:
                    walk(c)
    walk(sym)
    return pins


XIAO_SYM = f"""(kicad_symbol_lib
	(version 20251024)
	(generator "gen_pcb.py")
	(generator_version "10.0")
	(symbol "XIAO_ESP32C3"
		(pin_names (offset 1.016))
		(exclude_from_sim no)
		(in_bom yes)
		(on_board yes)
		(property "Reference" "U" (at 0 13.97 0) (effects (font (size 1.27 1.27))))
		(property "Value" "XIAO_ESP32C3" (at 0 -13.97 0) (effects (font (size 1.27 1.27))))
		(property "Footprint" "{LIB}:XIAO_ESP32C3_Socketed" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))
		(property "Datasheet" "https://wiki.seeedstudio.com/XIAO_ESP32C3_Getting_Started/" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))
		(property "Description" "Seeed Studio XIAO ESP32-C3, plugged into two 1x7 female headers" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))
		(symbol "XIAO_ESP32C3_0_1"
			(rectangle (start -12.7 11.43) (end 12.7 -11.43) (stroke (width 0.254) (type default)) (fill (type background)))
			(text "USB-C" (at 0 9.525 0) (effects (font (size 1.27 1.27))))
		)
		(symbol "XIAO_ESP32C3_1_1"
{chr(10).join(
    f'			(pin {t} line (at {-16.51 if i < 7 else 16.51} {7.62 - 2.54 * (i if i < 7 else 13 - i):.2f} {0 if i < 7 else 180}) '
    f'(length 3.81) (name {q(n)} (effects (font (size 1.27 1.27)))) (number "{i + 1}" (effects (font (size 1.27 1.27)))))'
    for i, (n, t) in enumerate(XIAO_PINS))}
		)
		(embedded_fonts no)
	)
)
"""


R_VERT = "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical_TightCourtyard"   # R3-R5, standing

# ============================================================================ schematic
# (ref, lib_id, value, footprint, x, y, rotation) on an A4 sheet, millimetres, y down.
SYMBOLS = [
    ("U1", f"{LIB}:XIAO_ESP32C3", "XIAO ESP32-C3", f"{LIB}:XIAO_ESP32C3_Socketed", 129.54, 92.71, 0),
    ("J4", "Connector_Generic:Conn_01x05", "Knob (KY-040)",
     "Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Vertical", 67.31, 92.71, 0),
    ("J3", "Connector_Generic:Conn_01x04", "SHT31-D (TRRS jack)",
     "Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical", 129.54, 143.51, 0),
    ("R3", "Device:R", "4k7", f"{LIB}:{R_VERT}", 101.6, 143.51, 0),
    ("R4", "Device:R", "4k7", f"{LIB}:{R_VERT}", 88.9, 143.51, 0),
    ("R5", "Device:R", "47", f"{LIB}:{R_VERT}", 76.2, 143.51, 0),
    ("R1", "Device:R", "1k", f"{LIB}:R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal_PadCourtyard",
     201.93, 87.63, 90),
    ("R2", "Device:R", "10k", f"{LIB}:R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal_PadCourtyard",
     184.15, 105.41, 0),
    ("Q1", "Transistor_BJT:BC547", "BC547B", "Package_TO_SOT_THT:TO-92_Inline_Wide", 229.87, 87.63, 0),
    ("J2", "Connector:Screw_Terminal_01x02", "DIM to the driver",
     "TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-2-5.08_1x02_P5.08mm_Horizontal", 255.27, 72.39, 0),
] + [(f"H{i + 1}", "Mechanical:MountingHole", "M2", "MountingHole:MountingHole_2.2mm_M2",
      193.04 + 10.16 * i, 160.02, 0) for i in range(4)]

NOTES = [
    (40.64, 30.48, "Mean Well LED controller: XIAO ESP32-C3, one dimming channel", 2.0),
    (40.64, 36.83, "Drop-in for the 60 x 40 mm perfboard and the printed enclosure v10. "
                   "Power: 5 V USB-C into the XIAO; its 5V pin is left open.", 1.27),
    (172.72, 55.88, "Open-collector stage, docs/HARDWARE.md option A. GPIO high = Q1 on = driver at 0 %:\n"
                    "tick Invert. R2 holds Q1 on (light off) until the firmware drives D1. PWM 1 kHz or less.", 1.27),
    (172.72, 120.65, "J2 goes to the RJ12 keystone jack: pin 2 DIM+, pin 5 DIM-.\n"
                     "GND meets the driver at DIM- only, never at the LED output.", 1.27),
    (68.58, 167.64, "J3 goes to the 3.5 mm TRRS jack: tip SDA, ring 1 SCL, ring 2 3.3 V, sleeve GND.\n"
                    "R5 feeds the sensor, so a short in the plug or the cable can't pull the XIAO's 3.3 V down.\n"
                    "R3 and R4 add to the breakout's own 10k pull-ups; with a DS18B20, R3 is the 1-Wire pull-up.", 1.27),
    (40.64, 113.03, "J4: KY-040 module or bare encoder.\nThe module's + pin must be on 3.3 V.", 1.27),
]

if THREE:
    SYMBOLS = [x for x in SYMBOLS if x[0] not in ("R1", "R2", "Q1", "J2")]
    for n, (rb, rp, qn, _, _) in enumerate(STAGES):
        y = 60.96 + 30.48 * n
        SYMBOLS += [(rb, "Device:R", "1k", f"{LIB}:{R_VERT}", 201.93, y, 90),
                    (rp, "Device:R", "10k", f"{LIB}:{R_VERT}", 182.88, y, 0),
                    (qn, "Transistor_BJT:BC547", "BC547B", "Package_TO_SOT_THT:TO-92_Inline_Wide", 229.87, y, 0)]
    SYMBOLS.append(("J2", "Connector:Screw_Terminal_01x06", "DIM to the drivers",
                    "TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-6-5.08_1x06_P5.08mm_Horizontal",
                    266.7, 91.44, 0))
    NOTES[0] = (40.64, 30.48, "Mean Well LED controller: XIAO ESP32-C3, three dimming channels", 2.0)
    NOTES[1] = (40.64, 36.83, "Same outline and holes as the one-channel board; for the enclosure with three RJ12 jacks. "
                              "Power: 5 V USB-C into the XIAO; its 5V pin is left open.", 1.27)
    NOTES[2] = (158.75, 43.18, "Three open-collector stages, docs/HARDWARE.md option A. GPIO high = transistor on = driver "
                               "at 0 %: tick Invert.\nR2, R7 and R9 hold them on (lights off) until the firmware drives "
                               "the pins. PWM 1 kHz or less.", 1.27)
    NOTES[3] = (175.26, 143.51, "J2 goes to three RJ12 keystone jacks, one per driver: pin 2 DIM+, pin 5 DIM-.\n"
                                "GND meets the drivers at DIM- only, never at the LED outputs.", 1.27)


def xform(x, y, rot, px, py):
    """Library point (y up) -> sheet point (y down) for a symbol at (x, y) rotated rot degrees."""
    c, s = {0: (1, 0), 90: (0, 1), 180: (-1, 0), 270: (0, -1)}[rot % 360]
    return round(x + px * c - py * s, 3), round(y - (px * s + py * c), 3)


def unit(angle):
    return {0: (1, 0), 90: (0, -1), 180: (-1, 0), 270: (0, 1)}[angle % 360]   # sheet vector


def build_schematic():
    root = uid("sheet")
    lib_ids = sorted({s[1] for s in SYMBOLS} | {"power:GND", "power:+3V3", "power:PWR_FLAG"})
    cache = {i: lib_symbol(i) for i in lib_ids}
    items, pwr = [], [0]

    def place(ref, lib_id, value, footprint, x, y, rot, hidden_ref=False, value_at=None):
        """Place a symbol. Its fields go where the library puts them, turned with the symbol
        (field angles in a schematic are relative to the symbol); value_at overrides the value's
        position with horizontal, centred text."""
        sym = cache[lib_id]
        pins = symbol_pins(sym)
        libprops = {p[1].strip('"'): p for p in sym if isinstance(p, list) and p[0] == "property"}
        txt = [f'(symbol (lib_id {q(lib_id)}) (at {x} {y} {rot}) (unit 1) (exclude_from_sim no) '
               f'(in_bom {"no" if hidden_ref or ref.startswith("H") else "yes"}) '
               f'(on_board {"no" if hidden_ref else "yes"}) (dnp no) (uuid {q(uid("sym", ref))})']
        for k, v in (("Reference", ref), ("Value", value), ("Footprint", footprint), ("Datasheet", ""),
                     ("Description", "")):
            hide = k not in ("Reference", "Value") or (hidden_ref and k == "Reference")
            lp = libprops.get(k)
            at = next((c for c in lp if isinstance(c, list) and c[0] == "at"), None) if lp else None
            eff = next((c for c in lp if isinstance(c, list) and c[0] == "effects"), None) if lp else None
            eff = dump([c for c in eff if not (isinstance(c, list) and c[0] == "hide")]) if eff \
                else "(effects (font (size 1.27 1.27)))"
            fx, fy = xform(x, y, rot, float(at[1]), float(at[2])) if at else (x, y)
            fa = at[3] if at and len(at) > 3 else "0"
            if k == "Value" and value_at:
                fx, fy = value_at
                fa = "90" if rot in (90, 270) else "0"     # shows horizontal on a turned symbol
                eff = "(effects (font (size 1.27 1.27)))"
            txt.append(f'(property {q(k)} {q(v)} (at {fx} {fy} {fa}) {eff}{" (hide yes)" if hide else ""})')
        txt += [f'(pin {q(n)} (uuid {q(uid("pin", ref, n))}))' for n in pins]
        txt.append(f'(instances (project {q(NAME)} (path {q("/" + root)} (reference {q(ref)}) (unit 1))))')
        items.append(" ".join(txt) + ")")
        return {n: (xform(x, y, rot, px, py), (a + rot) % 360) for n, (px, py, a) in pins.items()}

    def power(net, x, y, outward):
        """Power symbol whose body points along the outward pin direction; its name reads
        horizontally beyond it, like a label."""
        pwr[0] += 1
        lib_id = "power:GND" if net == "GND" else "power:+3V3"
        a0 = 270 if net == "GND" else 90
        dx, dy = unit(outward)
        d = 3.3 + 0.45 * len(net) if dx else 3.8 if net == "GND" else 4.4
        if not dx:      # pointing up or down: the library's own place for the name is fine
            value_at = None
        else:
            value_at = (round(x + dx * d, 3), round(y, 3))
        place(f"#PWR0{pwr[0]:02d}", lib_id, net, "", x, y, (outward - a0) % 360, hidden_ref=True,
              value_at=value_at)

    def stub(pin_xy, angle, net, length=2.54):
        (x, y) = pin_xy
        out = (angle + 180) % 360
        dx, dy = unit(out)
        ex, ey = round(x + length * dx, 3), round(y + length * dy, 3)
        items.append(f'(wire (pts (xy {x} {y}) (xy {ex} {ey})) (stroke (width 0) (type default)) '
                     f'(uuid {q(uid("wire", x, y))}))')
        if net in POWER:
            power(net, ex, ey, out)
        else:
            just = "left" if out in (0, 90) else "right"
            items.append(f'(label {q(net)} (at {ex} {ey} {out}) '
                         f'(effects (font (size 1.27 1.27)) (justify {just} bottom)) (uuid {q(uid("label", ex, ey))}))')
        return ex, ey

    for ref, lib_id, value, fp, x, y, rot in SYMBOLS:
        pins = place(ref, lib_id, value, fp, x, y, rot)
        for n, (xy, a) in pins.items():
            net = NETS.get(ref, {}).get(n)
            if net:     # on a header, power symbols go out past the neighbouring pins' labels
                stub(xy, a, net, 10.16 if net in POWER and (ref in ("J3", "J4") or THREE and ref == "J2") else 2.54)
            else:
                items.append(f'(no_connect (at {xy[0]} {xy[1]}) (uuid {q(uid("nc", ref, n))}))')
    # GND has no power output pin (the XIAO is fed through its USB-C): flag it, off to one side
    place("#FLG01", "power:PWR_FLAG", "PWR_FLAG", "", 160.02, 125.73, 0, hidden_ref=True)
    power("GND", 160.02, 125.73, 270)
    for x, y, text, size in NOTES:
        items.append(f'(text {q(text)} (exclude_from_sim no) (at {x} {y} 0) '
                     f'(effects (font (size {size} {size})) (justify left)) (uuid {q(uid("text", x, y))}))')

    sch = (f'(kicad_sch (version 20250114) (generator "gen_pcb.py") (generator_version "10.0") '
           f'(uuid {q(root)}) (paper "A4") '
           f'(title_block (title "Mean Well LED controller, XIAO ESP32-C3") (date "{DATE}") (rev "{REV}") '
           f'(comment 1 "{"Three dimming channels" if THREE else "One dimming channel; drop-in for the 60 x 40 mm perfboard"}") '
           f'(comment 2 "Generated by gen_pcb.py: edit the script, not this file")) '
           f'(lib_symbols {" ".join(dump(cache[i]) for i in lib_ids)}) '
           + "\n".join(items) +
           f' (sheet_instances (path "/" (page "1"))) (embedded_fonts no))\n')
    path = OUT / f"{NAME}.kicad_sch"
    path.write_text(sch, encoding="utf-8")
    run("sch", "upgrade", "--force", path)      # rewrite in KiCad's own layout
    return path


# ============================================================================ footprints
def build_footprint_lib():
    """XIAO ESP32-C3 on two 1x7 female headers. Origin at the module's centre, USB-C toward -y."""
    lib = OUT / f"{LIB}.pretty"
    lib.mkdir(exist_ok=True)
    fp = pcbnew.FOOTPRINT(None)
    fp.SetFPID(pcbnew.LIB_ID(LIB, "XIAO_ESP32C3_Socketed"))
    fp.SetLibDescription("Seeed Studio XIAO ESP32-C3 (21 x 17.8 mm) plugged into two 1x7 2.54 mm female "
                         "headers, rows 15.24 mm apart; USB-C toward -y")
    fp.SetKeywords("XIAO ESP32C3 Seeed socket")
    fp.SetAttributes(pcbnew.FP_THROUGH_HOLE)
    fp.Reference().SetPosition(pcbnew.VECTOR2I(0, pcbnew.FromMM(-5.0)))     # inside the outline
    fp.Value().SetPosition(pcbnew.VECTOR2I(0, pcbnew.FromMM(12.0)))
    fp.Value().SetLayer(pcbnew.F_Fab)
    mm = pcbnew.FromMM
    for i in range(14):
        x = -7.62 if i < 7 else 7.62
        y = -7.62 + 2.54 * (i if i < 7 else 13 - i)
        p = pcbnew.PAD(fp)
        p.SetNumber(str(i + 1))
        p.SetAttribute(pcbnew.PAD_ATTRIB_PTH)
        p.SetShape(pcbnew.PAD_SHAPE_RECT if i == 0 else pcbnew.PAD_SHAPE_CIRCLE)
        p.SetSize(pcbnew.VECTOR2I(mm(1.7), mm(1.7)))
        p.SetDrillSize(pcbnew.VECTOR2I(mm(1.0), mm(1.0)))
        p.SetLayerSet(pcbnew.PAD.PTHMask())
        p.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
        fp.Add(p)

    def rect(layer, x0, y0, x1, y1, w):
        for a, b in (((x0, y0), (x1, y0)), ((x1, y0), (x1, y1)), ((x1, y1), (x0, y1)), ((x0, y1), (x0, y0))):
            s = pcbnew.PCB_SHAPE(fp, pcbnew.SHAPE_T_SEGMENT)
            s.SetStart(pcbnew.VECTOR2I(mm(a[0]), mm(a[1])))
            s.SetEnd(pcbnew.VECTOR2I(mm(b[0]), mm(b[1])))
            s.SetLayer(layer)
            s.SetWidth(mm(w))
            fp.Add(s)

    rect(pcbnew.F_SilkS, -8.9, -10.5, 8.9, 10.5, 0.12)           # module outline
    rect(pcbnew.F_SilkS, -4.5, -11.3, 4.5, -8.0, 0.12)           # USB-C, overhanging the -y end
    rect(pcbnew.F_Fab, -8.9, -10.5, 8.9, 10.5, 0.1)
    rect(pcbnew.F_CrtYd, -9.15, -11.55, 9.15, 10.75, 0.05)
    for x in (-7.62, 7.62):     # the two sockets, for the 3D view
        m = pcbnew.FP_3DMODEL()
        m.m_Filename = "${KICAD10_3DMODEL_DIR}/Connector_PinSocket_2.54mm.3dshapes/PinSocket_1x07_P2.54mm_Vertical.step"
        m.m_Offset = pcbnew.VECTOR3D(x, 7.62, 0)
        fp.Models().push_back(m)
    io = pcbnew.PCB_IO_KICAD_SEXPR()
    io.FootprintSave(str(lib), fp)

    # Axial resistor whose courtyard follows the body, and only the pads (not the body's width)
    # at the lead ends. Used by R1 and R2. It was made when R2 and R3 lay end to end one row apart,
    # where KiCad's own courtyard, a full-width rectangle, made them overlap; R3 now stands on end.
    std = "R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal"
    res = pcbnew.FootprintLoad(str(SHARE / "footprints" / "Resistor_THT.pretty"), std)
    for item in list(res.GraphicalItems()):
        if item.GetLayer() == pcbnew.F_CrtYd:
            res.Remove(item)
    fab = [i.GetBoundingBox() for i in res.GraphicalItems() if i.GetLayer() == pcbnew.F_Fab]
    bx0 = min(pcbnew.ToMM(b.GetLeft()) for b in fab if pcbnew.ToMM(b.GetHeight()) > 2)
    bx1 = max(pcbnew.ToMM(b.GetRight()) for b in fab if pcbnew.ToMM(b.GetHeight()) > 2)
    by = max(pcbnew.ToMM(b.GetHeight()) for b in fab) / 2
    pads = sorted(res.Pads(), key=lambda p: p.GetPosition().x)
    p0, p1 = (pcbnew.ToMM(p.GetPosition().x) for p in (pads[0], pads[-1]))
    pr = max(pcbnew.ToMM(p.GetSize().x) for p in pads) / 2
    m = 0.25                                         # IPC courtyard margin, as KiCad's own
    pts = [(p0 - pr - m, -pr - m), (bx0 - m, -pr - m), (bx0 - m, -by - m), (bx1 + m, -by - m), (bx1 + m, -pr - m),
           (p1 + pr + m, -pr - m), (p1 + pr + m, pr + m), (bx1 + m, pr + m), (bx1 + m, by + m), (bx0 - m, by + m),
           (bx0 - m, pr + m), (p0 - pr - m, pr + m)]
    for (xa, ya), (xb, yb) in zip(pts, pts[1:] + pts[:1]):
        seg = pcbnew.PCB_SHAPE(res, pcbnew.SHAPE_T_SEGMENT)
        seg.SetStart(pcbnew.VECTOR2I(mm(xa), mm(ya)))
        seg.SetEnd(pcbnew.VECTOR2I(mm(xb), mm(yb)))
        seg.SetLayer(pcbnew.F_CrtYd)
        seg.SetWidth(mm(0.05))
        res.Add(seg)
    res.SetFPID(pcbnew.LIB_ID(LIB, std + "_PadCourtyard"))
    res.SetLibDescription(res.GetLibDescription() + "; courtyard narrowed to the pads at the lead ends")
    io.FootprintSave(str(lib), res)

    # Standing resistor (R3-R5), body over pad 1. Its courtyard is a circle round the body with
    # 0.15 mm to spare and one round pad 2 with 0.2 mm, joined by a 1 mm neck: R3-R5 stand next
    # to each other, to R2's lead and to the XIAO's sockets at the perfboard's 2.54 mm pitch,
    # where KiCad's own rectangle (1.5 mm round the body) makes them overlap.
    vstd = "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"
    res = pcbnew.FootprintLoad(str(SHARE / "footprints" / "Resistor_THT.pretty"), vstd)
    for item in list(res.GraphicalItems()):
        if item.GetLayer() == pcbnew.F_CrtYd:
            res.Remove(item)
    pads = sorted(res.Pads(), key=lambda p: p.GetPosition().x)
    px = pcbnew.ToMM(pads[1].GetPosition().x)                   # 2.54
    pr = pcbnew.ToMM(pads[1].GetSize().x) / 2
    r1, r2, nw = 1.25 + 0.15, pr + 0.2, 0.5                     # body (2.5 mm), pad 2, half the neck
    a1, a2 = math.asin(nw / r1), math.asin(nw / r2)
    pts = [(r1 * math.cos(t), r1 * math.sin(t)) for t in
           (a1 + (2 * math.pi - 2 * a1) * k / 40 for k in range(41))]
    pts += [(px + r2 * math.cos(t), r2 * math.sin(t)) for t in
            (math.pi + a2 + (2 * math.pi - 2 * a2) * k / 24 for k in range(25))]
    for (xa, ya), (xb, yb) in zip(pts, pts[1:] + pts[:1]):
        seg = pcbnew.PCB_SHAPE(res, pcbnew.SHAPE_T_SEGMENT)
        seg.SetStart(pcbnew.VECTOR2I(mm(xa), mm(ya)))
        seg.SetEnd(pcbnew.VECTOR2I(mm(xb), mm(yb)))
        seg.SetLayer(pcbnew.F_CrtYd)
        seg.SetWidth(mm(0.05))
        res.Add(seg)
    res.SetFPID(pcbnew.LIB_ID(LIB, R_VERT))
    res.SetLibDescription(res.GetLibDescription() + "; courtyard close round the body and pad 2")
    io.FootprintSave(str(lib), res)



# ============================================================================ PCB layout
BOARD_W, BOARD_H, CORNER_R = 60.0, 40.0, 1.0
OX, OY = 100.0, 80.0                         # board's top-left corner on the KiCad page
PITCH = 2.54
MX0 = (BOARD_W - 19 * PITCH) / 2             # perfboard hole A..T / 1..14 grid
MY0 = (BOARD_H - 13 * PITCH) / 2


def g(c, r):
    """Perfboard hole (column c from the left, row r from the USB edge, both from 0) -> board mm.
    Drawn USB edge up: the printed letters run T..A from left to right (c = 0 is T)."""
    return MX0 + PITCH * c, MY0 + PITCH * r


# ref -> (pad 1 position or footprint origin in grid units, rotation in degrees)
PLACE = {
    "U1": ((5, 4), 0),       # module centre; pads in columns L and R (as printed), USB-C at the top edge
    "J4": ((0, 7), 180),     # straight header, the knob cable's socket plugs on from above; pad 1 (GND) at the bottom
    "J3": ((5, 12), 90),     # GND SDA VIN SCL, left to right, clear of the probe jack in the corner
    "R1": ((11, 4), 0),
    "R2": ((7, 9), 0),
    "R3": ((5, 10), 90),     # standing, body on pad 1; pad 2 toward the USB edge
    "R4": ((7, 10), 0),      # pad 2 to the right, on SCL
    "R5": ((6, 9), 270),     # pad 2 toward the front edge
    "Q1": ((17, 6), 180),    # flat face toward the top edge: E B C from left to right
    "J2": ((16, 2), 90),     # pad 1 DIM+ below pad 2 DIM-, wires enter from the right; 3 columns in
                             # from the edge so a wire end goes in without hitting the enclosure wall
}
MOUNTS = [(2.0, 2.0), (58.0, 2.0), (2.0, 38.0), (58.0, 38.0)]
# pad positions every footprint must end up with, in grid units: the perfboard's holes
EXPECT = {
    "U1": {str(i + 1): (2, i + 1) if i < 7 else (8, 14 - i) for i in range(14)},
    "J4": {"1": (0, 7), "2": (0, 6), "3": (0, 5), "4": (0, 4), "5": (0, 3)},
    "J3": {"1": (5, 12), "2": (6, 12), "3": (7, 12), "4": (8, 12)},
    "R1": {"1": (11, 4), "2": (15, 4)}, "R2": {"1": (7, 9), "2": (11, 9)}, "R3": {"1": (5, 10), "2": (5, 9)},
    "R4": {"1": (7, 10), "2": (8, 10)}, "R5": {"1": (6, 9), "2": (6, 10)},
    "Q1": {"1": (17, 6), "2": (16, 6), "3": (15, 6)},
    "J2": {"1": (16, 2), "2": (16, 0)},
}
# Tracks: (net, layer, width mm, polyline in grid units). Everything else on GND is joined by
# the ground pour on both sides.
TRACKS = [
    ("KNOB_A", "F", 0.3, [(2, 3), (0, 3)]),
    ("KNOB_B", "F", 0.3, [(2, 4), (0, 4)]),
    ("KNOB_SW", "F", 0.3, [(2, 5), (0, 5)]),
    ("PWM", "F", 0.3, [(2, 2), (3, 2), (3, 0), (11, 0), (11, 4)]),       # over the XIAO's USB end to R1
    ("BASE", "F", 0.3, [(15, 4), (15, 5), (16, 5), (16, 6)]),
    ("BASE", "F", 0.3, [(11, 9), (11, 5), (15, 5)]),
    ("DIM+", "F", 0.5, [(17, 6), (17, 2), (16, 2)]),
    ("GND", "B", 0.6, [(15, 6), (14, 5), (14, 0), (16, 0)]),             # Q1 emitter to DIM-, round R1
    ("+3V3", "F", 0.5, [(8, 3), (7, 3), (7, 9)]),                        # to R2
    ("+3V3", "B", 0.5, [(0, 6), (1, 6), (1, 9), (7, 9)]),                # J4 +, R3, R5 on the back
    ("SENSOR_3V3", "F", 0.5, [(6, 10), (7, 10), (7, 12)]),               # R5 to R4 and J3 VIN
    ("SDA", "F", 0.3, [(2, 7), (2, 11), (6, 11), (6, 12)]),
    ("SDA", "F", 0.3, [(5, 10), (5, 11)]),                                # R3
    ("SCL", "F", 0.3, [(8, 7), (8, 12)]),
]
# Areas the enclosure's wall-mounted parts reach over (hardware/enclosure/README.md): no parts there.
# The knob's breakout sits in front of the board's front edge (enclosure v10), so it needs none.
KEEP_OUT = [("RJ12 keystone above", g(12.4, 7.6), (55.3, g(0, 13.6)[1])),   # stops short of H4
            # probe jack, Tensility 54-00082 (TRRS) in the left wall, axis 7.5 mm from the front
            # edge: 17 mm inside the wall (11 mm over the board), 9 mm across, then its solder tabs
            # and wires to 15 mm in, 1.9 mm above the board; plus a margin, to 15.5 mm.
            # Two rectangles, to leave out mounting hole H3.
            ("probe jack", (0.0, 27.0), (15.5, 35.3)),
            ("probe jack", (4.7, 35.3), (15.5, 38.0))]

if THREE:
    for d in (PLACE, EXPECT):
        for ref in ("R1", "R2", "Q1", "J2"):
            del d[ref]
    PLACE["J2"] = ((16, 10), 90)             # pad 1 (DIM3+) at the bottom, pad 6 (DIM1-) at the USB edge
    EXPECT["J2"] = {str(6 - k): (16, 2 * k) for k in range(6)}
    TRACKS = [t for t in TRACKS if t[0] in ("KNOB_A", "KNOB_B", "KNOB_SW", "SENSOR_3V3", "SDA", "SCL")] + [
        ("+3V3", "B", 0.5, [(8, 3), (7, 3), (7, 9), (6, 9)]),            # to R5, then R3 and J4 +
        ("+3V3", "B", 0.5, [(0, 6), (1, 6), (1, 9), (6, 9)]),
        ("+3V3", "B", 0.5, [(8, 3), (9, 3)]),                            # rail to the boot pull-ups
        ("+3V3", "B", 0.5, [(9, 0), (9, 8)]),
        ("PWM1", "F", 0.3, [(2, 2), (3, 2), (3, 0), (10, 0), (10, 1)]),  # over the XIAO's USB end
        ("PWM2", "F", 0.3, [(2, 6), (2.5, 5.5), (9.5, 5.5), (10, 5)]),   # under the XIAO, between its pins
        ("PWM3", "B", 0.3, [(8, 4), (8.5, 4.5), (8.5, 8.5), (9, 9), (10, 9)]),
    ]
    for n, (rb, rp, qn, _, r) in enumerate(STAGES, 1):
        # standing resistors side by side, their base ends together; the transistor below them
        PLACE.update({rb: ((10, r), 0), rp: ((13, r), 180), qn: ((13, r + 2), 180)})
        EXPECT.update({rb: {"1": (10, r), "2": (11, r)}, rp: {"1": (13, r), "2": (12, r)},
                       qn: {"1": (13, r + 2), "2": (12, r + 2), "3": (11, r + 2)}})
        TRACKS += [(f"BASE{n}", "F", 0.3, [(11, r), (12, r), (12, r + 2)]),
                   (f"DIM{n}+", "F", 0.5, [(13, r + 2), (15, r + 2), (16, r + 1)]),
                   ("GND", "B", 0.6, [(11, r + 2), (12, r + 1), (14, r + 1), (14, r - 1), (16, r - 1)]),   # emitter to DIM-
                   ("+3V3", "B", 0.5, [(9, r - 1), (12, r - 1), (13, r)])]
    KEEP_OUT = [k for k in KEEP_OUT if k[0] != "RJ12 keystone above"]    # the jacks sit beside the board


def read_netlist(path):
    tree = parse(path.read_text(encoding="utf-8"))
    comps, nets = {}, {}
    for sect in tree:
        if isinstance(sect, list) and sect[0] == "components":
            for c in sect[1:]:
                d = {x[0]: x[1].strip('"') for x in c if isinstance(x, list) and len(x) == 2 and not isinstance(x[1], list)}
                comps[d["ref"]] = d
        if isinstance(sect, list) and sect[0] == "nets":
            for n in sect[1:]:
                name = next(x[1] for x in n if isinstance(x, list) and x[0] == "name").strip('"')
                for node in (x for x in n if isinstance(x, list) and x[0] == "node"):
                    d = {x[0]: x[1].strip('"') for x in node if isinstance(x, list)}
                    nets[(d["ref"], d["pin"])] = name
    return comps, nets


def build_pcb(netlist):
    comps, pin_net = netlist
    mm = pcbnew.FromMM

    def P(x, y):
        return pcbnew.VECTOR2I(mm(OX + x), mm(OY + y))

    path = OUT / f"{NAME}.kicad_pcb"
    board = pcbnew.NewBoard(str(path))
    board.SetCopperLayerCount(2)
    ds = board.GetDesignSettings()
    ds.m_MinClearance = mm(0.2)
    ds.m_TrackMinWidth = mm(0.2)
    ds.m_CopperEdgeClearance = mm(0.5)
    ds.m_MinThroughDrill = mm(0.3)
    ds.m_HoleClearance = mm(0.25)
    ds.SetAuxOrigin(P(0, 0))
    ds.SetGridOrigin(P(0, 0))
    tb = board.GetTitleBlock()
    tb.SetTitle("Mean Well LED controller, XIAO ESP32-C3")
    tb.SetRevision(REV)
    tb.SetDate(DATE)

    nets = {}
    for name in sorted(set(pin_net.values())):
        ni = pcbnew.NETINFO_ITEM(board, name)
        board.Add(ni)
        nets[name] = ni
    short = {n.lstrip("/"): n for n in nets}      # schematic names local nets "/SDA"

    # outline: rounded rectangle on Edge.Cuts
    r, W, H = CORNER_R, BOARD_W, BOARD_H
    for a, b in (((r, 0), (W - r, 0)), ((W, r), (W, H - r)), ((W - r, H), (r, H)), ((0, H - r), (0, r))):
        s = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_SEGMENT)
        s.SetStart(P(*a)); s.SetEnd(P(*b)); s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.1))
        board.Add(s)
    k = r * (1 - 0.70710678)
    for (sx, sy), (mx, my), (ex, ey) in (((0, r), (k, k), (r, 0)), ((W - r, 0), (W - k, k), (W, r)),
                                         ((W, H - r), (W - k, H - k), (W - r, H)), ((r, H), (k, H - k), (0, H - r))):
        s = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_ARC)
        s.SetArcGeometry(P(sx, sy), P(mx, my), P(ex, ey)); s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.1))
        board.Add(s)

    fp_root = SHARE / "footprints"
    for ref, c in sorted(comps.items()):
        lib, name = c["footprint"].split(":")
        lib_path = OUT / f"{LIB}.pretty" if lib == LIB else fp_root / f"{lib}.pretty"
        fp = pcbnew.FootprintLoad(str(lib_path), name)
        fp.SetFPID(pcbnew.LIB_ID(lib, name))
        fp.SetReference(ref)
        fp.SetValue(c["value"])
        if ref.startswith("H"):
            fp.Reference().SetVisible(False)
        fp.SetPath(pcbnew.KIID_PATH("/" + c["tstamps"]))
        fp.SetSheetname("/")
        fp.SetSheetfile(f"{NAME}.kicad_sch")
        if ref.startswith("H"):
            x, y = MOUNTS[int(ref[1:]) - 1]
            rot = 0
        else:
            (gc, gr), rot = PLACE[ref]
            x, y = g(gc, gr)
        fp.SetPosition(P(x, y))
        fp.SetOrientationDegrees(rot)
        board.Add(fp)
        for pad in fp.Pads():
            net = pin_net.get((ref, pad.GetNumber()))
            if net:
                pad.SetNet(nets[net])
        if ref in EXPECT:      # every pad must land in its perfboard hole
            for pad in fp.Pads():
                ex, ey = g(*EXPECT[ref][pad.GetNumber()])
                pos = pad.GetPosition()
                got = (pcbnew.ToMM(pos.x) - OX, pcbnew.ToMM(pos.y) - OY)
                assert abs(got[0] - ex) < 1e-3 and abs(got[1] - ey) < 1e-3, f"{ref}.{pad.GetNumber()} at {got}, want {(ex, ey)}"

    for net, layer, width, pts in TRACKS:
        ly = pcbnew.F_Cu if layer == "F" else pcbnew.B_Cu
        for a, b in zip(pts, pts[1:]):
            t = pcbnew.PCB_TRACK(board)
            t.SetStart(P(*g(*a))); t.SetEnd(P(*g(*b)))
            t.SetWidth(mm(width)); t.SetLayer(ly); t.SetNet(nets[short[net]])
            board.Add(t)

    # ground pour, both sides
    inset = 0.5                              # the board-edge clearance
    for ly in (pcbnew.F_Cu, pcbnew.B_Cu):
        z = pcbnew.ZONE(board)
        z.SetLayer(ly)
        z.SetNet(nets["GND"])
        z.SetZoneName("GND")
        ol = z.Outline()
        ol.NewOutline()
        for x, y in ((inset, inset), (W - inset, inset), (W - inset, H - inset), (inset, H - inset)):
            ol.Append(mm(OX + x), mm(OY + y))
        z.SetLocalClearance(mm(0.5))         # room for hand soldering
        z.SetMinThickness(mm(0.25))
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
        z.SetThermalReliefGap(mm(0.4))
        z.SetThermalReliefSpokeWidth(mm(0.5))
        z.SetAssignedPriority(0)
        board.Add(z)

    # no pour under the mounting screws' heads (the perfboard's dashed circles)
    for i, (cx, cy) in enumerate(MOUNTS):
        z = pcbnew.ZONE(board)
        z.SetIsRuleArea(True)
        z.SetZoneName(f"H{i + 1} screw head")
        z.SetDoNotAllowZoneFills(True)
        z.SetDoNotAllowFootprints(False)
        z.SetDoNotAllowTracks(False)
        z.SetDoNotAllowVias(False)
        z.SetDoNotAllowPads(False)
        ls = pcbnew.LSET()
        ls.AddLayer(pcbnew.F_Cu)
        ls.AddLayer(pcbnew.B_Cu)
        z.SetLayerSet(ls)
        ol = z.Outline()
        ol.NewOutline()
        for k in range(32):
            a = 2 * math.pi * k / 32
            ol.Append(mm(OX + cx + 2.4 * math.cos(a)), mm(OY + cy + 2.4 * math.sin(a)))
        board.Add(z)

    # keep-outs: no footprints under the RJ12 keystone and the probe jack (tracks and pour are fine)
    for label, (x0, y0), (x1, y1) in KEEP_OUT:
        z = pcbnew.ZONE(board)
        z.SetIsRuleArea(True)
        z.SetZoneName(label)
        z.SetDoNotAllowFootprints(True)
        z.SetDoNotAllowTracks(False)
        z.SetDoNotAllowVias(False)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowZoneFills(False)
        ls = pcbnew.LSET()
        ls.AddLayer(pcbnew.F_Cu)
        z.SetLayerSet(ls)
        ol = z.Outline()
        ol.NewOutline()
        for x, y in ((x0, y0), (x1, y0), (x1, min(y1, H)), (x0, min(y1, H))):
            ol.Append(mm(OX + x), mm(OY + y))
        board.Add(z)

    def text(s, x, y, size=1.0, layer=pcbnew.F_SilkS, angle=0, just=0):
        t = pcbnew.PCB_TEXT(board)
        t.SetText(s)
        t.SetPosition(P(x, y))
        t.SetLayer(layer)
        t.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size)))
        t.SetTextThickness(mm(size * 0.15))
        t.SetTextAngleDegrees(angle)
        if layer == pcbnew.B_SilkS:
            t.SetMirrored(True)
        if just:
            t.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_LEFT if just < 0 else pcbnew.GR_TEXT_H_ALIGN_RIGHT)
        board.Add(t)

    def line(pts, layer=pcbnew.F_SilkS, width=0.15):
        for a, b in zip(pts, pts[1:]):
            s = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_SEGMENT)
            s.SetStart(P(*a)); s.SetEnd(P(*b)); s.SetLayer(layer); s.SetWidth(mm(width))
            board.Add(s)

    # Silkscreen: 1.0 mm text, 0.15 mm lines (the usual board-maker minimum)
    if THREE:
        where = {"J2": (g(16, 10)[0], g(16, 10)[1] + 4.2)}           # in front of the terminal
        where.update({st[2]: (g(11, 0)[0] - 2.4, g(0, st[4] + 2)[1]) for st in STAGES})   # left of the transistor
        for fp in board.GetFootprints():
            if fp.GetReference() in where:
                fp.Reference().SetPosition(P(*where[fp.GetReference()]))
                fp.Reference().SetTextAngleDegrees(0)
        for n, (rb, rp, qn, _, r) in enumerate(STAGES, 1):
            for ref, c, val in ((rb, 10.4, "1k"), (rp, 12.5, "10k")):     # above the resistors
                f = next(x for x in board.GetFootprints() if x.GetReference() == ref)
                x, y = g(c, r)
                f.Reference().SetPosition(P(x - 0.9, y - 1.85))
                f.Reference().SetTextAngleDegrees(0)
                f.Reference().SetTextSize(pcbnew.VECTOR2I(mm(0.8), mm(0.8)))
                f.Reference().SetTextThickness(mm(0.12))
                text(val, x + 1.2, y - 1.85, 0.8)
            text(f"DIM{n}-", g(18, r - 1)[0] + 1.2, g(18, r - 1)[1], 0.8, just=-1)    # in front of each wire entry
            text(f"DIM{n}+", g(18, r + 1)[0] + 1.2, g(18, r + 1)[1], 0.8, just=-1)
            y = g(16, r)[1]                                                          # arrow: wires go in from the right
            line([(56.0, y), (52.6, y)])
            line([(53.6, y - 0.6), (52.6, y), (53.6, y + 0.6)])
            for lbl, c in (("E", 11), ("B", 12), ("C", 13)):                         # flat face to the USB edge
                text(lbl, g(c, r + 2)[0], g(c, r + 2)[1] - 2.6, 0.8)
    for fp in board.GetFootprints():          # resistor values next to their references
        if not THREE and fp.GetReference() in ("R1", "R2"):
            fp.Value().SetLayer(pcbnew.F_SilkS)
        if fp.GetReference() in ("R3", "R4", "R5"):   # standing: references in the row below,
            c = {"R3": 5, "R5": 6, "R4": 7}[fp.GetReference()]     # values in a list beside them
            fp.Reference().SetPosition(P(*g(c, 11)))
            fp.Reference().SetTextAngleDegrees(0)
            fp.Reference().SetTextSize(pcbnew.VECTOR2I(mm(0.8), mm(0.8)))
            fp.Reference().SetTextThickness(mm(0.12))
    for lbl, r in (("CLK", 3), ("DT", 4), ("SW", 5), ("+", 6), ("GND", 7)):
        text(lbl, g(0, r)[0] - 1.8, g(0, r)[1], just=1)          # between the header and the left edge
    for lbl, c in (("GND", 5), ("SDA", 6), ("VIN", 7), ("SCL", 8)):
        text(lbl, g(c, 12)[0], g(c, 12)[1] + 2.9, angle=90)      # turned: 2.54 mm is too narrow
    if not THREE:
        text("DIM-", g(18, 0)[0] + 1.4, g(18, 0)[1], just=-1)        # in front of each wire entry
        text("DIM+", g(18, 2)[0] + 1.4, g(18, 2)[1], just=-1)
        y = g(16, 1)[1]                                               # arrow: wires go in from the right
        line([(56.0, y), (52.2, y)])
        line([(53.2, y - 0.6), (52.2, y), (53.2, y + 0.6)])
        for lbl, c in (("E", 15), ("B", 16), ("C", 17)):              # BC547, flat face to the USB edge
            text(lbl, g(c, 6)[0], g(c, 6)[1] - 2.7)
    text("KNOB", g(0, 2)[0] - 0.5, g(0, 2)[1] - 0.3)
    for k, s in enumerate(("R3 4k7", "R4 4k7", "R5 47")):   # standing resistors' values
        text(s, 7.3, g(0, 9)[1] + 1.3 * k, 0.8, just=-1)
    text("SHT31-D", g(9, 12)[0] - 0.4, g(7, 12)[1] + 2.9, just=-1)
    text("USB-C", g(5, 0)[0], 1.2)
    text(f"Mean Well LED controller{', 3 channels' if THREE else ''}  XIAO ESP32-C3  rev {REV}", 30.0, 36.1, 1.0, pcbnew.B_SilkS)
    text(f"GND = DIM-.  Q1{' to Q3' if THREE else ''} BC547, flat face toward the USB edge", 30.0, 38.0, 1.0, pcbnew.B_SilkS)

    pcbnew.SaveBoard(str(path), board)
    # The pour is filled by kicad-cli, whose filler knows the board's edge and hole clearances
    # (pcbnew's ZONE_FILLER in a script doesn't); the file it saves is the one DRC then checks.
    run("pcb", "drc", "--refill-zones", "--save-board", "-o", OUT / "build" / "fill.rpt", path)
    return path


# ============================================================================ checks and exports
PERFBOARD_NET = {"KA": "KNOB_A", "KB": "KNOB_B", "KSW": "KNOB_SW", "3V3": "+3V3", "SV": "SENSOR_3V3"}


def check_perfboard():
    """NETS and EXPECT against the perfboard drawing's own parts list, hole by hole. For three
    channels, only the parts both boards share, which is what the enclosure's fit rests on."""
    shared = {"U1", "J3", "J4", "R3", "R4", "R5"} if THREE else set(EXPECT)
    names = dict(PERFBOARD_NET, PWM="PWM1") if THREE else PERFBOARD_NET
    gen = HERE.parent.parent / "docs" / "images" / "gen_perfboard.py"
    argv = sys.argv
    sys.argv = [str(gen), str(OUT / "build" / "perfboard.svg")]
    try:
        parts = runpy.run_path(str(gen))["PARTS"]
    finally:
        sys.argv = argv
    bad = []
    for ref, pins in EXPECT.items():
        if ref not in shared:
            continue
        holes = {h: names.get(n, n) if n else None for h, n, _ in parts[ref]}
        if THREE and ref == "U1":
            holes.update({pins[p]: NETS["U1"][p] for p in ("6", "11")})     # D5 and D10, free on the perfboard
        if set(holes) != set(pins.values()):
            bad.append(f"  {ref}: holes {sorted(pins.values())} here, {sorted(holes)} on the perfboard")
            continue
        for pin, hole in pins.items():
            if NETS[ref].get(pin) != holes[hole]:
                bad.append(f"  {ref}.{pin} at {hole}: {NETS[ref].get(pin)} here, {holes[hole]} on the perfboard")
    missing = set(parts) - set(EXPECT) - {"W1"}      # W1 is a track on the PCB
    bad += [f"  {ref}: on the perfboard, not on the PCB" for ref in sorted(missing) if not THREE]
    assert not bad, "NETS/EXPECT differ from docs/images/gen_perfboard.py:\n" + "\n".join(bad)


def check_netlist(pin_net):
    got = {}
    for (ref, pin), net in pin_net.items():
        if ref in NETS and not net.startswith("unconnected-"):
            got[(ref, pin)] = net.lstrip("/")
    want = {(ref, pin): net for ref, pins in NETS.items() for pin, net in pins.items() if net}
    assert got == want, ("schematic netlist differs from NETS:\n"
                         + "\n".join(f"  {k}: schematic {got.get(k)}, NETS {want.get(k)}"
                                     for k in sorted(set(got) | set(want)) if got.get(k) != want.get(k)))
    print(f"netlist matches {'NETS' if THREE else 'the perfboard'}: {len(want)} connected pins, {len(set(want.values()))} nets")


def report(kind, path):
    data = json.loads(path.read_text(encoding="utf-8"))
    if kind == "erc":
        v = [x for s in data["sheets"] for x in s["violations"]]
    else:
        v = data["violations"] + data.get("unconnected_items", []) + data.get("schematic_parity", [])
    for x in v:
        print(f"  {kind} {x['severity']}: {x['type']}: {x['description']}"
              + "".join(f"\n      {i['description']}" for i in x.get("items", [])[:3]))
    return v


def project_paths():
    """The project files the checks run on: replaced in place, so a failed run must put them back."""
    return [OUT / f"{LIB}.kicad_sym", OUT / f"{LIB}.pretty", OUT / "sym-lib-table", OUT / "fp-lib-table",
            OUT / f"{NAME}.kicad_pro", OUT / f"{NAME}.kicad_prl", OUT / f"{NAME}.kicad_sch", OUT / f"{NAME}.kicad_pcb"]


def snapshot(dest):
    """Copy the current project files to dest. Returns the paths that existed."""
    shutil.rmtree(dest, ignore_errors=True)
    dest.mkdir(parents=True)
    kept = []
    for p in project_paths():
        if p.is_dir():
            shutil.copytree(p, dest / p.name)
        elif p.exists():
            shutil.copy2(p, dest / p.name)
        else:
            continue
        kept.append(p)
    return kept


def restore(saved, kept, failed):
    """Put the project files from before the run back, so they keep matching fab/ and the STEP model.
    Each failing file is moved to `failed` on the way (best effort: a file that cannot be moved is
    deleted instead), so keeping the failing project can never stop the restore."""
    try:
        shutil.rmtree(failed, ignore_errors=True)
        failed.mkdir(parents=True, exist_ok=True)
    except OSError:
        failed = None
    for p in project_paths():
        if not p.exists():
            continue
        if failed is not None:
            try:
                shutil.move(str(p), str(failed / p.name))
                continue
            except OSError:
                pass
        if p.is_dir():
            shutil.rmtree(p)
        else:
            p.unlink()
    for p in kept:
        src = saved / p.name
        if src.is_dir():
            shutil.copytree(src, p)
        else:
            shutil.copy2(src, p)


def main():
    tmp = OUT / "build"
    tmp.mkdir(parents=True, exist_ok=True)
    if THREE:
        shutil.copy2(HERE / ".gitignore", OUT / ".gitignore")
    kept = snapshot(tmp / "previous")
    try:
        sch, pcb = generate_and_check(tmp)
        staged = export(tmp, sch, pcb)
    except BaseException:                    # a failed check or export (sys.exit, assert) or an interrupted run
        restore(tmp / "previous", kept, tmp / "failed")
        print("project files restored to the last good version (the failing ones are in build/failed); "
              "fab/, the STEP model and the renders are unchanged")
        raise
    publish(staged)
    shutil.rmtree(tmp / "failed", ignore_errors=True)    # from an earlier failed run: no longer current
    print("written to", OUT)


def generate_and_check(tmp):
    pcbnew.KIID.SeedGenerator(2026)      # repeatable board UUIDs, so unchanged runs give unchanged files
    (OUT / f"{LIB}.kicad_sym").write_text(XIAO_SYM, encoding="utf-8")
    build_footprint_lib()
    (OUT / "sym-lib-table").write_text(
        f'(sym_lib_table\n\t(version 7)\n\t(lib (name "{LIB}") (type "KiCad") (uri "${{KIPRJMOD}}/{LIB}.kicad_sym") '
        f'(options "") (descr "Project parts"))\n)\n', encoding="utf-8")
    (OUT / "fp-lib-table").write_text(
        f'(fp_lib_table\n\t(version 7)\n\t(lib (name "{LIB}") (type "KiCad") (uri "${{KIPRJMOD}}/{LIB}.pretty") '
        f'(options "") (descr "Project parts"))\n)\n', encoding="utf-8")
    pro = OUT / f"{NAME}.kicad_pro"
    if not pro.exists():
        pro.write_text(json.dumps({"meta": {"filename": pro.name, "version": 3}}, indent=2), encoding="utf-8")

    check_perfboard()
    sch = build_schematic()
    run("sch", "erc", "--format", "json", "--severity-all", "-o", tmp / "erc.json", sch)
    erc = report("erc", tmp / "erc.json")
    run("sch", "export", "netlist", "--format", "kicadsexpr", "-o", tmp / "netlist.net", sch)
    netlist = read_netlist(tmp / "netlist.net")
    check_netlist(netlist[1])

    pcb = build_pcb(netlist)
    run("pcb", "drc", "--format", "json", "--severity-all", "--schematic-parity",
        "-o", tmp / "drc.json", pcb)
    drc = report("drc", tmp / "drc.json")
    print(f"ERC: {len(erc)} violations, DRC: {len(drc)} violations")
    if erc or drc:
        sys.exit("not exported: fix the ERC / DRC findings first (fab/ and the STEP model are unchanged)")
    return sch, pcb


def export(tmp, sch, pcb):
    """Write every export into build/export first; publish() moves them into place only once all
    of them succeeded, so a failed or interrupted export leaves fab/, the STEP model, the PDF and
    the renders as they were."""
    stage = tmp / "export"
    shutil.rmtree(stage, ignore_errors=True)
    fab = stage / "fab"
    (fab / "gerbers").mkdir(parents=True)
    run("pcb", "export", "gerbers", "--no-x2", "--subtract-soldermask", "--check-zones", "-o", fab / "gerbers",
        "--layers", "F.Cu,B.Cu,F.Mask,B.Mask,F.SilkS,B.SilkS,Edge.Cuts", pcb)
    run("pcb", "export", "drill", "--excellon-separate-th", "-o", str(fab / "gerbers") + "/", pcb)
    with zipfile.ZipFile(fab / f"{NAME}_gerbers.zip", "w", zipfile.ZIP_DEFLATED) as zf:
        for f in sorted((fab / "gerbers").iterdir()):
            zf.write(f, f.name)
    run("pcb", "export", "step", "--subst-models", "--force", "-o", stage / f"{NAME}.step", pcb)
    run("sch", "export", "pdf", "-o", stage / f"{NAME}_schematic.pdf", sch)
    # Renders use KiCad's default 3D settings (a fresh config folder), so a user setting that
    # hides footprints doesn't leave the parts out.
    cfg = tmp / "kicad_config"
    shutil.rmtree(cfg, ignore_errors=True)
    cfg.mkdir()
    env = dict(os.environ, KICAD_CONFIG_HOME=str(cfg))
    for name, opts in (("top", ["--side", "top"]), ("bottom", ["--side", "bottom"]),
                       ("3d", ["--rotate", "-45,0,25", "--perspective", "--zoom", "0.9"])):
        run("pcb", "render", *opts, "--quality", "high", "--width", "1600", "--height", "1100",
            "--background", "opaque", "-o", stage / f"render_{name}.png", pcb, env=env)
    return stage


def publish(stage):
    """Move the staged exports over the published ones (fab/, STEP, PDF, renders)."""
    for item in sorted(stage.iterdir()):
        dest = OUT / item.name
        if item.is_dir():
            shutil.rmtree(dest, ignore_errors=True)
            shutil.move(str(item), str(dest))
        else:
            os.replace(item, dest)
    stage.rmdir()


if __name__ == "__main__":
    main()
