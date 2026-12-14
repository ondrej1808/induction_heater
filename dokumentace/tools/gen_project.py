"""Generate the hierarchical KiCad project induction_heater_demo_final (FINAL_DEMO, as built 2026-12-13).

Root sheet with five blocks connected by sheet pins:
  control.kicad_sch  - Pico 1 + ESP32 MiniKit (UART SCPI bridge), 7805, buttons, LCD shield
  driver.kicad_sch   - 2EDL half-bridge gate driver board (no gate resistors, C4/C6 not fitted)
  power.kicad_sch    - IGW25N120H3 half-bridge, snubbers, split-cap divider, shunt R16 under C5||C11
  tank.kicad_sch     - ETD44 28:10 transformer primary (VS-VSC) + secondary parallel LC tank
  phase.kicad_sch    - shunt -> LM393 phase comparator (R13 1M, 2x 1N5819 clamp) -> Pico GP4

Usage: python tools/gen_project.py <project_dir>
All coordinates in grid units (1 = 2.54 mm); half-grid values are allowed.
"""
import json
import os
import sys
import uuid

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kisch  # noqa: E402
import gen_demo  # noqa: E402,F401  (registers the 3-unit LM393 symbol)
from gen_demo import lm393  # noqa: E402
from kisch import SYMS, SHOW_NAMES, NO_NUM, Sheet, rect, poly, circ, stext, f, G  # noqa: E402

PROJECT = "induction_heater_demo_final"
DATE = "2026-12-13"
REV = "FINAL_DEMO"
R_S, C_S = "Resistor_SMD:R_0805_2012Metric", "Capacitor_SMD:C_0805_2012Metric"
W = 0.254  # stroke


# ----------------------------------------------------------------------------- symbols
def _pwr(name):
    """Register an arrow-style power symbol. Params: name net name. Returns: None."""
    SYMS[name] = ("#PWR", [poly((-0.762, 1.27), (0, 2.54), (0.762, 1.27)), poly((0, 0), (0, 2.54))],
                  [("1", name, 0, 0, 90, 0, "power_in")], True)


for _n in ("+15V", "+HV"):
    _pwr(_n)


def ic(name, left, right, half_w, ref="U"):
    """Register a rectangular IC symbol with visible pin names. Params: name, left/right lists from the
    top of (num, pin name[, type]) or None for a gap, half_w body half width mm, ref prefix. Returns: None."""
    n = max(len(left), len(right), 1)
    pins = []
    for side, lst in ((-1, left), (1, right)):
        for i, p in enumerate(lst):
            if p:
                typ = p[2] if len(p) > 2 else "bidirectional"
                pins.append((p[0], p[1], side * (half_w + 2.54), -2.54 * i, 0 if side < 0 else 180, 2.54, typ))
    SYMS[name] = (ref, [rect(-half_w, 2.54, half_w, -2.54 * n, "background")], pins, False)
    SHOW_NAMES.add(name)


def header(name, n, right=False):
    """Register a 1xN pin header numbered n..1 from the top (pin 1 at the bottom).
    Params: name, n pin count, right True = pins on the right side. Returns: None."""
    x0, x1, px, ang = (-2.54, 0, 2.54, 180) if right else (0, 2.54, -2.54, 0)
    SYMS[name] = ("J", [rect(x0, 1.27, x1, -2.54 * (n - 1) - 1.27, "background")],
                  [(str(n - i), str(n - i), px, -2.54 * i, ang, 2.54, "passive") for i in range(n)], False)


SYMS["IGBT"] = ("Q", [circ(0.635, 0, 3.0), poly((-2.54, 0), (-1.27, 0)), poly((-1.27, 1.778), (-1.27, -1.778)),
                      poly((-0.508, 1.778), (-0.508, -1.778)), poly((-0.508, 0.889), (2.54, 2.54)),
                      poly((-0.508, -0.889), (2.54, -2.54)),
                      poly((1.6, -1.6), (2.2, -2.4), (1.2, -2.3), (1.6, -1.6), fill="outline")],
                [("1", "G", -5.08, 0, 0, 2.54, "input"), ("2", "C", 2.54, 5.08, 270, 2.54, "passive"),
                 ("3", "E", 2.54, -5.08, 90, 2.54, "passive")], False)
_TRI_UP = poly((-1.27, -1.27), (1.27, -1.27), (0, 1.27), (-1.27, -1.27), fill="outline")
_DPINS = [("1", "K", 0, 3.81, 270, 2.54, "passive"), ("2", "A", 0, -3.81, 90, 2.54, "passive")]
SYMS["DV"] = ("D", [_TRI_UP, poly((-1.27, 1.27), (1.27, 1.27))], _DPINS, False)
SYMS["DZV"] = ("D", [_TRI_UP, poly((-1.778, 1.778), (-1.27, 1.27), (1.27, 1.27), (1.778, 0.762))], _DPINS, False)
SYMS["DSV"] = ("D", [_TRI_UP, poly((-1.778, 0.762), (-1.778, 1.27), (1.778, 1.27), (1.778, 1.778))], _DPINS, False)
SYMS["DSH"] = ("D", [poly((-1.27, 1.27), (-1.27, -1.27), (1.27, 0), (-1.27, 1.27), fill="outline"),
                     poly((0.762, 1.778), (1.27, 1.778), (1.27, -1.778), (1.778, -1.778))],
               [("1", "K", 3.81, 0, 180, 2.54, "passive"), ("2", "A", -3.81, 0, 0, 2.54, "passive")], False)
