"""Generate wired KiCad schematics phase_sense.kicad_sch (LM393CN) and test_tank.kicad_sch.

Usage: python gen_sch.py <output_dir>
Coordinates are given in grid units (1 g = 2.54 mm).
"""
import os
import sys
import uuid

LIB = "ih"
G = 2.54
EFF = "(effects (font (size 1.27 1.27)))"
EFFH = "(effects (font (size 1.27 1.27)) (hide yes))"


def U():
    """Return a new uuid4 string. Params: none. Returns: str."""
    return str(uuid.uuid4())


def f(v):
    """Format mm value with 4 decimals. Params: v float. Returns: str."""
    return f"{round(v, 4):g}"


def poly(*pts, fill="none"):
    """Polyline graphic in symbol coords (mm). Params: pts, fill. Returns: str."""
    p = " ".join(f"(xy {f(x)} {f(y)})" for x, y in pts)
    return f"(polyline (pts {p}) (stroke (width 0.254) (type default)) (fill (type {fill})))"


def rect(x1, y1, x2, y2, fill="none"):
    """Rectangle graphic. Params: corners (mm), fill. Returns: str."""
    return (f"(rectangle (start {f(x1)} {f(y1)}) (end {f(x2)} {f(y2)}) "
            f"(stroke (width 0.254) (type default)) (fill (type {fill})))")


def circ(x, y, r):
    """Circle graphic. Params: centre, radius (mm). Returns: str."""
    return (f"(circle (center {f(x)} {f(y)}) (radius {f(r)}) "
            f"(stroke (width 0.254) (type default)) (fill (type none)))")


def stext(s, x, y):
    """Text inside a symbol. Params: s text, x,y mm. Returns: str."""
    return f'(text "{s}" (at {f(x)} {f(y)} 0) (effects (font (size 1.524 1.524))))'


ARCS_L = [f"(arc (start 0 {a}) (mid 0.635 {a - 0.635}) (end 0 {a - 1.27}) (stroke (width 0.254) (type default)) (fill (type none)))"
          for a in (2.54, 1.27, 0, -1.27)]

# name: (ref prefix, graphics, pins[(num,name,x,y,ang,len,type)], is_power)
SYMS = {
    "R": ("R", [rect(-1.016, -2.54, 1.016, 2.54)],
          [("1", "~", 0, 3.81, 270, 1.27, "passive"), ("2", "~", 0, -3.81, 90, 1.27, "passive")], False),
    "C": ("C", [poly((-2.032, 0.762), (2.032, 0.762)), poly((-2.032, -0.762), (2.032, -0.762))],
          [("1", "~", 0, 3.81, 270, 3.048, "passive"), ("2", "~", 0, -3.81, 90, 3.048, "passive")], False),
    "L": ("L", ARCS_L, [("1", "~", 0, 3.81, 270, 1.27, "passive"), ("2", "~", 0, -3.81, 90, 1.27, "passive")], False),
    "JMP": ("JP", [circ(0, 1.27, 0.508), circ(0, -1.27, 0.508), poly((-1.27, 1.27), (-1.27, -1.27))],
            [("1", "~", 0, 3.81, 270, 2.032, "passive"), ("2", "~", 0, -3.81, 90, 2.032, "passive")], False),
    "BAT54S": ("D", [
        poly((-1.27, 3.302), (1.27, 3.302)), poly((-1.27, 1.27), (1.27, 1.27), (0, 3.302), (-1.27, 1.27), fill="outline"),
        poly((-1.27, -1.27), (1.27, -1.27)), poly((-1.27, -3.302), (1.27, -3.302), (0, -1.27), (-1.27, -3.302), fill="outline"),
        poly((0, 3.81), (0, -3.81)), poly((-2.54, 0), (0, 0))],
        [("2", "K", 0, 6.35, 270, 2.54, "passive"), ("1", "A", 0, -6.35, 90, 2.54, "passive"),
         ("3", "COM", -5.08, 0, 0, 2.54, "passive")], False),
    # LM393 DIP-8: 1 OUT1, 2 IN1-, 3 IN1+, 4 GND, 5 IN2+, 6 IN2-, 7 OUT2, 8 VCC
    "LM393": ("U", [poly((-5.08, 5.08), (5.08, 0), (-5.08, -5.08), (-5.08, 5.08), fill="background"),
                    stext("+", -3.81, 2.54), stext("-", -3.81, -2.54)],
              [("3", "IN1+", -7.62, 2.54, 0, 2.54, "input"), ("2", "IN1-", -7.62, -2.54, 0, 2.54, "input"),
               ("1", "OUT1", 7.62, 0, 180, 2.54, "open_collector"), ("8", "VCC", -2.54, 7.62, 270, 3.81, "power_in"),
               ("4", "GND", -2.54, -7.62, 90, 3.81, "power_in"), ("5", "IN2+", 0, -7.62, 90, 5.08, "input"),
               ("6", "IN2-", 2.54, -7.62, 90, 6.35, "input"), ("7", "OUT2", 2.54, 7.62, 270, 6.35, "open_collector")], False),
    "ConnL2": ("J", [rect(-2.54, 1.27, 0, -3.81, "background")],
               [("1", "1", 2.54 + 1.27, 0, 180, 3.81, "passive"), ("2", "2", 3.81, -2.54, 180, 3.81, "passive")], False),
    "ConnR2": ("J", [rect(0, 1.27, 2.54, -3.81, "background")],
               [("1", "1", -3.81, 0, 0, 3.81, "passive"), ("2", "2", -3.81, -2.54, 0, 3.81, "passive")], False),
    "ConnR4": ("J", [rect(0, 1.27, 2.54, -8.89, "background")],
               [(str(i + 1), str(i + 1), -3.81, -2.54 * i, 0, 3.81, "passive") for i in range(4)], False),
    "+3V3": ("#PWR", [poly((-0.762, 1.27), (0, 2.54), (0.762, 1.27)), poly((0, 0), (0, 2.54))],
             [("1", "+3V3", 0, 0, 90, 0, "power_in")], True),
    "+5V": ("#PWR", [poly((-0.762, 1.27), (0, 2.54), (0.762, 1.27)), poly((0, 0), (0, 2.54))],
            [("1", "+5V", 0, 0, 90, 0, "power_in")], True),
    "GND": ("#PWR", [poly((0, 0), (0, -1.27), (1.27, -1.27), (0, -2.54), (-1.27, -1.27), (0, -1.27))],
            [("1", "GND", 0, 0, 270, 0, "power_in")], True),
}


