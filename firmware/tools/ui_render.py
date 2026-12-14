"""Offline renderer of the touch UI (src/ui.c) to PNG screenshots.

Mirrors the drawing code of ui.c (same coordinates, colours, printf formats and
the 8x16 font from src/font8x16.h) so every screen the firmware can show can be
documented without the hardware.  Keep in sync with ui.c when the layout changes.

Usage:  python tools/ui_render.py <out_dir> [scale]
"""
import os
import re
import sys

from PIL import Image

W, H = 320, 240
SRC = os.path.join(os.path.dirname(__file__), "..", "src")


def rgb565(r, g, b):
    """Quantise an RGB colour the way the RGB565 panel shows it.

    Params: r, g, b -- 0..255 components.
    Returns: (r, g, b) tuple after 5/6/5-bit truncation.
    """
    return (r & 0xF8, g & 0xFC, b & 0xF8)


BLACK, WHITE = (0, 0, 0), (255, 255, 255)
GREY, DGREY = rgb565(70, 70, 70), rgb565(34, 34, 34)
RED, GREEN = rgb565(210, 30, 30), rgb565(30, 170, 30)
YELLOW, BLUE, ORANGE = rgb565(255, 200, 60), rgb565(60, 160, 255), rgb565(255, 160, 60)


def load_font():
    """Parse FONT8X16 from src/font8x16.h.

    Params: none.
    Returns: list of 95 glyphs, each a list of 16 row bytes.
    """
    txt = open(os.path.join(SRC, "font8x16.h"), encoding="utf-8").read()
    body = txt[txt.index("{", txt.index("FONT8X16")) + 1:]
    nums = [int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]{2})", body)]
    return [nums[i * 16:(i + 1) * 16] for i in range(95)]


FONT = load_font()


class Lcd:
    """320x240 framebuffer with the lcd.c drawing primitives."""

    def __init__(self):
        """Create a black framebuffer. Params: none. Returns: nothing."""
        self.img = Image.new("RGB", (W, H), BLACK)
        self.px = self.img.load()

    def fill_rect(self, x, y, w, h, c):
        """Fill a clipped rectangle. Params: x, y, w, h [px], c colour. Returns: nothing."""
        for yy in range(max(0, y), min(H, y + h)):
            for xx in range(max(0, x), min(W, x + w)):
                self.px[xx, yy] = c

    def fill(self, c):
        """Fill the whole screen. Params: c colour. Returns: nothing."""
        self.fill_rect(0, 0, W, H, c)

    def text(self, x, y, s, fg, bg, scale=1):
        """Draw opaque 8x16 text like lcd_text (stops at the right edge).

        Params: x, y top-left [px]; s string; fg, bg colours; scale integer zoom.
        Returns: nothing.
        """
        for ch in s:
            if x + 8 * scale > W:
                break
            o = ord(ch)
            g = FONT[(o if 32 <= o <= 126 else ord("?")) - 32]
            for row in range(16):
                for col in range(8):
                    c = fg if g[row] & (0x80 >> col) else bg
                    self.fill_rect(x + col * scale, y + row * scale, scale, scale, c)
            x += 8 * scale

    @staticmethod
    def text_width(s, scale=1):
        """Width of a string. Params: s string, scale zoom. Returns: width [px]."""
        return len(s) * 8 * scale


# rectangles from ui.c
BTN_START, BTN_STOP = (4, 192, 74, 44), (82, 192, 74, 44)
BTN_MINUS, BTN_PLUS = (160, 192, 50, 44), (214, 192, 50, 44)
BTN_SET = (268, 192, 48, 44)
BTN_UP, BTN_DOWN = (4, 192, 58, 44), (66, 192, 58, 44)
BTN_DEC, BTN_INC = (128, 192, 58, 44), (190, 192, 58, 44)
BTN_BACK, BTN_CAL = (252, 192, 64, 44), (252, 2, 64, 26)
BTN_OPEN, BTN_OBACK = (252, 2, 64, 26), (268, 192, 48, 44)
ROW_F, ROW_D = (0, 30, 320, 40), (0, 72, 320, 40)
CAL_PT = [(20, 20), (300, 20), (20, 220)]
ROWS_VISIBLE, ROW_H, ROW_Y0 = 5, 30, 34