SYMS["CP"] = ("C", [poly((-2.032, 0.762), (2.032, 0.762)), rect(-2.032, -0.508, 2.032, -1.016, "outline"),
                    poly((-1.524, 1.778), (-0.508, 1.778)), poly((-1.016, 2.286), (-1.016, 1.27))],
              [("1", "~", 0, 3.81, 270, 3.048, "passive"), ("2", "~", 0, -3.81, 90, 2.794, "passive")], False)
SYMS["FUSE"] = ("F", [rect(-2.54, 0.889, 2.54, -0.889), poly((-2.54, 0), (2.54, 0))],
                [("1", "~", -3.81, 0, 0, 1.27, "passive"), ("2", "~", 3.81, 0, 180, 1.27, "passive")], False)
SYMS["TERM"] = ("J", [circ(0, 0, 1.016), poly((-0.635, -0.635), (0.635, 0.635))],
                [("1", "1", 2.54, 0, 180, 1.524, "passive")], False)
SYMS["TP"] = ("TP", [circ(0, 1.778, 0.762)], [("1", "1", 0, 0, 90, 1.016, "passive")], False)
SYMS["SW"] = ("SW", [circ(-1.27, 0, 0.508), circ(1.27, 0, 0.508), poly((-1.27, 0.508), (1.524, 1.778)),
                     poly((0, 1.27), (0, 2.286)), poly((-0.762, 2.286), (0.762, 2.286))],
              [("1", "~", -3.81, 0, 0, 2.032, "passive"), ("2", "~", 3.81, 0, 180, 2.032, "passive")], False)
_arcs = []
for _i in range(6):
    a = 3.81 - 1.27 * _i
    _arcs.append(f"(arc (start -2.54 {f(a)}) (mid -3.175 {f(a - 0.635)}) (end -2.54 {f(a - 1.27)}) "
                 f"(stroke (width {W}) (type default)) (fill (type none)))")
    _arcs.append(f"(arc (start 2.54 {f(a)}) (mid 3.175 {f(a - 0.635)}) (end 2.54 {f(a - 1.27)}) "
                 f"(stroke (width {W}) (type default)) (fill (type none)))")
SYMS["TRAFO"] = ("T", _arcs + [poly((-0.635, 4.318), (-0.635, -4.318)), poly((0.635, 4.318), (0.635, -4.318)),
                               poly((-5.08, 3.81), (-2.54, 3.81)), poly((-5.08, -3.81), (-2.54, -3.81)),
                               poly((5.08, 3.81), (2.54, 3.81)), poly((5.08, -3.81), (2.54, -3.81)),
                               circ(-1.651, 4.318, 0.35), circ(1.651, 4.318, 0.35)],
                 [("1", "P1", -7.62, 3.81, 0, 2.54, "passive"), ("2", "P2", -7.62, -3.81, 0, 2.54, "passive"),
                  ("3", "S1", 7.62, 3.81, 180, 2.54, "passive"), ("4", "S2", 7.62, -3.81, 180, 2.54, "passive")],
                 False)
SYMS["REG"] = ("U", [rect(-5.08, 2.54, 5.08, -2.54, "background"), stext("IN", -3.0, 0), stext("OUT", 2.7, 0)],
               [("1", "IN", -7.62, 0, 0, 2.54, "power_in"), ("3", "OUT", 7.62, 0, 180, 2.54, "power_out"),
                ("2", "GND", 0, -5.08, 90, 2.54, "power_in")], False)
NO_NUM.update({"CP", "DV", "DZV", "DSV", "DSH", "FUSE", "TERM", "TP", "TRAFO", "IGBT", "SW", "REG"})

ic("2EDL", [("1", "VDD", "power_in"), ("2", "HIN", "input"), ("3", "LIN", "input"), ("4", "GND", "power_in")],
   [("8", "VB"), None, None, ("6", "VS"), None, ("7", "HO", "output"), ("5", "LO", "output")], 7.62)
ic("PICO", [("1", "GP0"), ("2", "GP1"), None, ("4", "GP2"), ("5", "GP3"), ("6", "GP4"), None,
            ("9", "GP6"), ("10", "GP7"), ("11", "GP8"), ("12", "GP9"), ("14", "GP10"), ("15", "GP11"),
            ("16", "GP12"), ("17", "GP13"), None, ("19", "GP14"), ("20", "GP15")],
   [("36", "3V3_OUT", "power_out"), None, ("39", "VSYS", "power_in"), ("40", "VBUS", "passive"), None,
    ("34", "GP28"), ("32", "GP27"), ("31", "GP26"), None, ("29", "GP22"), ("27", "GP21"), ("26", "GP20"),
    None, None, None, None, None, ("38", "GND", "power_in")], 12.7)
ic("ESP32", [("IO16", "IO16"), ("IO17", "IO17"), None, ("TXD", "TXD0"), ("RXD", "RXD0")],
   [("VCC", "VCC", "power_in"), None, ("GND", "GND", "power_in"), None, ("3V3", "3V3", "passive"),
    ("RST", "RST")], 7.62)
ic("LCD", [("RS", "RS"), ("WR", "WR"), ("CS", "CS"), ("RST", "RST"), None]
   + [(f"D{i}", f"D{i}") for i in range(8)] + [None, None, ("RD", "RD", "passive"), ("3V3", "3V3", "power_in"), None,
                                               ("GND", "GND", "power_in")], [], 5.08, "J")
header("HDR5L", 5)
header("HDR4R", 4, right=True)