SHOW_NAMES = set()
NO_NUM = {"R", "C", "L", "JMP"}


def libsym(name):
    """Build embedded lib symbol definition. Params: name - SYMS key. Returns: str."""
    ref, gr, pins, pwr = SYMS[name]
    ps = []
    for num, pname, x, y, ang, ln, typ in pins:
        hide = " (hide yes)" if pwr else ""
        ps.append(f'(pin {typ} line (at {f(x)} {f(y)} {ang}) (length {f(ln)}){hide} '
                  f'(name "{pname}" {EFF}) (number "{num}" {EFF}))')
    show_names = name in SHOW_NAMES
    pn = "(pin_names (offset 0.508) (hide yes))" if not show_names else "(pin_names (offset 0.508))"
    pnum = "(pin_numbers (hide yes))" if pwr or name in NO_NUM else ""
    return (f'(symbol "{LIB}:{name}" {"(power) " if pwr else ""}{pnum} {pn} (exclude_from_sim no) '
            f'(in_bom {"no" if pwr else "yes"}) (on_board yes) '
            f'(property "Reference" "{ref}" (at 0 0 0) {EFFH if pwr else EFF}) (property "Value" "{name}" (at 0 0 0) {EFF}) '
            f'(property "Footprint" "" (at 0 0 0) {EFFH}) (property "Datasheet" "" (at 0 0 0) {EFFH}) '
            f'(property "Description" "" (at 0 0 0) {EFFH}) '
            f'(symbol "{name}_0_1" {" ".join(gr)}) (symbol "{name}_1_1" {" ".join(ps)}))')


def rot(px, py, a):
    """Rotate symbol-local point CCW. Params: px,py mm, a deg (0/90/180/270). Returns: (x,y)."""
    return {0: (px, py), 90: (-py, px), 180: (-px, -py), 270: (py, -px)}[a]


