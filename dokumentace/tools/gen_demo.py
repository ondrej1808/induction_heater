"""Generate hardware/demo1_tank_phase.kicad_sch: DEMO 1 test tank (LCLR, 10:1, Lw 1 uH || Cw 4u4)
with a ground-side current shunt instead of a current transformer, plus the LM393 phase comparator
(drawn as a proper dual comparator: unit A used, unit B parked, unit C = power) on ONE sheet.

Usage: python tools/gen_demo.py <out.kicad_sch>
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kisch  # noqa: E402
from kisch import SYMS, Sheet, poly, rect, stext, f, EFF, EFFH, LIB  # noqa: E402

R_S, C_S = "Resistor_SMD:R_0805_2012Metric", "Capacitor_SMD:C_0805_2012Metric"
TB2 = "TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-2-5.08_1x02_P5.08mm_Horizontal"

TRI = [poly((-5.08, 5.08), (5.08, 0), (-5.08, -5.08), (-5.08, 5.08), fill="background"),
       stext("+", -3.81, 2.54), stext("-", -3.81, -2.54)]
UNITS = {  # unit number: (graphics, pins)
    1: (TRI, [("3", "+", -7.62, 2.54, 0, 2.54, "input"), ("2", "-", -7.62, -2.54, 0, 2.54, "input"),
              ("1", "~", 7.62, 0, 180, 2.54, "open_collector")]),
    2: (TRI, [("5", "+", -7.62, 2.54, 0, 2.54, "input"), ("6", "-", -7.62, -2.54, 0, 2.54, "input"),
              ("7", "~", 7.62, 0, 180, 2.54, "open_collector")]),
    3: ([rect(-2.54, 3.81, 2.54, -3.81, "background")],
        [("8", "V+", 0, 7.62, 270, 3.81, "power_in"), ("4", "V-", 0, -7.62, 90, 3.81, "power_in")]),
}
for u, (gr, pins) in UNITS.items():
    SYMS[f"_LM393_{u}"] = ("U", gr, pins, False)

_orig_libsym = kisch.libsym


def libsym(name):
    """Emit lib symbol; the dual comparator is a 3-unit symbol. Params: name - SYMS key. Returns: str."""
    if name != "LM393D":
        return _orig_libsym(name)
    subs = []
    for u, (gr, pins) in UNITS.items():
        ps = " ".join(f'(pin {t} line (at {f(x)} {f(y)} {a}) (length {f(ln)}) (name "{n}" {EFF}) (number "{num}" {EFF}))'
                      for num, n, x, y, a, ln, t in pins)
        subs.append(f'(symbol "LM393D_{u}_1" {" ".join(gr)} {ps})')
    return (f'(symbol "{LIB}:LM393D" (pin_names (offset 0.254)) (exclude_from_sim no) (in_bom yes) (on_board yes) '
            f'(property "Reference" "U" (at 0 0 0) {EFF}) (property "Value" "LM393" (at 0 0 0) {EFF}) '
            f'(property "Footprint" "" (at 0 0 0) {EFFH}) (property "Datasheet" "" (at 0 0 0) {EFFH}) '
            f'(property "Description" "dual comparator" (at 0 0 0) {EFFH}) {" ".join(subs)})')


kisch.libsym = libsym


def _h(p):
    """Half-grid point -> kisch grid point. Params: p (x, y) in 1.27 mm units. Returns: tuple in 2.54 mm units."""
    return (p[0] / 2, p[1] / 2)


class HSheet(Sheet):
    """Sheet addressed in 1.27 mm half-grid units (all coordinates and returned pins)."""

    def part(self, sym, ref, val, fp, gx, gy, a=0, ref_off=(2, -1), val_off=(2, 1)):
        """Place symbol at half-grid pos. Params: as Sheet.part. Returns: pin dict in half-grid units."""
        pins = super().part(sym, ref, val, fp, gx / 2, gy / 2, a, _h(ref_off), _h(val_off))
        return {k: (round(v[0] * 2, 3), round(v[1] * 2, 3)) for k, v in pins.items()}

    def wire(self, *pts):
        """Wire through half-grid points. Params: pts. Returns: None."""
        super().wire(*[_h(p) for p in pts])

    def label(self, name, pt):
        """Net label. Params: name, pt half-grid. Returns: None."""
        super().label(name, _h(pt))

    def noconn(self, pt):
        """No-connect flag. Params: pt half-grid. Returns: None."""
        super().noconn(_h(pt))

    def text(self, s, gx, gy, size=1.5):
        """Free text. Params: s, gx,gy half-grid, size mm. Returns: None."""
        super().text(s, gx / 2, gy / 2, size)

    def pwr(self, sym, pt, a=0):
        """Power symbol at half-grid point. Params: sym, pt, a. Returns: None."""
        off = (-1, -2.2) if sym != "GND" else (-1, 2.6)
        if a in (90, 270):
            off = (-3, 0.4) if a == 90 else (-3.5, 0.4)
        Sheet.part(self, sym, "", sym, "", pt[0] / 2, pt[1] / 2, a, val_off=off)


def lm393(s, unit, gx, gy, **kw):
    """Place one unit of the dual LM393 (ref U1). Params: s Sheet, unit 1..3, gx,gy grid, kw text offsets.
    Returns: dict pin -> grid point."""
    pins = s.part(f"_LM393_{unit}", "U1", "LM393CN", "Package_DIP:DIP-8_W7.62mm", gx, gy, **kw)
    s.used.discard(f"_LM393_{unit}")
    s.used.add("LM393D")
    s.parts[-1] = s.parts[-1].replace(f"{LIB}:_LM393_{unit}", f"{LIB}:LM393D").replace("(unit 1)", f"(unit {unit})")
    return pins


def main(path):
    """Draw the combined DEMO 1 sheet. Params: path - output file. Returns: None."""
    s = HSheet("DEMO 1 - test tank (LCLR 10:1, 1uH || 4u4) + shunt phase sense (LM393)")

    # ---------------- test tank ----------------
    s.text("TEST TANK", 10, 12, 2.5)
    j3 = s.part("ConnL2", "J3", "from half-bridge", TB2, 10, 25, ref_off=(-4, -4), val_off=(-14, 7))
    c1 = s.part("C", "C1", "2u2 DC block", "", 22, 25, 90, ref_off=(-2, -6), val_off=(-5, -4))
    l1 = s.part("L", "L1", "Ls 47uH", "", 34, 25, 90, ref_off=(-2, -6), val_off=(-3, -4))
    t1 = s.part("XFMR", "T1", "10:1", "", 46, 27, ref_off=(-2, -9), val_off=(-2, -7))
    rsh = s.part("R", "R_SH", "0R1 1W shunt (low L)", "", 42, 32, ref_off=(3, -1), val_off=(3, 2))
    cw = s.part("C", "C2", "Cw 4u4 MKP", "", 60, 30, ref_off=(3, -1), val_off=(3, 2))
    lw = s.part("L", "L2", "Lw 1uH", "", 70, 30, ref_off=(3, -1), val_off=(3, 2))
    jp = s.part("JMP", "JP1", "load", "", 82, 28, ref_off=(3, -1), val_off=(3, 2))
    rl = s.part("R", "R1", "0R1 5W", "", 82, 34, ref_off=(3, -1), val_off=(3, 2))
    s.wire(j3["1"], c1["1"])
    s.wire(c1["2"], l1["1"])
    s.wire(l1["2"], t1["1"])
    s.wire(t1["2"], rsh["1"])
    s.pwr("GND", rsh["2"])
    s.wire(j3["2"], (13, 31))
    s.pwr("GND", (13, 31))
    s.wire((42, 29), (36, 29))
    s.label("SHUNT", (36, 29))
    s.wire(t1["3"], (82, 25))
    s.wire(t1["4"], (52, 29), (52, 40), (82, 40))
    s.wire((60, 25), cw["1"])
    s.wire(cw["2"], (60, 40))
    s.wire((70, 25), lw["1"])
    s.wire(lw["2"], (70, 40))
    s.wire(jp["2"], rl["1"])
    s.wire(rl["2"], (82, 40))
    s.label("TANK_A", (62, 25))
    s.label("TANK_B", (62, 40))
    s.text("f0 = 1/(2 pi sqrt(1uH * 4.4uF)) ~ 76 kHz.  Reflected to primary: Lw' 100 uH, Cw' 44 nF.\n"
           "Ls-Cw' zero-phase point ~134 kHz -> firmware f min 50 kHz / f max 110 kHz, sweep from above.\n"
           "R_SH in the GND return of T1 primary: V = I_primary * 0.1 ohm (1 A -> 100 mV), in phase\n"
           "with the current -> firmware phase ref = 0 deg. Use a low-inductance shunt (SMD/metal film,\n"
           "e.g. 10x 1R parallel), NOT wirewound. DEMO 1 only: no isolation, 12 V / 3 A lab supply.", 10, 44)

    # ---------------- phase comparator ----------------
    s.text("PHASE SENSE  (shunt -> LM393 -> Pico GP4)", 10, 58, 2.5)
    s.wire((18, 68), (23, 68))
    s.label("SHUNT", (18, 68))
    c5 = s.part("C", "C5", "100n", C_S, 26, 68, 90, ref_off=(-1, -3), val_off=(-1.5, -2))
    r4 = s.part("R", "R4", "1k", R_S, 38, 68, 90, ref_off=(-1, -3), val_off=(-1, -2))
    r2 = s.part("R", "R2", "10k", R_S, 32, 72, ref_off=(1.5, -1), val_off=(1.5, 1))
    s.wire(c5["2"], r4["1"])
    s.wire((32, 68), r2["1"])
    s.wire(r2["2"], (32, 96))
    ua = lm393(s, 1, 56, 70, ref_off=(1, -4), val_off=(1, 4.5))
    s.wire(r4["2"], ua["3"])
    s.label("INP", (43, 68))
    r3 = s.part("R", "R3", "1k", R_S, 50, 77, ref_off=(1.5, -1), val_off=(1.5, 1))
    s.wire(ua["2"], r3["1"])
    s.wire(r3["2"], (50, 96))
    s.label("INN", (50, 73))
    d1 = s.part("BAT54S", "D1", "BAT54S", "Package_TO_SOT_SMD:SOT-23", 46, 82, ref_off=(1.5, -1), val_off=(1.5, 1))
    s.wire(d1["3"], (42, 82), (42, 68))
    s.pwr("+3V3", d1["2"])
    s.pwr("GND", d1["1"])
    # VBIAS 1.65 V
    r11 = s.part("R", "R11", "10k", R_S, 24, 93, ref_off=(-4.5, -1), val_off=(-4.5, 1))
    r12 = s.part("R", "R12", "10k", R_S, 24, 99, ref_off=(-4.5, -1), val_off=(-4.5, 1))
    c3 = s.part("C", "C3", "100n", C_S, 18, 99, ref_off=(-4.5, -1), val_off=(-4.5, 1))
    s.pwr("+3V3", r11["1"])
    s.pwr("GND", r12["2"])
    s.pwr("GND", c3["2"])
    s.wire(c3["1"], (18, 96), (50, 96))
    s.wire(r11["2"], r12["1"])
    s.label("VBIAS", (34, 96))
    # hysteresis + output
    r13 = s.part("R", "R13", "220k", R_S, 56, 62, 90, ref_off=(-6, -2), val_off=(2, -2))
    s.wire((47, 68), (47, 62), r13["1"])
    s.wire(r13["2"], (64, 62), (64, 70))
    r14 = s.part("R", "R14", "2k2", R_S, 69, 66, ref_off=(1.5, -1), val_off=(1.5, 1))
    s.pwr("+3V3", r14["1"])
    s.wire(r14["2"], (69, 70))
    r15 = s.part("R", "R15", "33R", R_S, 78, 70, 90, ref_off=(-1, -3), val_off=(-1, 2.5))
    s.wire(ua["1"], r15["1"])
    s.label("CMP_OUT", (63, 70))
    j2 = s.part("ConnR4", "J2", "to Pico: GP4 / GND / 3V3 / VBUS", "Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical",
                100, 70, ref_off=(0, -3), val_off=(-4, 11))
    s.wire(r15["2"], j2["1"])
    s.label("PHASE", (84, 70))
    for pin, sym in (("2", "GND"), ("3", "+3V3"), ("4", "+5V")):
        end = (j2[pin][0] - 3, j2[pin][1])
        s.wire(j2[pin], end)
        s.pwr(sym, end, 270 if sym == "GND" else 90)
    # power unit + decoupling
    up = lm393(s, 3, 124, 72, ref_off=(1.5, -1), val_off=(1.5, 1))
    s.pwr("+5V", up["8"])
    s.pwr("GND", up["4"])
    c4 = s.part("C", "C4", "100n", C_S, 132, 72, ref_off=(1.5, -1), val_off=(1.5, 1))
    s.pwr("+5V", c4["1"])
    s.pwr("GND", c4["2"])
    # unused unit B: IN+ GND, IN- +3V3 -> output defined LOW, left open
    ub = lm393(s, 2, 124, 94, ref_off=(1, -4), val_off=(1, 4.5))
    s.wire(ub["5"], (116, 92), (116, 93))
    s.pwr("GND", (116, 93))
    s.wire(ub["6"], (112, 96))
    s.pwr("+3V3", (112, 96))
    s.noconn(ub["7"])
    s.text("unused comparator B", 118, 102, 1.27)

    s.text("Shunt AC-coupled by C5 onto VBIAS (R2) -> R4 -> IN+; IN- = VBIAS via R3. D1 clamps IN+ to 0..3.3 V.\n"
           "R13 220k / R4 1k = ~15 mV hysteresis (vs 100 mV per 1 A primary). LM393 at 5 V (VBUS),\n"
           "open-collector output pulled up to 3.3 V by R14 -> Pico GP4. Firmware: ref = 0 deg, delay ~400 ns,\n"
           "invert = 1 if theta reads ~180 deg off. All GNDs common (no isolation in DEMO 1).", 10, 110)
    s.save(path)


if __name__ == "__main__":
    main(sys.argv[1])
    print("ok")