# ----------------------------------------------------------------------------- sheet helpers
class PSheet(Sheet):
    """kisch Sheet with hierarchical labels, stubs and project-correct symbol instances."""

    def __init__(self, title, heading):
        """Params: title - title block text, heading - big text at top-left. Returns: None."""
        super().__init__(title)
        self.hl = []
        self.text(heading, 5, 6, 2.5)

    def hlabel(self, name, pt, shape="bidirectional", a=0):
        """Hierarchical label. Params: name, pt grid, shape input/output/bidirectional/passive,
        a 0 = text right of pt, 180 = text left. Returns: None."""
        j = "left" if a == 0 else "right"
        self.hl.append(f'(hierarchical_label "{name}" (shape {shape}) (at {f(pt[0] * G)} {f(pt[1] * G)} {a}) '
                       f'(effects (font (size 1.27 1.27)) (justify {j})) (uuid "{uuid.uuid4()}"))')

    def stub(self, pin, name, d, kind="label", shape="bidirectional"):
        """Horizontal wire of d grid from a pin ended by a label. Params: pin point, name, d (+ right / - left),
        kind label/hier, shape. Returns: end point."""
        end = (pin[0] + d, pin[1])
        self.wire(pin, end)
        if kind == "hier":
            self.hlabel(name, end, shape, 0 if d > 0 else 180)
        else:
            self.label(name, end, 0 if d < 0 else 180)
        return end

    def rail(self, pin, sym, d):
        """Horizontal wire of d grid from a pin to an upright power symbol. Params: pin, sym, d. Returns: None."""
        end = (pin[0] + d, pin[1])
        self.wire(pin, end)
        self.pwr(sym, end)

    def render(self, inst_path, page):
        """Build the file text. Params: inst_path symbol instance path, page number. Returns: str."""
        w, j = self._finish_wires()
        lib = " ".join(kisch.libsym(n) for n in sorted(self.used))
        parts = " ".join(self.parts).replace(f'(project "induction_heater" (path "/{self.root}"',
                                             f'(project "{PROJECT}" (path "{inst_path}"')
        return (f'(kicad_sch (version 20250114) (generator "eeschema") (generator_version "9.0") '
                f'(uuid "{self.root}") (paper "A4") (title_block (title "{self.title}") (date "{DATE}") '
                f'(rev "{REV}") (company "Induction heater DEMO")) '
                f'(lib_symbols {lib}) {" ".join(j)} {" ".join(self.nc)} {" ".join(w)} {" ".join(self.labels)} '
                f'{" ".join(self.hl)} {" ".join(self.texts)} {parts} (embedded_fonts no))')


def vpart(s, sym, ref, val, x, y, fp="", side=1):
    """Vertical 2-pin part, ref/value beside it. Params: s sheet, sym, ref, val, x, y grid, fp footprint,
    side 1 = texts right, -1 = texts left. Returns: pin dict."""
    if side > 0:
        return s.part(sym, ref, val, fp, x, y, 0, ref_off=(1.2, -0.4), val_off=(1.2, 0.6))
    n = max(len(ref), len(val)) * 0.47 + 1.2
    return s.part(sym, ref, val, fp, x, y, 0, ref_off=(-n, -0.4), val_off=(-n, 0.6))


def hpart(s, sym, ref, val, x, y, fp=""):
    """Horizontal 2-pin part (rot 90), ref above, value below. Params: s, sym, ref, val, x, y, fp.
    Returns: (left pin, right pin)."""
    p = s.part(sym, ref, val, fp, x, y, 90, ref_off=(-1, -1.3), val_off=(-1, 1.5))
    a, b = p["1"], p["2"]
    return (a, b) if a[0] < b[0] else (b, a)