class Sheet:
    """Collects symbols, wires, labels and texts for one schematic sheet."""

    def __init__(self, title):
        """Create empty sheet. Params: title - title block text. Returns: None."""
        self.title, self.root = title, U()
        self.parts, self.texts, self.labels, self.nc = [], [], [], []
        self.segs, self.pins_at, self.used, self.npwr = [], [], set(), 0

    def part(self, sym, ref, val, fp, gx, gy, a=0, ref_off=(2, -1), val_off=(2, 1)):
        """Place a symbol. Params: sym key, ref, value, footprint, gx,gy grid pos, a rotation,
        ref_off/val_off grid offsets of the texts. Returns: dict pin_number -> (gx,gy) endpoint."""
        x, y = gx * G, gy * G
        self.used.add(sym)
        pwr = SYMS[sym][3]
        if pwr:
            self.npwr += 1
            ref = f"#PWR{self.npwr:02d}"
        pins = {}
        for p in SYMS[sym][2]:
            rx, ry = rot(p[2], p[3], a)
            pins[p[0]] = (round((x + rx) / G, 3), round((y - ry) / G, 3))
            self.pins_at.append(pins[p[0]])
        pu = " ".join(f'(pin "{p[0]}" (uuid "{U()}"))' for p in SYMS[sym][2])
        pa = a % 180
        rh = EFFH if pwr else "(effects (font (size 1.27 1.27)) (justify left))"
        self.parts.append(
            f'(symbol (lib_id "{LIB}:{sym}") (at {f(x)} {f(y)} {a}) (unit 1) (exclude_from_sim no) '
            f'(in_bom {"no" if pwr else "yes"}) (on_board yes) (dnp no) (uuid "{U()}") '
            f'(property "Reference" "{ref}" (at {f(x + ref_off[0] * G)} {f(y + ref_off[1] * G)} {pa}) {rh}) '
            f'(property "Value" "{val}" (at {f(x + val_off[0] * G)} {f(y + val_off[1] * G)} {pa}) '
            f'(effects (font (size 1.27 1.27)) (justify left))) '
            f'(property "Footprint" "{fp}" (at {f(x)} {f(y)} 0) {EFFH}) '
            f'(property "Datasheet" "" (at {f(x)} {f(y)} 0) {EFFH}) '
            f'(property "Description" "" (at {f(x)} {f(y)} 0) {EFFH}) {pu} '
            f'(instances (project "induction_heater" (path "/{self.root}" (reference "{ref}") (unit 1)))))')
        return pins

    def pwr(self, sym, pt, a=0):
        """Place power symbol at a grid point. Params: sym (+3V3/+5V/GND), pt (gx,gy), a rotation. Returns: None."""
        off = (-1, -2.2) if sym != "GND" else (-1, 2.6)
        if a in (90, 270):
            off = (-6, 0.4)
        self.part(sym, "", sym, "", pt[0], pt[1], a, val_off=off)

    def wire(self, *pts):
        """Orthogonal polyline wire through grid points. Params: pts (gx,gy). Returns: None."""
        for p, q in zip(pts, pts[1:]):
            self.segs.append((p, q))

    def label(self, name, pt, a=0):
        """Net label on a wire point. Params: name, pt (gx,gy), a 0 = text to the right, 180 = to the left.
        Returns: None."""
        j = "left" if a == 0 else "right"
        self.labels.append(f'(label "{name}" (at {f(pt[0] * G)} {f(pt[1] * G)} {a}) '
                           f'(effects (font (size 1.27 1.27)) (justify {j} bottom)) (uuid "{U()}"))')

    def noconn(self, pt):
        """No-connect flag. Params: pt (gx,gy). Returns: None."""
        self.nc.append(f'(no_connect (at {f(pt[0] * G)} {f(pt[1] * G)}) (uuid "{U()}"))')

    def text(self, s, gx, gy, size=1.5):
        """Free text note. Params: s, gx,gy grid, size font mm. Returns: None."""
        s = s.replace('"', "'").replace("\n", "\\n")
        self.texts.append(f'(text "{s}" (exclude_from_sim no) (at {f(gx * G)} {f(gy * G)} 0) '
                          f'(effects (font (size {size} {size})) (justify left top)) (uuid "{U()}"))')

    def _finish_wires(self):
        """Split wire segments at T points and compute junctions. Params: none. Returns: (wire sexprs, junction sexprs)."""
        pts = {p for s in self.segs for p in s} | set(self.pins_at)

        def on(p, a, b):
            """True if p lies strictly inside orthogonal segment a-b."""
            if a[0] == b[0] == p[0]:
                return min(a[1], b[1]) < p[1] < max(a[1], b[1])
            if a[1] == b[1] == p[1]:
                return min(a[0], b[0]) < p[0] < max(a[0], b[0])
            return False

        segs = []
        for a, b in self.segs:
            cuts = sorted([p for p in pts if on(p, a, b)], key=lambda p: abs(p[0] - a[0]) + abs(p[1] - a[1]))
            chain = [a] + cuts + [b]
            segs += list(zip(chain, chain[1:]))
        deg = {}
        for a, b in segs:
            deg[a] = deg.get(a, 0) + 1
            deg[b] = deg.get(b, 0) + 1
        for p in self.pins_at:
            if p in deg:
                deg[p] += 1
        wires = [f'(wire (pts (xy {f(a[0] * G)} {f(a[1] * G)}) (xy {f(b[0] * G)} {f(b[1] * G)})) '
                 f'(stroke (width 0) (type default)) (uuid "{U()}"))' for a, b in segs]
        juncs = [f'(junction (at {f(p[0] * G)} {f(p[1] * G)}) (diameter 0) (color 0 0 0 0) (uuid "{U()}"))'
                 for p, d in deg.items() if d >= 3]
        return wires, juncs

    def save(self, path):
        """Write the .kicad_sch file. Params: path. Returns: None."""
        w, j = self._finish_wires()
        lib = " ".join(libsym(n) for n in sorted(self.used))
        doc = (f'(kicad_sch (version 20250114) (generator "eeschema") (generator_version "9.0") (uuid "{self.root}") '
               f'(paper "A4") (title_block (title "{self.title}") (date "2026-11-08") (rev "1.1")) '
               f'(lib_symbols {lib}) {" ".join(j)} {" ".join(self.nc)} {" ".join(w)} {" ".join(self.labels)} '
               f'{" ".join(self.texts)} {" ".join(self.parts)} (sheet_instances (path "/" (page "1"))) (embedded_fonts no))')
        with open(path, "w", encoding="utf-8") as fh:
            fh.write(doc)