CFG = dict(f_min_hz=70000.0, f_max_hz=85000.0, theta_set=40.0, theta_min=5.0, delay_ns=580.0,
           ref_deg=0.0, dead_ns=250.0, kp=40.0, ki=4.0, sweep_rate=0.002, invert=0.0,
           open_f_hz=80000.0, open_duty=0.5, power_pct=100.0, probe_fth_hz=78500.0)

PARAMS = [("power [%]", "power_pct", "%.0f"), ("theta set [deg]", "theta_set", "%.0f"),
          ("rod f thr [Hz]", "probe_fth_hz", "%.0f"), ("f min [kHz]", "f_min_hz", "%.0f"),
          ("f max [kHz]", "f_max_hz", "%.0f"), ("theta min [deg]", "theta_min", "%.0f"),
          ("delay comp [ns]", "delay_ns", "%.0f"), ("dead time [ns]", "dead_ns", "%.0f"),
          ("Kp [Hz/deg]", "kp", "%.0f"), ("Ki [Hz/deg/ms]", "ki", "%.1f"),
          ("sweep [1/ms]", "sweep_rate", "%.4f"), ("phase ref [deg]", "ref_deg", "%.0f"),
          ("invert CT", "invert", "%.0f")]

STATE_COL = {"RUN": GREEN, "OPEN": BLUE, "FAULT": RED, "SWEEP": YELLOW, "NOLOAD": YELLOW,
             "STOPPING": YELLOW}