# ----------------------------------------------------------------------------- POWER
def power():
    """Half-bridge power stage as built (source: induction_heater_igbt_power.kicad_sch). Returns: PSheet."""
    s = PSheet("FINAL_DEMO - power stage (IGBT half-bridge)", "POWER STAGE")
    TOP, BOT, VS = 14, 50, 32
    j1 = s.part("TERM", "J1", "+DC", "", 5, TOP, ref_off=(-0.8, -1.4), val_off=(0.8, -1.4))
    j4 = s.part("TERM", "J4", "-DC", "", 5, BOT, ref_off=(-0.8, -1.4), val_off=(0.8, -1.4))
    f2 = s.part("FUSE", "F2", "Fuse", "", 10, TOP, ref_off=(-1, -1.4), val_off=(-1, 1.5))
    s.wire(j1["1"], f2["1"])
    s.wire(f2["2"], (96, TOP))
    s.wire(j4["1"], (92, BOT))
    s.pwr("+HV", (14, TOP))
    s.pwr("GND", (9, BOT))
    for i, (ref, val) in enumerate((("C3", "330u"), ("C8", "330u"), ("C9", "330u"), ("C10", "330u"))):
        x = 17 + 5 * i
        c = vpart(s, "CP", ref, val, x, 32)
        s.wire((x, TOP), c["1"])
        s.wire(c["2"], (x, BOT))
    c6 = vpart(s, "C", "C6", "100n Y", 37, 32)
    s.wire((37, TOP), c6["1"])
    s.wire(c6["2"], (37, BOT))
    prev = (43, TOP)
    for ref, y in zip(("R1", "R7", "R3", "R5"), (18, 26, 34, 42)):
        r = vpart(s, "R", ref, "220k", 43, y)
        s.wire(prev, r["1"])
        prev = r["2"]
    s.wire(prev, (43, BOT))
    s.text("bulk 4x 330u", 16, 40, 1.27)
    s.text("bleeder 4x 220k", 41, 46.5, 1.27)
    q1 = s.part("IGBT", "Q1", "IGW25N120H3", "Package_TO_SOT_THT:TO-247-3_Vertical", 58, 23,
                ref_off=(2.0, -1.0), val_off=(2.0, 0.0))
    q2 = s.part("IGBT", "Q2", "IGW25N120H3", "Package_TO_SOT_THT:TO-247-3_Vertical", 58, 41,
                ref_off=(2.0, -1.0), val_off=(2.0, 0.0))
    s.wire(q1["2"], (59, TOP))
    s.wire(q1["3"], (59, VS), q2["2"])
    s.wire(q2["3"], (59, BOT))
    s.stub(q1["1"], "HO", -6, "hier", "input")
    s.stub(q2["1"], "LO", -6, "hier", "input")
    d7 = vpart(s, "DZV", "D7", "BZV55C16", 53, 27.5, side=-1)
    d8 = vpart(s, "DZV", "D8", "BZV55C16", 53, 45.5, side=-1)
    s.wire((53, 23), d7["1"])
    s.wire(d7["2"], (53, VS))
    s.wire((53, 41), d8["1"])
    s.wire(d8["2"], (53, BOT))
    s.wire((48, VS), (53, VS), (59, VS))
    s.hlabel("VS", (48, VS), "output", 180)
    r2 = vpart(s, "R", "R2", "10R 3W", 66, 19)
    c1 = vpart(s, "C", "C1", "2n2 1kV", 66, 27)
    s.wire((66, TOP), r2["1"])
    s.wire(r2["2"], c1["1"])
    s.wire(c1["2"], (66, VS))
    c2 = vpart(s, "C", "C2", "2n2 1kV", 66, 37)
    r4 = vpart(s, "R", "R4", "10R 3W", 66, 45)
    s.wire((66, VS), c2["1"])
    s.wire(c2["2"], r4["1"])
    s.wire(r4["2"], (66, BOT))
    d1 = vpart(s, "DV", "D1", "HUR10120", 74, 23)
    d2 = vpart(s, "DV", "D2", "HUR10120", 74, 41)
    s.wire((74, TOP), d1["1"])
    s.wire(d1["2"], (74, VS))
    s.wire((74, VS), d2["1"])
    s.wire(d2["2"], (74, BOT))
    s.wire((59, VS), (74, VS), (80, VS))
    s.hlabel("VS", (80, VS), "output", 0)
    s.text("snubbers", 64, 33.2, 1.27)
    NODE = 45
    c4 = vpart(s, "C", "C4", "2u2 630V", 88, 22)
    c7 = vpart(s, "C", "C7", "2u2 630V", 96, 22)
    c5 = vpart(s, "C", "C5", "2u2 630V", 88, 38)
    c11 = vpart(s, "C", "C11", "2u2 630V", 96, 38)
    for c, x in ((c4, 88), (c7, 96)):
        s.wire((x, TOP), c["1"])
        s.wire(c["2"], (x, 30))
    for c, x in ((c5, 88), (c11, 96)):
        s.wire((x, 30), c["1"])
        s.wire(c["2"], (x, NODE))
    s.wire((88, 30), (96, 30), (101, 30))
    s.hlabel("VSC", (101, 30), "output", 0)
    s.wire((88, NODE), (92, NODE), (96, NODE), (101, NODE))
    s.hlabel("SHUNT", (101, NODE), "output", 0)
    r16 = vpart(s, "R", "R16", "80m", 92, 47.5)
    s.wire((92, NODE), r16["1"])
    s.wire(r16["2"], (92, BOT))
    s.text("divider C4||C7 / C5||C11", 85, 33.2, 1.27)
    s.text("Rev FINAL_DEMO: R16 (80 mOhm) moved from the VS output into the GND return of C5 || C11;\\n"
           "SHUNT = i_prim / 2 + bus ripple -> phase sense.  VS / VSC -> transformer primary (terminals J6 / J5).\\n"
           "Gates driven straight from the 2EDL board (no gate resistors fitted); D7 / D8 clamp G-E.\\n"
           "Snubber loss P = C U^2 f per resistor: 1.4 W at 90 V / 77 kHz.  For 325 V: 1 nF 2 kV FKP + 10R >= 5 W.",
           5, 54, 1.27)
    return s


# ----------------------------------------------------------------------------- DRIVER
def driver():
    """2EDL gate-driver board as built (C4, C6 and gate resistors not fitted). Returns: PSheet."""
    s = PSheet("FINAL_DEMO - gate driver board (2EDL)", "GATE DRIVER")
    j4 = s.part("HDR4R", "J4", "from control", "Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical",
                10, 20, ref_off=(-1.6, -2.2), val_off=(-1.6, -1.4))
    s.rail(j4["4"], "+15V", 3)
    s.stub(j4["3"], "HIN", 6, "hier", "input")
    s.stub(j4["2"], "LIN", 6, "hier", "input")
    s.wire(j4["1"], (14, 23))
    s.pwr("GND", (14, 23))
    u1 = s.part("2EDL", "U1", "2EDL05I06", "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm", 46, 20,
                ref_off=(-3, -2.2), val_off=(-3, -1.4))
    vdd = u1["1"]
    s.wire(vdd, (34, 20))
    s.pwr("+15V", (34, 20))
    c3 = vpart(s, "C", "C3", "100n", 34, 23.5, side=-1)
    s.wire((34, 20), c3["1"])
    s.pwr("GND", c3["2"])
    s.stub(u1["2"], "HIN", -4)
    s.stub(u1["3"], "LIN", -4)
    s.wire(u1["4"], (40, 23), (40, 24))
    s.pwr("GND", (40, 24))
    c5 = vpart(s, "CP", "C5", "4u7 35V", 55, 21.5)
    s.wire(u1["8"], (55, 20))
    s.wire(c5["1"], (55, 20))
    s.wire(u1["6"], (55, 23), (64, 23))
    s.label("VS", (64, 23), 180)
    s.stub(u1["7"], "HO", 14)
    s.stub(u1["5"], "LO", 14)
    # test points
    for i, (ref, val, net) in enumerate((("TP3", "V_HO", "HO"), ("TP4", "V_S", "VS"), ("TP5", "V_LO", "LO"),
                                        ("TP1", "V_SHUNT", "SHUNT"))):
        y = 34 + 2.5 * i
        tp = s.part("TP", ref, val, "TestPoint:TestPoint_Pad_D1.5mm", 50, y, 90,
                    ref_off=(-9, 0.0), val_off=(-6, 0.0))
        s.stub(tp["1"], net, 4)
    tp2 = s.part("TP", "TP2", "GND", "TestPoint:TestPoint_Pad_D1.5mm", 50, 44, 90,
                 ref_off=(-9, 0.0), val_off=(-6, 0.0))
    s.wire(tp2["1"], (52, 44))
    s.pwr("GND", (52, 44))
    s.text("test points", 44, 31.5, 1.27)
    j3 = s.part("HDR5L", "J3", "to power board", "Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Vertical",
                94, 20, ref_off=(-0.6, -2.2), val_off=(-0.6, -1.4))
    s.stub(j3["5"], "HO", -7, "hier", "output")
    s.stub(j3["4"], "VS", -7, "hier", "bidirectional")
    s.stub(j3["3"], "LO", -7, "hier", "output")
    s.stub(j3["2"], "SHUNT", -7, "hier", "input")
    s.wire(j3["1"], (90, 24), (90, 25))
    s.pwr("GND", (90, 25))
    s.text("2EDL: VDD = +15V (lab PSU 14.5 V), integrated bootstrap diode, C5 = bootstrap capacitor VB-VS.\\n"
           "HO / LO drive the IGBT gates directly over the J3 cable - no gate resistors fitted.\\n"
           "Not fitted: C4 4u7 and C6 100n on VDD (only C3 100n).  SHUNT on J3 goes to test point TP1 only.",
           5, 52, 1.27)
    return s