R_HV, R_S, C_S = "Resistor_SMD:R_1206_3216Metric", "Resistor_SMD:R_0805_2012Metric", "Capacitor_SMD:C_0805_2012Metric"
TB2 = "TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-2-5.08_1x02_P5.08mm_Horizontal"


def phase_sense(path):
    """Draw phase_sense sheet (differential divider + LM393CN). Params: path output. Returns: None."""
    s = Sheet("Phase sense - C_res -> LM393 -> Pico 2 W")
    j1 = s.part("ConnL2", "J1", "C_res sense (HV!)", TB2, 10, 25, ref_off=(-2, -2), val_off=(-6, 3))
    # leg A (y=25) and leg B (y=45): 4x100k horizontal chains
    legA, legB = [], []
    for i in range(4):
        legA.append(s.part("R", f"R{i + 1}", "100k", R_HV, 15 + 3 * i, 25, 90, ref_off=(-1, -2), val_off=(-1, 2)))
        legB.append(s.part("R", f"R{i + 6}", "100k", R_HV, 15 + 3 * i, 45, 90, ref_off=(-1, -2), val_off=(-1, 2)))
    s.wire(j1["1"], legA[0]["1"])
    s.wire(j1["2"], (12.5, 26), (12.5, 45), legB[0]["1"])
    # VBIAS network
    r11 = s.part("R", "R11", "10k", R_S, 22, 32.5)
    r12 = s.part("R", "R12", "10k", R_S, 22, 37.5)
    c3 = s.part("C", "C3", "100n", C_S, 18, 37.5, ref_off=(-3, -1), val_off=(-4, 1))
    s.pwr("+3V3", r11["1"])
    s.pwr("GND", r12["2"])
    s.pwr("GND", c3["2"])
    s.wire(c3["1"], (18, 35), (34, 35))
    s.wire(r11["2"], (22, 35))
    s.wire(r12["1"], (22, 35))
    s.label("VBIAS", (25, 35))
    # 680R + optional 22p to VBIAS
    c1 = s.part("C", "C1", "22p DNP", C_S, 31, 30, ref_off=(-4, -1), val_off=(-6, 1))
    r5 = s.part("R", "R5", "680R", R_S, 34, 30)
    c2 = s.part("C", "C2", "22p DNP", C_S, 31, 40, ref_off=(-4, -1), val_off=(-6, 1))
    r10 = s.part("R", "R10", "680R", R_S, 34, 40)
    for top, bot in ((c1, None), (r5, None)):
        s.wire((top["1"][0], 25), top["1"])
        s.wire(top["2"], (top["2"][0], 35))
    for p in (c2, r10):
        s.wire((p["1"][0], 35), p["1"])
        s.wire(p["2"], (p["2"][0], 45))
    # comparator
    u1 = s.part("LM393", "U1", "LM393CN", "Package_DIP:DIP-8_W7.62mm", 50, 26, ref_off=(1, -3), val_off=(1, 3.5))
    s.wire(legA[3]["2"], u1["3"])
    s.label("INP", (26, 25))
    s.wire(legB[3]["2"], (44, 45), (44, 27), u1["2"])
    s.label("INN", (26, 45))
    s.pwr("+5V", u1["8"])
    s.wire(u1["4"], u1["5"], u1["6"])
    s.pwr("GND", u1["4"])
    s.noconn(u1["7"])
    # clamps
    d1 = s.part("BAT54S", "D1", "BAT54S", "Package_TO_SOT_SMD:SOT-23", 40, 31, ref_off=(1.5, -1), val_off=(1.5, 1))
    d2 = s.part("BAT54S", "D2", "BAT54S", "Package_TO_SOT_SMD:SOT-23", 40, 51, ref_off=(1.5, -1), val_off=(1.5, 1))
    s.wire(d1["3"], (38, 25))
    s.wire(d2["3"], (38, 45))
    for d in (d1, d2):
        s.pwr("+3V3", d["2"])
        s.pwr("GND", d["1"])
    # output: open collector pull-up, hysteresis, series R
    r14 = s.part("R", "R14", "2k2", R_S, 57, 22.5, ref_off=(-4, -1), val_off=(-4, 1))
    s.pwr("+3V3", r14["1"])
    r13 = s.part("R", "R13", "220k", R_S, 50, 18, 90, ref_off=(-1, -2), val_off=(-1, 2))
    r15 = s.part("R", "R15", "33R", R_S, 62, 26, 90, ref_off=(-1, 1.5), val_off=(-1, 2.7))
    s.wire(u1["1"], r15["1"])
    s.wire(r14["2"], (57, 26))
    s.wire((55, 26), (55, 18), r13["2"])
    s.wire(r13["1"], (42, 18), (42, 25))
    s.label("CMP_OUT", (58, 26))
    c4 = s.part("C", "C4", "100n", C_S, 61, 21, ref_off=(1.5, -1), val_off=(1.5, 1))
    s.pwr("+5V", c4["1"])
    s.pwr("GND", c4["2"])
    # Pico connector: 1 PHASE_OUT, 2 GND, 3 +3V3, 4 +5V
    j2 = s.part("ConnR4", "J2", "to Pico 2 W (PHASE/GND/3V3/5V)",
                "Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical", 72, 30, ref_off=(0, -2), val_off=(0, 5.5))
    s.wire(r15["2"], (64.5, 26), (64.5, 30), j2["1"])
    s.label("PHASE_OUT", (65, 30))
    for pin, sym in (("2", "GND"), ("3", "+3V3"), ("4", "+5V")):
        end = (j2[pin][0] - 3, j2[pin][1])
        s.wire(j2[pin], end)
        s.pwr(sym, end, 270 if sym == "GND" else 90)
    s.text("Differential sense of V across C_res. 4x100k (1206, 200 V each) : 680R = 1:590 -> 600 Vpk = +-1 V.\n"
           "Both legs referenced to VBIAS 1.65 V; matched 0.1 % resistors cancel the half-bridge common-mode step.\n"
           "LM393CN at 5 V (input CM range 0..3.5 V), open-collector output pulled up to 3.3 V -> Pico GPIO4.\n"
           "R13 220k = ~10 mV hysteresis. FW delay compensation for LM393 ~400 ns (set on web page).\n"
           "Test tank (~50 Vpk): R1 = 33k, R2-R4 = 0R (same for R6, R7-R9) -> ~1:50.\n"
           "!! NOT ISOLATED: Pico GND = power GND. >= 8 mm creepage around R1-R4, R6-R9, J1. Debug via USB isolator.",
           10, 58)
    s.save(path)