def button(d, r, bg, label):
    """Filled button with centred label (ui.c button). Params: d Lcd, r rect, bg colour, label. Returns: nothing."""
    x, y, w, h = r
    d.fill_rect(x, y, w, h, bg)
    d.text(x + (w - d.text_width(label)) // 2, y + (h - 16) // 2, label, WHITE, bg)


def main_screen(st):
    """Main screen = main_static + main_values.

    Params: st status dict (state, fault, f_hz, theta, f_lock, cap, probe_f, power).
    Returns: Lcd with the rendered screen.
    """
    d = Lcd()
    d.text(4, 4, "INDUCTION HEATER", GREY, BLACK)
    d.text(4, 64, "f", GREY, BLACK)
    d.text(4, 104, "theta", GREY, BLACK)
    d.text(170, 64, "lock", GREY, BLACK)
    d.text(170, 104, "cap", GREY, BLACK)
    d.text(4, 146, "POWER", GREY, BLACK)
    button(d, BTN_START, GREEN, "START")
    button(d, BTN_STOP, RED, "STOP")
    button(d, BTN_MINUS, GREY, "-")
    button(d, BTN_PLUS, GREY, "+")
    button(d, BTN_SET, DGREY, "SET")
    button(d, BTN_OPEN, DGREY, "OPEN")
    s = st["state"]
    d.text(4, 22, "%-9s" % s, STATE_COL.get(s, WHITE), BLACK, 2)
    msg = st.get("fault", "") if s == "FAULT" else ("no rod - insert load" if s == "NOLOAD" else "")
    d.text(152, 30, "%-20.20s" % msg, YELLOW if s == "NOLOAD" else RED, BLACK)
    d.text(28, 56, "%6.2fk" % (st["f_hz"] / 1000), BLUE, BLACK, 2)
    d.text(52, 96, "%5.1f" % st["theta"], ORANGE, BLACK, 2)
    d.text(210, 64, "%6.2fk" % (st["f_lock"] / 1000), WHITE, BLACK)
    d.text(210, 104, "%-6d" % st["cap"], WHITE, BLACK)
    w = int(250 * min(max(st["power"] / 100, 0), 1))
    d.fill_rect(54, 146, w, 16, ORANGE)
    d.fill_rect(54 + w, 146, 250 - w, 16, DGREY)
    d.text(54, 166, "power %3.0f %%  probe %5.0f " % (st["power"], st["probe_f"]), WHITE, BLACK)
    return d


def settings_screen(sel, top):
    """Settings list (settings_draw). Params: sel selected row, top first visible row. Returns: Lcd."""
    d = Lcd()
    d.text(4, 8, "SETTINGS", WHITE, BLACK)
    button(d, BTN_CAL, DGREY, "CAL")
    for i in range(ROWS_VISIBLE):
        k = top + i
        if k >= len(PARAMS):
            break
        name, key, fmt = PARAMS[k]
        bg = GREY if k == sel else BLACK
        y = ROW_Y0 + i * ROW_H
        d.fill_rect(0, y, W, ROW_H - 2, bg)
        val = CFG[key] / 1000 if key in ("f_min_hz", "f_max_hz") else CFG[key]
        v = fmt % val
        d.text(6, y + 6, name, WHITE, bg)
        d.text(W - 6 - d.text_width(v), y + 6, v, YELLOW, bg)
    button(d, BTN_UP, DGREY, "UP")
    button(d, BTN_DOWN, DGREY, "DOWN")
    button(d, BTN_DEC, GREY, "-")
    button(d, BTN_INC, GREY, "+")
    button(d, BTN_BACK, DGREY, "BACK")
    return d


def cal_screen(step):
    """Touch calibration target (cal_draw). Params: step 0..2. Returns: Lcd."""
    d = Lcd()
    d.text(60, 110, "Touch the cross", WHITE, BLACK)
    x, y = CAL_PT[step]
    d.fill_rect(x - 10, y, 21, 1, YELLOW)
    d.fill_rect(x, y - 10, 1, 21, YELLOW)
    return d


def open_screen(st, sel=0):
    """Open-loop screen = open_static + open_values. Params: st status dict, sel 0 f / 1 duty. Returns: Lcd."""
    d = Lcd()
    d.text(4, 8, "OPEN LOOP", WHITE, BLACK)
    d.text(4, 118, "theta", GREY, BLACK)
    d.text(170, 118, "phi raw", GREY, BLACK)
    d.text(4, 142, "samples/ms", GREY, BLACK)
    d.text(170, 142, "cap cnt", GREY, BLACK)
    button(d, BTN_START, GREEN, "RUN")
    button(d, BTN_STOP, RED, "STOP")
    button(d, BTN_MINUS, GREY, "-")
    button(d, BTN_PLUS, GREY, "+")
    button(d, BTN_OBACK, DGREY, "BACK")
    s = st["state"]
    d.text(120, 4, "%-8s" % s, STATE_COL.get(s, WHITE), BLACK)
    for r, row in enumerate((ROW_F, ROW_D)):
        bg = DGREY if r == sel else BLACK
        d.fill_rect(row[0], row[1], 8, row[3], YELLOW if r == sel else BLACK)
        b = ("f    %7.2f kHz" % (CFG["open_f_hz"] / 1000)) if r == 0 else ("duty %5.1f %%   " % (CFG["open_duty"] * 100))
        d.text(14, row[1] + 4, b, ORANGE if r else BLUE, bg, 2)
    d.text(54, 114, "%6.1f" % st["theta"], ORANGE, BLACK, 2)
    d.text(234, 118, "%6.1f" % st["phi"], WHITE, BLACK)
    d.text(94, 142, "%-5d" % st["samples"], WHITE, BLACK)
    d.text(234, 142, "%-7d" % st["cap"], WHITE, BLACK)
    msg, col = "outputs off", GREY
    if s == "OPEN":
        msg, col = "inductive (ZVS ok)", GREEN
    d.text(4, 164, "%-24.24s" % msg, col, BLACK)
    d.text(210, 164, "CMP=1" if st.get("cmp") else "CMP=0", GREY, BLACK)
    return d


def main(out, scale=2):
    """Render all screens to PNG files.

    Params: out output directory; scale integer zoom of the saved PNGs.
    Returns: nothing (writes ui_*.png).
    """
    os.makedirs(out, exist_ok=True)
    base = dict(f_hz=0, theta=0.0, f_lock=0, cap=0, probe_f=0, power=100)
    shots = {
        "ui_cal": cal_screen(0),
        "ui_idle": main_screen(dict(base, state="IDLE")),
        "ui_noload": main_screen(dict(base, state="NOLOAD", probe_f=78156)),
        "ui_run": main_screen(dict(base, state="RUN", f_hz=79113.9, theta=40.0, f_lock=79055,
                                   probe_f=79055, power=60)),
        "ui_fault": main_screen(dict(base, state="FAULT", fault="no phase signal", theta=12.3,
                                     f_lock=78600, power=100)),
        "ui_set1": settings_screen(0, 0),
        "ui_set2": settings_screen(12, 8),
        "ui_open": open_screen(dict(state="OPEN", theta=52.4, phi=69.1, samples=80, cap=0, cmp=1)),
    }
    for name, d in shots.items():
        d.img.resize((W * scale, H * scale), Image.NEAREST).save(os.path.join(out, name + ".png"))
        print(name)


if __name__ == "__main__":
    main(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 2)