# ----------------------------------------------------------------------------- TANK
def tank():
    """ETD44 transformer primary/secondary + parallel LC tank. Returns: PSheet."""
    s = PSheet("FINAL_DEMO - transformer + LC work tank", "TRANSFORMER + TANK")
    t1 = s.part("TRAFO", "T1", "ETD44 N87 28:10", "", 34, 26, ref_off=(-2.5, -3.6), val_off=(-2.5, -2.8))
    s.wire((20, 20), (28, 20), (28, 24.5), t1["1"])
    s.wire((20, 32), (28, 32), (28, 27.5), t1["2"])
    s.hlabel("VS", (20, 20), "input", 180)
    s.hlabel("VSC", (20, 32), "input", 180)
    s.text("primary 28 t\\nLp ~2.5 mH\\n(J6 VS / J5 VSC)", 21, 34, 1.27)
    s.text("secondary 10 t (heavy leads)", 36, 36, 1.27)
    TT, TB = 18, 34
    s.wire(t1["3"], (42, 24.5), (42, TT), (70, TT))
    s.wire(t1["4"], (42, 27.5), (42, TB), (70, TB))
    for ref, x in (("C20", 50), ("C21", 57)):
        c = vpart(s, "C", ref, "2u2 MKP", x, 26)
        s.wire((x, TT), c["1"])
        s.wire(c["2"], (x, TB))
    lw = vpart(s, "L", "L1", "work coil ~1 uH", 70, 23.5)
    rw = vpart(s, "R", "R20", "workpiece loss", 70, 29.5)
    s.wire(lw["2"], rw["1"])
    s.wire(rw["2"], (70, TB))
    s.wire((70, TT), lw["1"])
    s.text("C_tank = 4.4 uF", 50, 35.5, 1.27)
    s.text("Parallel tank 4.4 uF || ~1 uH (ring-down 2026-12-12): empty coil f0 = 77.4 kHz, Q ~ 18;\\n"
           "with rod f0 = 74.8 kHz, Q ~ 4.4.  PLL lock at theta 40 deg ~ 78.6 kHz, P ~ 0.0066 * U_bus^2.\\n"
           "Tank current ~100 A peak at 325 V bus - MKP capacitors and coil leads must carry it.",
           5, 44, 1.27)
    return s