def test_tank(path):
    """Draw low-power series RLC test tank sheet. Params: path output. Returns: None."""
    s = Sheet("Test tank - low power series LC")
    j3 = s.part("ConnL2", "J3", "from half-bridge", TB2, 10, 25, ref_off=(-2, -2), val_off=(-6, 3))
    l1 = s.part("L", "L1", "47uH 5A", "Inductor_THT:L_Radial_D12.0mm_P5.00mm_Fastron_11P", 18, 25, 90,
                ref_off=(-1, -2), val_off=(-2, 2))
    c5 = s.part("C", "C5", "100n MKP 250V", "Capacitor_THT:C_Rect_L18.0mm_W8.0mm_P15.00mm_FKS3_FKP3", 25, 28.5, ref_off=(-3, -1), val_off=(-8, 1))
    jp1 = s.part("JMP", "JP1", "+22n step", "Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical", 31, 27.5)
    c6 = s.part("C", "C6", "22n MKP 250V", "Capacitor_THT:C_Rect_L13.0mm_W6.0mm_P10.00mm_FKS3_FKP3", 31, 30.5, ref_off=(1.5, -0.5), val_off=(1.5, 0.7))
    r15 = s.part("R", "R15", "4R7 25W", "Resistor_THT:R_Axial_Power_L38.0mm_W9.0mm_P40.64mm", 22, 33.5,
                 ref_off=(-4, -1), val_off=(-5, 1))
    j4 = s.part("ConnR2", "J4", "to phase_sense J1", TB2, 42, 25, ref_off=(0, -2), val_off=(0, 3))
    s.wire(j3["1"], l1["1"])
    s.wire(l1["2"], j4["1"])
    s.label("CRES_A", (33, 25))
    s.wire((25, 25), c5["1"])
    s.wire((31, 25), jp1["1"])
    s.wire(c5["2"], (25, 32))
    s.wire(r15["1"], (39, 32), (39, 26), j4["2"])
    s.label("CRES_B", (34, 32))
    s.pwr("GND", r15["2"])
    s.wire(j3["2"], (13, 26), (13, 28))
    s.pwr("GND", (13, 28))
    s.text("Series RLC on the 100 V MOSFET half-bridge (C5 also blocks DC).\n"
           "L 47uH + C 100n -> f0 ~ 73 kHz, Z0 ~ 22 ohm, R 4.7 ohm -> Q ~ 4.6.\n"
           "Vbus 12 V current-limited: I ~ 1.6 A pk, P(R15) ~ 6 W, V(C5) ~ 35 V pk.\n"
           "JP1 closed = +22n -> f0 ~ 66 kHz (PLL tracking step test). Sweep starts ABOVE f0.\n"
           "Real-heating variant: hand-wound coil 15-20 turns D 30 mm (~5 uH) + C 1 uF, insert steel bolt.", 10, 42)
    s.save(path)


