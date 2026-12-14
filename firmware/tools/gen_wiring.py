"""Generate hardware/wiring.kicad_sch with PHYSICAL pinouts:
Raspberry Pi Pico (top view: pins 1-20 left, 40-21 right), mcufriend TFT shield as its
four Arduino-UNO headers, push buttons, half-bridge and phase_sense connectors.
Connections are short wire stubs with net labels (same name = connected).

Usage: python tools/gen_wiring.py <out.kicad_sch>
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kisch  # noqa: E402
from kisch import SYMS, Sheet, f, rect, G, U  # noqa: E402

PICO = {1: "GP0", 2: "GP1", 3: "GND", 4: "GP2", 5: "GP3", 6: "GP4", 7: "GP5", 8: "GND", 9: "GP6", 10: "GP7",
        11: "GP8", 12: "GP9", 13: "GND", 14: "GP10", 15: "GP11", 16: "GP12", 17: "GP13", 18: "GND", 19: "GP14",
        20: "GP15", 21: "GP16", 22: "GP17", 23: "GND", 24: "GP18", 25: "GP19", 26: "GP20", 27: "GP21", 28: "GND",
        29: "GP22", 30: "RUN", 31: "GP26_ADC0", 32: "GP27_ADC1", 33: "AGND", 34: "GP28_ADC2", 35: "ADC_VREF",
        36: "3V3_OUT", 37: "3V3_EN", 38: "GND", 39: "VSYS", 40: "VBUS"}

# Pico pin -> net
PICO_NETS = {3: "GND", 4: "HS", 5: "LS", 6: "PHASE", 8: "GND", 9: "LCD_D0", 10: "LCD_D1", 11: "LCD_D2",
             12: "LCD_D3", 13: "GND", 14: "LCD_D4", 15: "LCD_D5", 16: "LCD_D6", 17: "LCD_D7", 18: "GND",
             19: "LCD_RST", 21: "SD_DO", 22: "SD_SS", 23: "GND", 24: "SD_SCK", 25: "SD_DI", 26: "BTN_START",
             27: "BTN_STOP", 28: "GND", 29: "BTN_LESS", 31: "LCD_RS", 32: "LCD_WR", 33: "GND", 34: "LCD_CS",
             36: "+3V3", 38: "GND", 40: "VBUS"}

# mcufriend shield headers (Arduino UNO positions): (ref, title, [(pin name, net or None)])
SHIELD = [
    # Order top -> bottom exactly as printed on the BACK of the shield (photo), column 'L' = left
    # edge of the shield, 'R' = right edge. Signals per MCUFRIEND_kbv Uno mapping.
    ("J2", "ANALOG hdr (A5..A0)", "L", [("A5", None), ("LCD_RST", "LCD_RST"), ("LCD_CS", "LCD_CS"),
                                        ("LCD_RS", "LCD_RS"), ("LCD_WR", "LCD_WR"), ("LCD_RD", "+3V3")]),
    ("J1", "POWER hdr", "L", [("VIN", None), ("GND", "GND"), ("GND", "GND"), ("5V", None), ("3V3", "+3V3"),
                              ("RESET", None)]),
    ("J4", "DIGITAL hdr D0..D7", "R", [("D0", None), ("D1", None), ("LCD_D2", "LCD_D2"), ("LCD_D3", "LCD_D3"),
                                       ("LCD_D4", "LCD_D4"), ("LCD_D5", "LCD_D5"), ("LCD_D6", "LCD_D6"),
                                       ("LCD_D7", "LCD_D7")]),
    ("J3", "DIGITAL hdr D8..D13", "R", [("LCD_D0", "LCD_D0"), ("LCD_D1", "LCD_D1"), ("SD_SS", "SD_SS"),
                                        ("SD_DI", "SD_DI"), ("SD_DO", "SD_DO"), ("SD_SCK", "SD_SCK"),
                                        ("(GND)", None), ("(AREF)", None)]),]


def reg_pico():
    """Register the Pico symbol with physical pin order. Params: none. Returns: None."""
    pins = []
    for i in range(20):
        pins.append((str(i + 1), PICO[i + 1], -15.24, 22.86 - 2.54 * i, 0, 5.08, "passive"))
        pins.append((str(40 - i), PICO[40 - i], 15.24, 22.86 - 2.54 * i, 180, 5.08, "passive"))
    SYMS["PICO"] = ("U", [rect(-10.16, 25.4, 10.16, -27.94, "background"),
                          rect(-2.54, 26.67, 2.54, 24.13, "outline")], pins, False)
    kisch.SHOW_NAMES.add("PICO")


def reg_header(key, names, side):
    """Register a 1xN header symbol.

    Params: key - SYMS key, names - pin names top->bottom,
    side - 'L' pins on the left (stubs go left) or 'R' pins on the right.
    Returns: None.
    """
    n = len(names)
    if side == "L":
        pins = [(str(i + 1), nm, -5.08, -2.54 * i, 0, 2.54, "passive") for i, nm in enumerate(names)]
        gr = [rect(-2.54, 1.27, 2.54, -2.54 * n + 1.27, "background")]
    else:
        pins = [(str(i + 1), nm, 5.08, -2.54 * i, 180, 2.54, "passive") for i, nm in enumerate(names)]
        gr = [rect(-2.54, 1.27, 2.54, -2.54 * n + 1.27, "background")]
    SYMS[key] = ("J", gr, pins, False)
    kisch.SHOW_NAMES.add(key)


def stub(s, pt, net, left):
    """Short wire from a pin end outward + net label at its end.

    Params: s - Sheet, pt - pin end (gx, gy), net - label text, left - True = go left.
    Returns: None.
    """
    end = (pt[0] - 3, pt[1]) if left else (pt[0] + 3, pt[1])
    s.wire(pt, end)
    just = "right bottom" if left else "left bottom"
    s.labels.append(f'(label "{net}" (at {f(end[0] * G)} {f(end[1] * G)} 0) '
                    f'(effects (font (size 1.27 1.27)) (justify {just})) (uuid "{U()}"))')


def main(path):
    """Draw the physical wiring sheet. Params: path - output file. Returns: None."""
    reg_pico()
    s = Sheet("Wiring - Pico 1 + TFT shield + buttons (physical pinout)")

    pico = s.part("PICO", "U1", "Raspberry Pi Pico (top view, USB up)", "Module:RaspberryPi_Pico_Common_THT",
                  50, 40, ref_off=(-2, -11.5), val_off=(-7, 12.5))
    for pin, net in PICO_NETS.items():
        stub(s, pico[str(pin)], net, left=pin <= 20)
    for pin in PICO:
        if pin not in PICO_NETS:
            s.noconn(pico[str(pin)])

    # shield headers on the right
    # shield drawn as seen from the back: left headers on the left edge, right headers on the right edge
    lcd_x0, lcd_x1, ys = 82, 100, {"L": 12, "R": 12}
    s.text("mcufriend TFT shield\n(BACK side view)", 84, 50, 1.8)
    for ref, title, side, plist in SHIELD:
        key = "HDR_" + ref
        reg_header(key, [p[0] for p in plist], "L" if side == "L" else "R")
        x = lcd_x0 if side == "L" else lcd_x1
        h = s.part(key, ref, title, "", x, ys[side], ref_off=(-1, -2), val_off=(-3, len(plist) + 0.5))
        for i, (_name, net) in enumerate(plist):
            if net:
                stub(s, h[str(i + 1)], net, left=(side == "L"))
            else:
                s.noconn(h[str(i + 1)])
        ys[side] += len(plist) + 6

    # left side: gate driver, phase_sense, buttons
    reg_header("GATE3", ["HS_IN", "LS_IN", "GND"], "R")
    reg_header("PHASE4", ["PHASE", "GND", "+3V3", "+5V"], "R")
    reg_header("SW2", ["1", "2"], "R")
    jg = s.part("GATE3", "J5", "to half-bridge driver (HS, LS, GND)", "", 12, 16, ref_off=(-1, -2), val_off=(-4, 3.5))
    for i, net in enumerate(["HS", "LS", "GND"]):
        stub(s, jg[str(i + 1)], net, left=False)
    jp = s.part("PHASE4", "J6", "to phase_sense J2", "", 12, 26, ref_off=(-1, -2), val_off=(-4, 4.5))
    for i, net in enumerate(["PHASE", "GND", "+3V3", "VBUS"]):
        stub(s, jp[str(i + 1)], net, left=False)
    for k, (ref, net, txt) in enumerate([("SW1", "BTN_START", "START"), ("SW2", "BTN_STOP", "STOP"),
                                        ("SW3", "BTN_LESS", "less power")]):
        sw = s.part("SW2", ref, f"push button {txt}", "Button_Switch_THT:SW_PUSH_6mm", 12, 38 + 5 * k,
                    ref_off=(-1, -1.5), val_off=(-1, 2.5))
        stub(s, sw["1"], net, left=False)
        stub(s, sw["2"], "GND", left=False)

    s.text("Physical pinouts: Pico top view (USB up), shield headers as on the Arduino-UNO footprint.\n"
           "Same label = same wire. Shield powered from 3V3 ONLY (5V open); LCD_RD tied to +3V3.\n"
           "Buttons to GND, internal pull-ups. VBUS (+5 V from USB) feeds the LM393 on phase_sense.\n"
           "DEMO 1: no isolation, Pico GND = half-bridge GND, 12 V lab supply.", 10, 66)
    s.save(path)


if __name__ == "__main__":
    main(sys.argv[1])
    print("ok")