# ----------------------------------------------------------------------------- PHASE SENSE
def phase():
    """LM393 phase comparator as built (R13 1M, 2x 1N5819 clamp). Returns: PSheet."""
    s = PSheet("FINAL_DEMO - phase sense (LM393)", "PHASE SENSE")
    s.hlabel("SHUNT", (6, 20), "input", 180)
    c5l, c5r = hpart(s, "C", "C5", "100n", 12, 20, C_S)
    s.wire((6, 20), c5l)
    r4l, r4r = hpart(s, "R", "R4", "1k", 23, 20, R_S)
    s.wire(c5r, r4l)
    r2 = vpart(s, "R", "R2", "10k", 17, 26)
    s.wire((17, 20), r2["1"])
    s.wire(r2["2"], (17, 38))
    ua = lm393(s, 1, 44, 21, ref_off=(-1, -3.6), val_off=(-1, 3.4))
    s.wire(r4r, ua["3"])
    s.label("INP", (31, 20))
    d3 = vpart(s, "DSV", "D3", "1N5819", 29, 15.5)
    d4 = vpart(s, "DSV", "D4", "1N5819", 29, 24.5)
    s.pwr("+3V3", d3["1"])
    s.wire(d3["2"], (29, 20), d4["1"])
    s.pwr("GND", d4["2"])
    r13l, r13r = hpart(s, "R", "R13", "1M", 42, 13, R_S)
    s.wire((35, 20), (35, 13), r13l)
    s.wire(r13r, (50, 13), (50, 21))
    s.wire(ua["2"], (38, 22), (38, 28.5))
    r3 = vpart(s, "R", "R3", "1k", 38, 30)
    s.wire(r3["2"], (38, 38))
    s.label("INN", (38.5, 22))
    r11 = vpart(s, "R", "R11", "10k", 9, 34.5, side=-1)
    r12 = vpart(s, "R", "R12", "10k", 9, 41.5, side=-1)
    s.pwr("+3V3", r11["1"])
    s.wire(r11["2"], (9, 38), r12["1"])
    s.pwr("GND", r12["2"])
    c3 = vpart(s, "C", "C3", "100n", 13, 41.5)
    s.wire((13, 38), c3["1"])
    s.pwr("GND", c3["2"])
    s.wire((9, 38), (38, 38))
    s.label("VBIAS", (22, 38))
    r14 = vpart(s, "R", "R14", "2k2", 54, 16)
    s.pwr("+3V3", r14["1"])
    s.wire(r14["2"], (54, 21))
    r15l, r15r = hpart(s, "R", "R15", "33R", 60, 21, R_S)
    s.wire(ua["1"], r15l)
    s.wire(r15r, (68, 21))
    s.hlabel("PHASE", (68, 21), "output", 0)
    up = lm393(s, 3, 84, 21, ref_off=(1.6, -0.4), val_off=(1.6, 0.6))
    s.pwr("+5V", up["8"])
    s.pwr("GND", up["4"])
    c4 = vpart(s, "C", "C4", "100n", 92, 21)
    s.pwr("+5V", c4["1"])
    s.pwr("GND", c4["2"])
    ub = lm393(s, 2, 84, 36, ref_off=(-1, -3.6), val_off=(-1, 3.4))
    s.wire(ub["5"], (79, 35), (79, 37))
    s.wire(ub["6"], (79, 37), (79, 38))
    s.pwr("GND", (79, 38))
    s.noconn(ub["1"] if "1" in ub else ub["7"])
    s.text("unused, inputs to GND", 81, 40.5, 1.27)
    s.text("R16 shunt (power sheet) is AC-coupled by C5 onto VBIAS (R2 10k is required) -> R4 1k -> IN+;  IN- = VBIAS via R3.\\n"
           "R13 = 1 MOhm: hysteresis offset 1.6 V * 11k / 1M ~ 17 mV (220k gave 73 mV and the comparator latched low).\\n"
           "D3 / D4 (1N5819) clamp IN+ to -0.3 .. 3.6 V.  LM393 at +5 V (7805), open collector pulled to 3.3 V by R14.\\n"
           "The shunt carries 2nd / 3rd harmonics > fundamental -> 2 edges per period; firmware keeps the first edge\\n"
           "after HS-on and drops samples > 120 deg (delay_ns 580, invert 0, ref 0).  Upgrade path: current transformer.",
           5, 48, 1.27)
    return s


# ----------------------------------------------------------------------------- CONTROL
def control():
    """Pico 1 + ESP32 bridge + 7805 supply + buttons + LCD shield. Returns: PSheet."""
    s = PSheet("FINAL_DEMO - control (Pico 1 + ESP32)", "CONTROL")
    p = s.part("PICO", "U1", "Raspberry Pi Pico (RP2040)", "", 36, 12, ref_off=(-6, -2.2), val_off=(-6, -1.4))
    s.stub(p["1"], "UART_TX", -6)
    s.stub(p["2"], "UART_RX", -6)
    s.stub(p["4"], "HIN", -8, "hier", "output")
    s.stub(p["5"], "LIN", -8, "hier", "output")
    s.stub(p["6"], "PHASE", -8, "hier", "input")
    for i, n in enumerate(("9", "10", "11", "12", "14", "15", "16", "17")):
        s.stub(p[n], f"LCD_D{i}", -6)
    s.stub(p["19"], "LCD_RST", -6)
    s.stub(p["20"], "BTN_MORE", -6)
    s.rail(p["36"], "+3V3", 3)
    s.stub(p["39"], "VSYS", 6)
    s.noconn(p["40"])
    for n, lab in (("34", "LCD_CS"), ("32", "LCD_WR"), ("31", "LCD_RS"), ("29", "BTN_LESS"), ("27", "BTN_STOP"),
                   ("26", "BTN_START")):
        s.stub(p[n], lab, 6)
    s.wire(p["38"], (45, p["38"][1]))
    s.pwr("GND", (45, p["38"][1]))
    e = s.part("ESP32", "U2", "ESP32 MiniKit (WROOM-32)", "", 84, 12, ref_off=(-4, -2.2), val_off=(-4, -1.4))
    s.rail(e["VCC"], "+5V", 3)
    s.wire(e["GND"], (e["GND"][0] + 3, e["GND"][1]))
    s.pwr("GND", (e["GND"][0] + 3, e["GND"][1]))
    s.stub(e["IO16"], "UART_TX", -6)
    s.stub(e["IO17"], "UART_RX", -6)
    for k in ("3V3", "RST", "TXD", "RXD"):
        s.noconn(e[k])
    s.text("UART0 115200 8N1, 3.3 V logic:\\n"
           "Pico GP0 (pin 1) TX -> ESP32 IO16 RX2\\n"
           "Pico GP1 (pin 2) RX <- ESP32 IO17 TX2\\n"
           "GND - GND;  ESP32 VCC from +5 V,\\n"
           "the two 3V3 rails are NOT tied.\\n"
           "ESP32: Wi-Fi TCP 5025 <-> UART2 (heater.local),\\n"
           "client lost -> sends OUTP OFF.", 74, 20, 1.27)
    lcd = s.part("LCD", "J2", "2.4in ILI9341 shield", "", 92, 36, ref_off=(-2, -2.2), val_off=(-2, -1.4))
    for k, lab in [("RS", "LCD_RS"), ("WR", "LCD_WR"), ("CS", "LCD_CS"), ("RST", "LCD_RST")] + \
            [(f"D{i}", f"LCD_D{i}") for i in range(8)]:
        s.stub(lcd[k], lab, -6)
    rd, v3 = lcd["RD"], lcd["3V3"]
    s.wire(rd, (rd[0] - 3, rd[1]), (v3[0] - 3, v3[1]), v3)
    s.pwr("+3V3", (rd[0] - 3, rd[1]))
    s.wire(lcd["GND"], (lcd["GND"][0] - 3, lcd["GND"][1]))
    s.pwr("GND", (lcd["GND"][0] - 3, lcd["GND"][1]))
    for i, (ref, val, lab) in enumerate((("SW1", "START", "BTN_START"), ("SW2", "STOP", "BTN_STOP"),
                                         ("SW3", "LESS (theta +5)", "BTN_LESS"),
                                         ("SW4", "MORE (theta -5)", "BTN_MORE"))):
        y = 36 + 4 * i
        sw = s.part("SW", ref, val, "Button_Switch_THT:SW_PUSH_6mm", 62, y, ref_off=(-1.6, -1.6),
                    val_off=(0.4, -1.6))
        s.stub(sw["1"], lab, -6)
        s.wire(sw["2"], (72, y))
        s.pwr("GND", (72, y))
    reg = s.part("REG", "U3", "7805", "Package_TO_SOT_THT:TO-220-3_Vertical", 16, 40,
                 ref_off=(-2, -2.2), val_off=(0.4, -2.2))
    s.wire((6, 40), reg["1"])
    s.pwr("+15V", (6, 40))
    s.pwr("GND", reg["2"])
    c1 = vpart(s, "C", "C1", "330n", 9, 43.5)
    s.wire((9, 40), c1["1"])
    s.pwr("GND", c1["2"])
    c2 = vpart(s, "CP", "C2", "10u", 24, 43.5)
    s.wire(reg["3"], (28, 40))
    s.wire((24, 40), c2["1"])
    s.pwr("GND", c2["2"])
    s.pwr("+5V", (28, 40))
    d2 = s.part("DSH", "D2", "1N5819", "Diode_THT:D_DO-41_SOD81_P10.16mm_Horizontal", 33, 40,
                ref_off=(-1, -1.4), val_off=(-1.4, 1.5))
    s.wire((28, 40), d2["2"])
    s.wire(d2["1"], (42, 40))
    s.label("VSYS", (42, 40), 180)
    s.text("+15V = gate driver supply (lab PSU 14.5 V).  7805 on heatsink -> +5 V: ESP32, LM393, Pico VSYS via D2.\\n"
           "D2 blocks back-feed when the Pico USB is plugged in (USB only with the power stage OFF).\\n"
           "Buttons to GND, internal pull-ups; STOP held at power-up = touch calibration.\\n"
           "LCD D0..D7 = GP6..GP13 (PIO); RS / WR / CS on ADC pins GP26..28 (resistive touch); RD -> 3V3.",
           5, 53, 1.27)
    return s