def _arc(x0, a, d):
    """Coil arc segment. Params: x0 base x, a start y, d bulge direction (+1 right/-1 left). Returns: str."""
    return (f"(arc (start {f(x0)} {f(a)}) (mid {f(x0 + d * 0.635)} {f(a - 0.635)}) (end {f(x0)} {f(a - 1.27)}) "
            f"(stroke (width 0.254) (type default)) (fill (type none)))")


SYMS["XFMR"] = ("T", [_arc(-2.54, a, 1) for a in (2.54, 1.27, 0, -1.27)] +
                [_arc(2.54, a, -1) for a in (2.54, 1.27, 0, -1.27)] +
                [poly((-0.508, 2.54), (-0.508, -2.54)), poly((0.508, 2.54), (0.508, -2.54)),
                 "(circle (center -3.302 2.286) (radius 0.254) (stroke (width 0) (type default)) (fill (type outline)))",
                 "(circle (center 3.302 2.286) (radius 0.254) (stroke (width 0) (type default)) (fill (type outline)))"],
                [("1", "P1", -5.08, 2.54, 0, 2.54, "passive"), ("2", "P2", -5.08, -2.54, 0, 2.54, "passive"),
                 ("3", "S1", 5.08, 2.54, 180, 2.54, "passive"), ("4", "S2", 5.08, -2.54, 180, 2.54, "passive")], False)


def comparator_out(s):
    """Shared LM393 output stage + Pico connector (U1 at grid 50,26). Params: s Sheet. Returns: U1 pin dict."""
    u1 = s.part("LM393", "U1", "LM393CN", "Package_DIP:DIP-8_W7.62mm", 50, 26, ref_off=(1, -3), val_off=(1, 3.5))
    s.pwr("+5V", u1["8"])
    s.wire(u1["4"], u1["5"], u1["6"])
    s.pwr("GND", u1["4"])
    s.noconn(u1["7"])
    r14 = s.part("R", "R14", "2k2", R_S, 57, 22.5, ref_off=(-4, -1), val_off=(-4, 1))
    s.pwr("+3V3", r14["1"])
    r13 = s.part("R", "R13", "220k", R_S, 50, 18, 90, ref_off=(-1, -2), val_off=(-1, 2))
    r15 = s.part("R", "R15", "33R", R_S, 62, 26, 90, ref_off=(-1, 1.5), val_off=(-1, 2.7))
    s.wire(u1["1"], r15["1"])
    s.wire(r14["2"], (57, 26))
    s.wire((55, 26), (55, 18), r13["2"])
    s.wire(r13["1"], (42, 18), (42, 25))
    s.label("CMP_OUT", (58, 26))
    c4 = s.part("C", "C4", "100n", C_S, 61, 21, ref_off=(1.5, -1), val_off=(1.5, 1))
    s.pwr("+5V", c4["1"])
    s.pwr("GND", c4["2"])
    j2 = s.part("ConnR4", "J2", "to Pico 2 W (PHASE/GND/3V3/5V)",
                "Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical", 72, 30, ref_off=(0, -2), val_off=(0, 5.5))
    s.wire(r15["2"], (64.5, 26), (64.5, 30), j2["1"])
    s.label("PHASE_OUT", (65, 30))
    for pin, sym in (("2", "GND"), ("3", "+3V3"), ("4", "+5V")):
        end = (j2[pin][0] - 3, j2[pin][1])
        s.wire(j2[pin], end)
        s.pwr(sym, end, 270 if sym == "GND" else 90)
    return u1


def phase_sense_ct(path):
    """Draw phase sense with current transformer input (burden + bias) and LM393CN. Params: path. Returns: None."""
    s = Sheet("Phase sense - primary current CT -> LM393 -> Pico 2 W")
    j1 = s.part("ConnL2", "J1", "from CT1 (test_tank J4)", TB2, 10, 25, ref_off=(-2, -2), val_off=(-7, 3))
    r1 = s.part("R", "R1", "22R 0.5W burden", R_HV, 16, 28.5, ref_off=(1.5, -1), val_off=(1.5, 1))
    r2 = s.part("R", "R2", "1k", R_S, 22, 25, 90, ref_off=(-1, -2), val_off=(-1, 2))
    s.wire(j1["1"], r2["1"])
    s.wire((16, 25), r1["1"])
    s.wire(j1["2"], (13, 26), (13, 40), (44, 40))
    s.wire(r1["2"], (16, 40))
    s.label("CT_A", (17, 25))
    s.label("VBIAS", (30, 40))
    r11 = s.part("R", "R11", "10k", R_S, 28, 37.5)
    r12 = s.part("R", "R12", "10k", R_S, 28, 42.5)
    c3 = s.part("C", "C3", "100n", C_S, 25, 42.5, ref_off=(-3, -1), val_off=(-4, 1))
    s.pwr("+3V3", r11["1"])
    s.wire(r11["2"], (28, 40))
    s.wire((28, 40), r12["1"])
    s.pwr("GND", r12["2"])
    s.wire((25, 40), c3["1"])
    s.pwr("GND", c3["2"])
    u1 = comparator_out(s)
    s.wire(r2["2"], u1["3"])
    s.label("INP", (36, 25))
    r3 = s.part("R", "R3", "1k", R_S, 44, 33.5, ref_off=(1.5, -1), val_off=(1.5, 1))
    s.wire(u1["2"], (44, 27), r3["1"])
    s.wire(r3["2"], (44, 40))
    s.label("INN", (45, 27))
    d1 = s.part("BAT54S", "D1", "BAT54S", "Package_TO_SOT_SMD:SOT-23", 40, 31, ref_off=(1.5, -1), val_off=(1.5, 1))
    s.wire(d1["3"], (38, 25))
    s.pwr("+3V3", d1["2"])
    s.pwr("GND", d1["1"])
    s.text("Primary current sense: CT1 1:100 on the half-bridge output lead (in test_tank).\n"
           "Burden R1 22R referenced to VBIAS 1.65 V: 1.6 A pk primary -> 16 mA -> +-0.35 V on IN+.\n"
           "Up to ~7 A pk primary before D1 clamps (keep R1 >= 0.5 W). Isolated - no HV on this board.\n"
           "LM393CN at 5 V, open-collector output pulled up to 3.3 V -> Pico GPIO4. R13 = ~15 mV hysteresis.\n"
           "Firmware: phase ref = 0 deg (CT), delay comp ~400 ns for LM393; swap CT wires or set invert = 1\n"
           "if theta reads ~180 deg off.", 10, 52)
    s.save(path)