# ----------------------------------------------------------------------------- ROOT
def sheet_block(name, fname, x, y, w, h, left, right, page, root_uuid):
    """Build a hierarchical sheet symbol. Params: name, fname, x,y,w,h grid, left/right lists of
    (pin name, shape) from the top (None = gap), page, root_uuid. Returns: (sexpr, pin dict, sheet uuid)."""
    su = str(uuid.uuid4())
    pins, pts = [], {}
    for side, lst in (("L", left), ("R", right)):
        for i, p in enumerate(lst):
            if not p:
                continue
            nm, shape = p
            px = x if side == "L" else x + w
            py = y + 2 + i
            a, j = (180, "left") if side == "L" else (0, "right")
            pins.append(f'(pin "{nm}" {shape} (at {f(px * G)} {f(py * G)} {a}) '
                        f'(effects (font (size 1.27 1.27)) (justify {j})) (uuid "{uuid.uuid4()}"))')
            pts[(side, nm)] = (px, py)
    sx = (f'(sheet (at {f(x * G)} {f(y * G)}) (size {f(w * G)} {f(h * G)}) (exclude_from_sim no) (in_bom yes) '
          f'(on_board yes) (dnp no) (fields_autoplaced yes) (stroke (width 0.1524) (type solid)) '
          f'(fill (color 255 255 225 1.0000)) (uuid "{su}") '
          f'(property "Sheetname" "{name}" (at {f(x * G)} {f(y * G - 0.7)} 0) '
          f'(effects (font (size 1.5 1.5) (bold yes)) (justify left bottom))) '
          f'(property "Sheetfile" "{fname}" (at {f(x * G)} {f((y + h) * G + 0.6)} 0) '
          f'(effects (font (size 1.27 1.27)) (justify left top))) {" ".join(pins)} '
          f'(instances (project "{PROJECT}" (path "/{root_uuid}" (page "{page}")))))')
    return sx, pts, su