def test_tank_lclr(path):
    """Draw low-power LCLR test tank: Cb + Ls -> 10:1 transformer -> parallel LC, CT on primary. Params: path. Returns: None."""
    s = Sheet("Test tank - LCLR, 10:1 matching transformer, parallel LC")
    j3 = s.part("ConnL2", "J3", "from half-bridge", TB2, 10, 25, ref_off=(-2, -2), val_off=(-6, 3))
    cb = s.part("C", "C1", "2u2 DC block", "Capacitor_THT:C_Rect_L26.5mm_W8.5mm_P22.50mm_MKS4",
                15, 25, 90, ref_off=(-1, -3), val_off=(-2.5, -2))
    ls = s.part("L", "L1", "Ls 47uH", "Inductor_THT:L_Radial_D12.0mm_P5.00mm_Fastron_11P", 20, 25, 90,
                ref_off=(-1, -3), val_off=(-1.5, -2))
    ct = s.part("XFMR", "CT1", "CT 1:100", "", 26, 26, ref_off=(-1, -4.5), val_off=(-1.5, -3.5))
    t1 = s.part("XFMR", "T1", "10:1 (20 t : 2 t)", "", 34, 31, ref_off=(-11, 0.2), val_off=(-11, 1.4))
    j4 = s.part("ConnR2", "J4", "CT out -> phase_sense J1", TB2, 40, 25, ref_off=(0, -2), val_off=(0, 3))
    cw = s.part("C", "C2", "Cw 4u4 MKP", "", 42, 33.5, ref_off=(1.5, -1), val_off=(1.5, 1))
    lw = s.part("L", "L2", "Lw 1.2uH", "", 50, 33.5, ref_off=(1.5, -1), val_off=(1.5, 1))
    jp = s.part("JMP", "JP1", "load", "Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical",
                58, 31.5, ref_off=(1.5, -1), val_off=(1.5, 1))
    rl = s.part("R", "R1", "0R1 5W", "", 58, 34.5, ref_off=(1.5, -0.5), val_off=(1.5, 1))
    s.wire(j3["1"], cb["1"])
    s.wire(cb["2"], ls["1"])
    s.wire(ls["2"], ct["1"])
    s.wire(ct["2"], (24, 30), t1["1"])
    s.wire(t1["2"], (32, 34))
    s.pwr("GND", (32, 34))
    s.wire(j3["2"], (13, 26), (13, 28))
    s.pwr("GND", (13, 28))
    s.wire(ct["3"], j4["1"])
    s.wire(ct["4"], (37, 27), (37, 26), j4["2"])
    s.wire(t1["3"], (58, 30))
    s.wire(t1["4"], (37, 32), (37, 37), (58, 37))
    s.wire((42, 30), cw["1"])
    s.wire(cw["2"], (42, 37))
    s.wire((50, 30), lw["1"])
    s.wire(lw["2"], (50, 37))
    s.wire(rl["2"], (58, 37))
    s.label("HB_OUT", (12, 25))
    s.label("TANK_A", (44, 30))
    s.label("TANK_B", (44, 37))
    s.text("LCLR: half-bridge -> C1 (DC block) -> Ls -> T1 10:1 -> parallel Cw || Lw (secondary current 10x).\n"
           "Lw 1.2 uH (~6 t, D 30 mm, thick wire) + Cw 4.4 uF -> f0 ~ 69 kHz.  Reflected to primary: Lw' 120 uH, Cw' 44 nF.\n"
           "Ls 47 uH keeps the bridge load inductive (ZVS) and limits harmonic current into Cw.\n"
           "Load: steel bolt in Lw (real heating) or JP1 + R1 0.1 ohm across the tank.\n"
           "Start with Vbus 12-24 V, current-limited; sweep from ABOVE f0 (firmware f max 120 kHz).\n"
           "CT1 secondary -> phase_sense J1 (firmware phase ref = 0 deg).", 10, 44)
    s.save(path)


if __name__ == "__main__":
    out = sys.argv[1]
    phase_sense_ct(os.path.join(out, "phase_sense.kicad_sch"))
    test_tank_lclr(os.path.join(out, "test_tank.kicad_sch"))
    print("ok")