def main(out):
    """Write the whole project. Params: out project directory. Returns: None."""
    root = str(uuid.uuid4())
    blocks = [
        ("Control", "control.kicad_sch", control, 6, 14, 18, 8,
         [], [("HIN", "output"), ("LIN", "output"), None, ("PHASE", "input")]),
        ("Gate driver", "driver.kicad_sch", driver, 38, 14, 18, 8,
         [("HIN", "input"), ("LIN", "input"), None, ("SHUNT", "input")],
         [("HO", "output"), ("LO", "output"), ("VS", "bidirectional")]),
        ("Power stage", "power.kicad_sch", power, 70, 14, 18, 8,
         [("HO", "input"), ("LO", "input"), ("VS", "output")],
         [("VS", "output"), ("VSC", "output"), None, ("SHUNT", "output")]),
        ("Transformer + tank", "tank.kicad_sch", tank, 98, 14, 14, 6,
         [("VS", "input"), ("VSC", "input")], []),
        ("Phase sense", "phase.kicad_sch", phase, 38, 34, 18, 6,
         [("PHASE", "output")], [("SHUNT", "input")]),
    ]
    sx, pts = [], {}
    for page, (name, fname, fn, x, y, w, h, left, right) in enumerate(blocks, start=2):
        sh, pp, su = sheet_block(name, fname, x, y, w, h, left, right, page, root)
        sx.append(sh)
        pts[name] = pp
        s = fn()
        with open(os.path.join(out, fname), "w", encoding="utf-8") as fh:
            fh.write(s.render(f"/{root}/{su}", page))
        main.used = getattr(main, "used", set()) | s.used
    P = pts
    wires = []

    def w(*q):
        """Root wire polyline. Params: q grid points. Returns: None."""
        for a, b in zip(q, q[1:]):
            wires.append(f'(wire (pts (xy {f(a[0] * G)} {f(a[1] * G)}) (xy {f(b[0] * G)} {f(b[1] * G)})) '
                         f'(stroke (width 0) (type default)) (uuid "{uuid.uuid4()}"))')

    c, d, pw, t, ph = (P["Control"], P["Gate driver"], P["Power stage"], P["Transformer + tank"], P["Phase sense"])
    w(c[("R", "HIN")], d[("L", "HIN")])
    w(c[("R", "LIN")], d[("L", "LIN")])
    w(d[("R", "HO")], pw[("L", "HO")])
    w(d[("R", "LO")], pw[("L", "LO")])
    w(d[("R", "VS")], pw[("L", "VS")])
    w(pw[("R", "VS")], t[("L", "VS")])
    w(pw[("R", "VSC")], t[("L", "VSC")])
    sh_r = pw[("R", "SHUNT")]
    w(sh_r, (sh_r[0] + 3, sh_r[1]), (sh_r[0] + 3, 44), (60, 44), (60, ph[("R", "SHUNT")][1]), ph[("R", "SHUNT")])
    w((36, d[("L", "SHUNT")][1]), d[("L", "SHUNT")])
    w((36, d[("L", "SHUNT")][1]), (36, 30), (60, 30), (60, ph[("R", "SHUNT")][1]))
    juncs = [f'(junction (at {f(60 * G)} {f(ph[("R", "SHUNT")][1] * G)}) (diameter 0) (color 0 0 0 0) '
             f'(uuid "{uuid.uuid4()}"))']
    w(ph[("L", "PHASE")], (30, ph[("L", "PHASE")][1]), (30, c[("R", "PHASE")][1]), c[("R", "PHASE")])
    notes = [
        ("INDUCTION HEATER - FINAL_DEMO (as built, 2026-12-13)", 6, 5, 2.5),
        ("PLL-controlled half-bridge induction heater. Variac -> MOT 1:1 -> bridge -> 4x 330u -> IGBT half-bridge\n"
         "(IGW25N120H3) -> ETD44 28:10 -> parallel LC tank 4.4 uF || ~1 uH. Phase of the bridge current is sensed on\n"
         "R16 under the bottom divider caps, squared by an LM393 and timed by the Pico PIO; the PI loop holds theta.\n"
         "ESP32 = Wi-Fi SCPI bridge (galvanic isolation for the notebook).  Sheets: 2 Control, 3 Driver, 4 Power,\n"
         "5 Tank, 6 Phase sense.", 6, 47, 1.27),
    ]
    tx = [f'(text "{n.replace(chr(10), chr(92) + "n")}" (exclude_from_sim no) (at {f(x * G)} {f(y * G)} 0) '
          f'(effects (font (size {sz} {sz})) (justify left top)) (uuid "{uuid.uuid4()}"))' for n, x, y, sz in notes]
    doc = (f'(kicad_sch (version 20250114) (generator "eeschema") (generator_version "9.0") (uuid "{root}") '
           f'(paper "A4") (title_block (title "Induction heater FINAL_DEMO - block diagram") (date "{DATE}") '
           f'(rev "{REV}") (company "Induction heater DEMO")) (lib_symbols) {" ".join(juncs)} {" ".join(wires)} '
           f'{" ".join(tx)} {" ".join(sx)} (sheet_instances (path "/" (page "1"))) (embedded_fonts no))')
    with open(os.path.join(out, f"{PROJECT}.kicad_sch"), "w", encoding="utf-8") as fh:
        fh.write(doc)
    # symbol library + tables + project
    lib = " ".join(kisch.libsym(n).replace(f'(symbol "{kisch.LIB}:', '(symbol "', 1) for n in sorted(main.used))
    with open(os.path.join(out, "ih.kicad_sym"), "w", encoding="utf-8") as fh:
        fh.write(f'(kicad_symbol_lib (version 20241209) (generator "gen_project") (generator_version "9.0") {lib})')
    with open(os.path.join(out, "sym-lib-table"), "w", encoding="utf-8") as fh:
        fh.write('(sym_lib_table (version 7) (lib (name "ih") (type "KiCad") (uri "${KIPRJMOD}/ih.kicad_sym") '
                 '(options "") (descr "induction heater project symbols")))\n')
    pro = {"meta": {"filename": f"{PROJECT}.kicad_pro", "version": 3},
           "sheets": [[root, "Root"]], "schematic": {"legacy_lib_dir": "", "legacy_lib_list": []},
           "erc": {"rule_severities": {"power_pin_not_driven": "ignore"}}}
    with open(os.path.join(out, f"{PROJECT}.kicad_pro"), "w", encoding="utf-8") as fh:
        json.dump(pro, fh, indent=2)


if __name__ == "__main__":
    main(sys.argv[1])
    print("ok")
