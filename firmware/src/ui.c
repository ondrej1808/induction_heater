/**
 * @file ui.c
 * @brief 320x240 touch UI: main screen (state, f, theta, power, START/STOP),
 *        settings screen (all heater_cfg_t parameters) and 3-point touch calibration.
 *        Runs on core0; the PLL loop on core1 is never blocked by it.
 *
 * MISRA C:2012 deviations in this file: Rule 21.6 (snprintf from <stdio.h> is used
 * for number formatting on the display).
 */
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board_pins.h"
#include "heater_ctrl.h"
#include "lcd.h"
#include "pico/time.h"
#include "touch.h"

/* ---- timing [ms] ---- */
#define UI_REFRESH_MS      200u  /**< period of the measured-value refresh */
#define UI_REPEAT_DELAY_MS 400u  /**< hold time before touch auto-repeat starts */
#define UI_REPEAT_MS       100u  /**< auto-repeat period */
#define UI_FAST_AFTER_MS   1500u /**< hold time after which open-loop steps are 10x */
#define UI_CAL_SETTLE_MS   30u   /**< wait before re-reading a calibration touch */

/* ---- text ---- */
#define TXT_SMALL 1  /**< text scale 1 (8x16 px glyphs) */
#define TXT_BIG   2  /**< text scale 2 (16x32 px glyphs) */
#define TXT_BUF   40 /**< formatting buffer for one display line */
#define VAL_BUF   24 /**< formatting buffer for one settings value */

/* ---- common layout [px] ---- */
#define MARGIN_X   4   /**< left margin of labels */
#define COL2_X     170 /**< x of the second label column */
#define COL2_VAL_X 210 /**< x of second-column values on the main screen */
#define BAR_Y      192 /**< y of the bottom button bar */
#define BAR_H      44  /**< height of the bottom button bar */
#define TOP_BTN_X  252 /**< x of the small top-right button */
#define TOP_BTN_Y  2   /**< y of the small top-right button */
#define TOP_BTN_W  64  /**< width of the small top-right button */
#define TOP_BTN_H  26  /**< height of the small top-right button */
#define TITLE_Y    8   /**< y of a screen title (open loop, settings) */

/* ---- main screen [px] ---- */
#define MAIN_TITLE_Y   4   /**< "INDUCTION HEATER" */
#define MAIN_STATE_Y   22  /**< state name (big) */
#define MAIN_MSG_X     152 /**< fault / no-rod message */
#define MAIN_MSG_Y     30
#define MAIN_F_Y       64 /**< label row of f and lock */
#define MAIN_F_VAL_X   28 /**< f value (big) */
#define MAIN_F_VAL_Y   56
#define MAIN_TH_Y      104 /**< label row of theta and cap */
#define MAIN_TH_VAL_X  52  /**< theta value (big) */
#define MAIN_TH_VAL_Y  96
#define MAIN_PWR_Y     146 /**< power label and bar */
#define MAIN_BAR_X     54  /**< power bar left edge */
#define MAIN_BAR_W     250 /**< power bar full width */
#define MAIN_BAR_H     16  /**< power bar height */
#define MAIN_PWR_TXT_Y 166 /**< "power .. probe .." line */

/* ---- open-loop screen [px] ---- */
#define OPEN_STATE_X    120 /**< state name */
#define OPEN_STATE_Y    4
#define OPEN_ROW_F_Y    30 /**< frequency row (touch to select) */
#define OPEN_ROW_D_Y    72 /**< duty row (touch to select) */
#define OPEN_ROW_H      40
#define OPEN_ROWS       2  /**< frequency + duty */
#define OPEN_MARK_W     8  /**< width of the selection marker */
#define OPEN_ROW_TXT_X  14 /**< value text inside a row */
#define OPEN_ROW_TXT_DY 4
#define OPEN_TH_Y       118 /**< theta / phi raw labels */
#define OPEN_TH_VAL_X   54  /**< theta value (big) */
#define OPEN_TH_VAL_Y   114
#define OPEN_N_Y        142 /**< samples / cap count labels */
#define OPEN_N_VAL_X    94  /**< samples value */
#define OPEN_COL2_VAL_X 234 /**< phi raw / cap count values */
#define OPEN_MSG_Y      164 /**< status message line */
#define OPEN_CMP_X      210 /**< comparator level */
#define OPEN_MSG_LEN    24  /**< characters of the status message */

/* ---- settings screen [px] ---- */
#define ROWS_VISIBLE 5  /**< parameter rows on screen */
#define ROW_H        30 /**< row pitch */
#define ROW_GAP      2  /**< gap between rows */
#define ROW_Y0       34 /**< y of the first row */
#define ROW_TXT_DX   6  /**< text inset from the row edge */
#define ROW_TXT_DY   6
#define PARAMS_MAX   16 /**< capacity of the parameter list */

/* ---- calibration screen [px] ---- */
#define CAL_POINTS   3  /**< calibration targets */
#define CAL_MARGIN   20 /**< target distance from the screen edge */
#define CAL_ARM      10 /**< half length of the target cross */
#define CAL_TXT_X    60 /**< "Touch the cross" */
#define CAL_TXT_Y    110
#define CAL_MIN_SPAN 50.0f /**< minimum raw ADC span between targets */

/* ---- value limits and steps ---- */
#define HZ_PER_KHZ      1000.0f
#define PERCENT         100.0f
#define PWR_MIN_PCT     10.0f /**< lowest PDM power from the - button */
#define PWR_MAX_PCT     100.0f
#define PWR_STEP_PCT    5.0f     /**< power step of the -/+ buttons */
#define OPEN_F_STEP     100.0f   /**< open-loop frequency step [Hz] */
#define OPEN_F_STEP_FST 1000.0f  /**< ... after a long press [Hz] */
#define OPEN_F_MIN      15000.0f /**< open-loop frequency limits [Hz] */
#define OPEN_F_MAX      200000.0f
#define OPEN_D_STEP     0.01f /**< open-loop duty step */
#define OPEN_D_STEP_FST 0.05f
#define OPEN_D_MIN      0.05f /**< open-loop duty limits */
#define OPEN_D_MAX      0.95f
#define THETA_FAR_DEG   75.0f /**< open loop: above this "far above resonance" */
#define INV_ON_THRESH   0.5f  /**< float mirror of invert -> bool */

typedef enum
{
    SCR_MAIN,
    SCR_SET,
    SCR_CAL,
    SCR_OPEN
} screen_t;

typedef struct
{
    int x;
    int y;
    int w;
    int h;
} rect_t;

/** Editable parameter description. */
typedef struct
{
    const char *name;
    float *val;
    float step;
    float min;
    float max;
    const char *fmt;
} param_t;

static screen_t s_scr;
static bool s_dirty = true;
static int s_sel;           /**< selected settings row */
static int s_top;           /**< first visible settings row */
static float s_inv_f;       /**< float mirror of cfg->invert for editing */
static uint32_t s_press_ms; /**< time of touch-down (auto-repeat) */
static int s_cal_step;
static int s_cal_raw[CAL_POINTS][2];
static int s_open_sel; /**< open-loop screen: 0 = frequency, 1 = duty */

/* bottom bar, main and open-loop screens */
static const rect_t BTN_START = {4, BAR_Y, 74, BAR_H};
static const rect_t BTN_STOP = {82, BAR_Y, 74, BAR_H};
static const rect_t BTN_MINUS = {160, BAR_Y, 50, BAR_H};
static const rect_t BTN_PLUS = {214, BAR_Y, 50, BAR_H};
static const rect_t BTN_SET = {268, BAR_Y, 48, BAR_H};
static const rect_t BTN_OBACK = {268, BAR_Y, 48, BAR_H};
/* bottom bar, settings screen */
static const rect_t BTN_UP = {4, BAR_Y, 58, BAR_H};
static const rect_t BTN_DOWN = {66, BAR_Y, 58, BAR_H};
static const rect_t BTN_DEC = {128, BAR_Y, 58, BAR_H};
static const rect_t BTN_INC = {190, BAR_Y, 58, BAR_H};
static const rect_t BTN_BACK = {252, BAR_Y, 64, BAR_H};
/* top-right buttons */
static const rect_t BTN_CAL = {TOP_BTN_X, TOP_BTN_Y, TOP_BTN_W, TOP_BTN_H};
static const rect_t BTN_OPEN = {TOP_BTN_X, TOP_BTN_Y, TOP_BTN_W, TOP_BTN_H};
/* open-loop value rows */
static const rect_t ROW_F = {0, OPEN_ROW_F_Y, LCD_W, OPEN_ROW_H};
static const rect_t ROW_D = {0, OPEN_ROW_D_Y, LCD_W, OPEN_ROW_H};
/* calibration targets: top-left, top-right, bottom-left */
static const int CAL_PT[CAL_POINTS][2] = {
    {CAL_MARGIN, CAL_MARGIN},
    {LCD_W - CAL_MARGIN, CAL_MARGIN},
    {CAL_MARGIN, LCD_H - CAL_MARGIN},
};

/**
 * @brief Build the list of editable parameters (pointers into the live config).
 * @param out array of at least PARAMS_MAX entries
 * @return number of parameters
 */
static int params(param_t *out)
{
    heater_cfg_t *c = heater_cfg();
    s_inv_f = c->invert ? 1.0f : 0.0f;
    // clang-format off
    const param_t p[] = {
        /* name               value              step     min       max        format */
        {"power [%]",        &c->power_pct,    5.0f,    10.0f,    100.0f,    "%.0f"},
        {"theta set [deg]",  &c->theta_set,    1.0f,    5.0f,     85.0f,     "%.0f"},
        {"rod f thr [Hz]",   &c->probe_fth_hz, 100.0f,  0.0f,     200000.0f, "%.0f"},
        {"f min [kHz]",      &c->f_min_hz,     1000.0f, 10000.0f, 300000.0f, "%.0f"},
        {"f max [kHz]",      &c->f_max_hz,     1000.0f, 10000.0f, 300000.0f, "%.0f"},
        {"theta min [deg]",  &c->theta_min,    1.0f,    -10.0f,   45.0f,     "%.0f"},
        {"delay comp [ns]",  &c->delay_ns,     10.0f,   0.0f,     5000.0f,   "%.0f"},
        {"dead time [ns]",   &c->dead_ns,      10.0f,   50.0f,    2000.0f,   "%.0f"},
        {"Kp [Hz/deg]",      &c->kp,           1.0f,    0.0f,     1000.0f,   "%.0f"},
        {"Ki [Hz/deg/ms]",   &c->ki,           0.5f,    0.0f,     100.0f,    "%.1f"},
        {"sweep [1/ms]",     &c->sweep_rate,   0.0005f, 0.0005f,  0.05f,     "%.4f"},
        {"phase ref [deg]",  &c->ref_deg,      90.0f,   -180.0f,  180.0f,    "%.0f"},
        {"invert CT",        &s_inv_f,         1.0f,    0.0f,     1.0f,      "%.0f"},
    };
    // clang-format on
    (void)memcpy(out, p, sizeof p);
    const size_t n = sizeof p / sizeof p[0];
    return (int)n;
}

/**
 * @brief Point-in-rectangle test.
 * @param r rectangle, @param x,y point
 * @return true if inside
 */
static bool hit(const rect_t *r, int x, int y)
{
    return (x >= r->x) && (x < (r->x + r->w)) && (y >= r->y) && (y < (r->y + r->h));
}

/**
 * @brief Draw a filled button with centred label.
 * @param r rectangle, @param bg fill colour, @param label text
 * @return nothing
 */
static void button(const rect_t *r, uint16_t bg, const char *label)
{
    lcd_fill_rect(r->x, r->y, r->w, r->h, bg);
    int tw = lcd_text_width(label, TXT_SMALL);
    lcd_text(r->x + ((r->w - tw) / 2), r->y + ((r->h - LCD_FONT_H) / 2), label, C_WHITE, bg, TXT_SMALL);
}

/**
 * @brief Colour for a heater state.
 * @param s state
 * @return RGB565
 */
static uint16_t state_color(heater_state_t s)
{
    uint16_t col;
    switch (s)
    {
        case HEATER_RUN: col = C_GREEN; break;
        case HEATER_OPEN: col = C_BLUE; break;
        case HEATER_FAULT: col = C_RED; break;
        case HEATER_SWEEP:
        case HEATER_NOLOAD:
        case HEATER_STOPPING: col = C_YELLOW; break;
        default: col = C_WHITE; break;
    }
    return col;
}

/**
 * @brief Draw a small grey label.
 * @param x,y top-left [px], @param s text
 * @return nothing
 */
static void label(int x, int y, const char *s)
{
    lcd_text(x, y, s, C_GREY, C_BLACK, TXT_SMALL);
}

/** @brief Draw static parts of the main screen. @return nothing */
static void main_static(void)
{
    lcd_fill(C_BLACK);
    label(MARGIN_X, MAIN_TITLE_Y, "INDUCTION HEATER");
    label(MARGIN_X, MAIN_F_Y, "f");
    label(MARGIN_X, MAIN_TH_Y, "theta");
    label(COL2_X, MAIN_F_Y, "lock");
    label(COL2_X, MAIN_TH_Y, "cap");
    label(MARGIN_X, MAIN_PWR_Y, "POWER");
    button(&BTN_START, C_GREEN, "START");
    button(&BTN_STOP, C_RED, "STOP");
    button(&BTN_MINUS, C_GREY, "-");
    button(&BTN_PLUS, C_GREY, "+");
    button(&BTN_SET, C_DGREY, "SET");
    button(&BTN_OPEN, C_DGREY, "OPEN");
}

/** @brief Draw static parts of the open-loop screen. @return nothing */
static void open_static(void)
{
    lcd_fill(C_BLACK);
    lcd_text(MARGIN_X, TITLE_Y, "OPEN LOOP", C_WHITE, C_BLACK, TXT_SMALL);
    label(MARGIN_X, OPEN_TH_Y, "theta");
    label(COL2_X, OPEN_TH_Y, "phi raw");
    label(MARGIN_X, OPEN_N_Y, "samples/ms");
    label(COL2_X, OPEN_N_Y, "cap cnt");
    button(&BTN_START, C_GREEN, "RUN");
    button(&BTN_STOP, C_RED, "STOP");
    button(&BTN_MINUS, C_GREY, "-");
    button(&BTN_PLUS, C_GREY, "+");
    button(&BTN_OBACK, C_DGREY, "BACK");
}

/**
 * @brief Status message and its colour for the open-loop screen.
 * @param st status snapshot, @param c live config, @param col [out] message colour
 * @return message text (constant or the fault string of st)
 */
static const char *open_msg(const heater_status_t *st, const heater_cfg_t *c, uint16_t *col)
{
    const char *msg = "outputs off";
    *col = C_GREY;
    if (st->state == HEATER_OPEN)
    {
        if (st->samples == 0u)
        {
            msg = "NO PHASE SIGNAL";
            *col = C_YELLOW;
        }
        else if (st->theta_deg < c->theta_min)
        {
            msg = "CAPACITIVE - raise f!";
            *col = C_RED;
        }
        else if (st->theta_deg > THETA_FAR_DEG)
        {
            msg = "far above resonance";
            *col = C_WHITE;
        }
        else
        {
            msg = "inductive (ZVS ok)";
            *col = C_GREEN;
        }
    }
    else if (st->state == HEATER_FAULT)
    {
        msg = st->fault;
        *col = C_RED;
    }
    else
    {
        /* other states: "outputs off" */
    }
    return msg;
}

/**
 * @brief Refresh the open-loop screen: set values (selected row highlighted) and phase feedback.
 * @param st status snapshot
 * @return nothing
 */
static void open_values(const heater_status_t *st)
{
    char b[TXT_BUF];
    const heater_cfg_t *c = heater_cfg();
    (void)snprintf(b, sizeof b, "%-8s", heater_state_name(st->state));
    lcd_text(OPEN_STATE_X, OPEN_STATE_Y, b, state_color(st->state), C_BLACK, TXT_SMALL);
    for (int r = 0; r < OPEN_ROWS; r++)
    {
        const bool sel = (r == s_open_sel);
        const rect_t *row = (r != 0) ? &ROW_D : &ROW_F;
        uint16_t bg = sel ? C_DGREY : C_BLACK;
        lcd_fill_rect(row->x, row->y, OPEN_MARK_W, row->h, sel ? C_YELLOW : C_BLACK);
        if (r == 0)
        {
            (void)snprintf(b, sizeof b, "f    %7.2f kHz", (double)(c->open_f_hz / HZ_PER_KHZ));
        }
        else
        {
            (void)snprintf(b, sizeof b, "duty %5.1f %%   ", (double)(c->open_duty * PERCENT));
        }
        lcd_text(OPEN_ROW_TXT_X, row->y + OPEN_ROW_TXT_DY, b, (r != 0) ? C_ORANGE : C_BLUE, bg, TXT_BIG);
    }
    (void)snprintf(b, sizeof b, "%6.1f", (double)st->theta_deg);
    lcd_text(OPEN_TH_VAL_X, OPEN_TH_VAL_Y, b, C_ORANGE, C_BLACK, TXT_BIG);
    (void)snprintf(b, sizeof b, "%6.1f", (double)st->phi_raw_deg);
    lcd_text(OPEN_COL2_VAL_X, OPEN_TH_Y, b, C_WHITE, C_BLACK, TXT_SMALL);
    (void)snprintf(b, sizeof b, "%-5lu", (unsigned long)st->samples);
    lcd_text(OPEN_N_VAL_X, OPEN_N_Y, b, C_WHITE, C_BLACK, TXT_SMALL);
    (void)snprintf(b, sizeof b, "%-7lu", (unsigned long)st->cap_events);
    lcd_text(OPEN_COL2_VAL_X, OPEN_N_Y, b, C_WHITE, C_BLACK, TXT_SMALL);

    uint16_t col;
    const char *msg = open_msg(st, c, &col);
    (void)snprintf(b, sizeof b, "%-*.*s", OPEN_MSG_LEN, OPEN_MSG_LEN, msg);
    lcd_text(MARGIN_X, OPEN_MSG_Y, b, col, C_BLACK, TXT_SMALL);
    lcd_text(OPEN_CMP_X, OPEN_MSG_Y, st->comp_high ? "CMP=1" : "CMP=0", C_GREY, C_BLACK, TXT_SMALL);
}

/**
 * @brief Clamp a value to a range.
 * @param v value, @param lo lower limit, @param hi upper limit
 * @return v limited to lo..hi
 */
static float clampf(float v, float lo, float hi)
{
    float r = v;
    if (r < lo)
    {
        r = lo;
    }
    else if (r > hi)
    {
        r = hi;
    }
    else
    {
        /* in range */
    }
    return r;
}

/**
 * @brief Change open-loop frequency or duty.
 * @param dir +1 / -1, @param fast true after a long press (10x step)
 * @return nothing
 */
static void open_step(int dir, bool fast)
{
    heater_cfg_t *c = heater_cfg();
    if (s_open_sel == 0)
    {
        float step = fast ? OPEN_F_STEP_FST : OPEN_F_STEP;
        c->open_f_hz = clampf(c->open_f_hz + ((float)dir * step), OPEN_F_MIN, OPEN_F_MAX);
    }
    else
    {
        float step = fast ? OPEN_D_STEP_FST : OPEN_D_STEP;
        c->open_duty = clampf(c->open_duty + ((float)dir * step), OPEN_D_MIN, OPEN_D_MAX);
    }
}

/**
 * @brief Refresh dynamic values of the main screen (opaque text, no flicker).
 * @param st status snapshot
 * @return nothing
 */
static void main_values(const heater_status_t *st)
{
    char b[TXT_BUF];
    const heater_cfg_t *c = heater_cfg();
    (void)snprintf(b, sizeof b, "%-9s", heater_state_name(st->state));
    lcd_text(MARGIN_X, MAIN_STATE_Y, b, state_color(st->state), C_BLACK, TXT_BIG);

    const char *msg = "";
    uint16_t msg_col = C_RED;
    if (st->state == HEATER_FAULT)
    {
        msg = st->fault;
    }
    else if (st->state == HEATER_NOLOAD)
    {
        msg = "no rod - insert load";
        msg_col = C_YELLOW;
    }
    else
    {
        /* no message */
    }
    (void)snprintf(b, sizeof b, "%-20.20s", msg);
    lcd_text(MAIN_MSG_X, MAIN_MSG_Y, b, msg_col, C_BLACK, TXT_SMALL);

    (void)snprintf(b, sizeof b, "%6.2fk", (double)(st->f_hz / HZ_PER_KHZ));
    lcd_text(MAIN_F_VAL_X, MAIN_F_VAL_Y, b, C_BLUE, C_BLACK, TXT_BIG);
    (void)snprintf(b, sizeof b, "%5.1f", (double)st->theta_deg);
    lcd_text(MAIN_TH_VAL_X, MAIN_TH_VAL_Y, b, C_ORANGE, C_BLACK, TXT_BIG);
    (void)snprintf(b, sizeof b, "%6.2fk", (double)(st->f_lock_hz / HZ_PER_KHZ));
    lcd_text(COL2_VAL_X, MAIN_F_Y, b, C_WHITE, C_BLACK, TXT_SMALL);
    (void)snprintf(b, sizeof b, "%-6lu", (unsigned long)st->cap_events);
    lcd_text(COL2_VAL_X, MAIN_TH_Y, b, C_WHITE, C_BLACK, TXT_SMALL);

    /* power bar: PDM on-share */
    float pct = clampf(c->power_pct / PERCENT, 0.0f, 1.0f);
    int w = (int)((float)MAIN_BAR_W * pct);
    lcd_fill_rect(MAIN_BAR_X, MAIN_PWR_Y, w, MAIN_BAR_H, C_ORANGE);
    lcd_fill_rect(MAIN_BAR_X + w, MAIN_PWR_Y, MAIN_BAR_W - w, MAIN_BAR_H, C_DGREY);
    (void)snprintf(b, sizeof b, "power %3.0f %%  probe %5.0f ", (double)c->power_pct, (double)st->probe_f_hz);
    lcd_text(MAIN_BAR_X, MAIN_PWR_TXT_Y, b, C_WHITE, C_BLACK, TXT_SMALL);
}

/** @brief Draw the settings screen. @return nothing */
static void settings_draw(void)
{
    param_t p[PARAMS_MAX];
    int n = params(p);
    const heater_cfg_t *cfg = heater_cfg();
    if (s_sel < s_top)
    {
        s_top = s_sel;
    }
    if (s_sel >= (s_top + ROWS_VISIBLE))
    {
        s_top = (s_sel - ROWS_VISIBLE) + 1;
    }
    lcd_fill(C_BLACK);
    lcd_text(MARGIN_X, TITLE_Y, "SETTINGS", C_WHITE, C_BLACK, TXT_SMALL);
    button(&BTN_CAL, C_DGREY, "CAL");
    for (int i = 0; (i < ROWS_VISIBLE) && ((s_top + i) < n); i++)
    {
        int k = s_top + i;
        uint16_t bg = (k == s_sel) ? C_GREY : C_BLACK;
        int y = ROW_Y0 + (i * ROW_H);
        lcd_fill_rect(0, y, LCD_W, ROW_H - ROW_GAP, bg);
        char v[VAL_BUF];
        float val = *p[k].val;
        if ((p[k].val == &cfg->f_min_hz) || (p[k].val == &cfg->f_max_hz))
        {
            val /= HZ_PER_KHZ;
        }
        (void)snprintf(v, sizeof v, p[k].fmt, (double)val);
        lcd_text(ROW_TXT_DX, y + ROW_TXT_DY, p[k].name, C_WHITE, bg, TXT_SMALL);
        lcd_text(LCD_W - ROW_TXT_DX - lcd_text_width(v, TXT_SMALL), y + ROW_TXT_DY, v, C_YELLOW, bg, TXT_SMALL);
    }
    button(&BTN_UP, C_DGREY, "UP");
    button(&BTN_DOWN, C_DGREY, "DOWN");
    button(&BTN_DEC, C_GREY, "-");
    button(&BTN_INC, C_GREY, "+");
    button(&BTN_BACK, C_DGREY, "BACK");
}

/**
 * @brief Change the selected parameter by +-step, clamp, apply.
 * @param dir +1 or -1
 * @return nothing
 */
static void settings_step(int dir)
{
    param_t p[PARAMS_MAX];
    int n = params(p);
    if (s_sel < n)
    {
        const param_t *q = &p[s_sel];
        float v = clampf(*q->val + ((float)dir * q->step), q->min, q->max);
        *q->val = v;
        if (q->val == &s_inv_f)
        {
            heater_cfg()->invert = (v > INV_ON_THRESH);
        }
    }
}

/** @brief Draw the current calibration target. @return nothing */
static void cal_draw(void)
{
    lcd_fill(C_BLACK);
    lcd_text(CAL_TXT_X, CAL_TXT_Y, "Touch the cross", C_WHITE, C_BLACK, TXT_SMALL);
    int x = CAL_PT[s_cal_step][0];
    int y = CAL_PT[s_cal_step][1];
    lcd_fill_rect(x - CAL_ARM, y, (2 * CAL_ARM) + 1, 1, C_YELLOW);
    lcd_fill_rect(x, y - CAL_ARM, 1, (2 * CAL_ARM) + 1, C_YELLOW);
}

/**
 * @brief Compute calibration from 3 raw samples and save it to flash.
 * @return nothing
 */
static void cal_finish(void)
{
    touch_cal_t *c = touch_cal();
    /* point0 -> point1 changes screen X only: the raw axis that moved more is X */
    int dx0 = s_cal_raw[1][0] - s_cal_raw[0][0];
    int dy0 = s_cal_raw[1][1] - s_cal_raw[0][1];
    c->swap_xy = (abs(dy0) > abs(dx0));
    int ix = c->swap_xy ? 1 : 0;
    int iy = 1 - ix;
    float rx0 = (float)s_cal_raw[0][ix];
    float rx1 = (float)s_cal_raw[1][ix];
    float ry0 = (float)s_cal_raw[0][iy];
    float ry2 = (float)s_cal_raw[2][iy];
    if ((fabsf(rx1 - rx0) > CAL_MIN_SPAN) && (fabsf(ry2 - ry0) > CAL_MIN_SPAN))
    {
        c->ax = ((float)CAL_PT[1][0] - (float)CAL_PT[0][0]) / (rx1 - rx0);
        c->bx = (float)CAL_PT[0][0] - (c->ax * rx0);
        c->ay = ((float)CAL_PT[2][1] - (float)CAL_PT[0][1]) / (ry2 - ry0);
        c->by = (float)CAL_PT[0][1] - (c->ay * ry0);
        heater_status_t st;
        heater_get_status(&st);
        if ((st.state == HEATER_IDLE) || (st.state == HEATER_FAULT))
        {
            (void)touch_cal_save();
        }
    }
}

/**
 * @brief Switch screen and mark for redraw.
 * @param s new screen
 * @return nothing
 */
static void go(screen_t s)
{
    s_scr = s;
    s_dirty = true;
    if (s == SCR_CAL)
    {
        s_cal_step = 0;
    }
}

/**
 * @brief STOP button action: stop and clear a fault.
 * @return nothing
 */
static void stop_and_reset(void)
{
    heater_cmd_stop();
    heater_cmd_reset();
}

/**
 * @brief Touch handling of the main screen.
 * @param x,y screen coordinates, @param repeat true for auto-repeat events
 * @return nothing
 */
static void touch_main(int x, int y, bool repeat)
{
    heater_cfg_t *c = heater_cfg();
    if (!repeat && hit(&BTN_START, x, y))
    {
        heater_cmd_start();
    }
    else if (!repeat && hit(&BTN_STOP, x, y))
    {
        stop_and_reset();
    }
    else if (hit(&BTN_MINUS, x, y) && (c->power_pct > PWR_MIN_PCT))
    {
        c->power_pct -= PWR_STEP_PCT; /* less PDM power */
    }
    else if (hit(&BTN_PLUS, x, y) && (c->power_pct < PWR_MAX_PCT))
    {
        c->power_pct += PWR_STEP_PCT; /* more PDM power */
    }
    else if (!repeat && hit(&BTN_SET, x, y))
    {
        go(SCR_SET);
    }
    else if (!repeat && hit(&BTN_OPEN, x, y))
    {
        go(SCR_OPEN);
    }
    else
    {
        /* touch outside any button */
    }
}

/**
 * @brief Touch handling of the open-loop screen.
 * @param x,y screen coordinates, @param repeat true for auto-repeat events, @param now_ms current time
 * @return nothing
 */
static void touch_open(int x, int y, bool repeat, uint32_t now_ms)
{
    bool fast = repeat && ((now_ms - s_press_ms) > UI_FAST_AFTER_MS);
    if (!repeat && hit(&BTN_START, x, y))
    {
        heater_cmd_open();
    }
    else if (!repeat && hit(&BTN_STOP, x, y))
    {
        stop_and_reset();
    }
    else if (hit(&BTN_MINUS, x, y))
    {
        open_step(-1, fast);
    }
    else if (hit(&BTN_PLUS, x, y))
    {
        open_step(+1, fast);
    }
    else if (!repeat && hit(&BTN_OBACK, x, y))
    {
        go(SCR_MAIN);
    }
    else if (!repeat && hit(&ROW_F, x, y))
    {
        s_open_sel = 0;
    }
    else if (!repeat && hit(&ROW_D, x, y))
    {
        s_open_sel = 1;
    }
    else
    {
        /* touch outside any button */
    }
}

/**
 * @brief Touch handling of the settings screen.
 * @param x,y screen coordinates, @param repeat true for auto-repeat events
 * @return nothing
 */
static void touch_settings(int x, int y, bool repeat)
{
    param_t p[PARAMS_MAX];
    int n = params(p);
    bool redraw = true;
    if (hit(&BTN_UP, x, y) && (s_sel > 0))
    {
        s_sel--;
    }
    else if (hit(&BTN_DOWN, x, y) && (s_sel < (n - 1)))
    {
        s_sel++;
    }
    else if (hit(&BTN_DEC, x, y))
    {
        settings_step(-1);
    }
    else if (hit(&BTN_INC, x, y))
    {
        settings_step(+1);
    }
    else if (!repeat && hit(&BTN_BACK, x, y))
    {
        go(SCR_MAIN);
        redraw = false; /* go() already marked the new screen */
    }
    else if (!repeat && hit(&BTN_CAL, x, y))
    {
        go(SCR_CAL);
        redraw = false;
    }
    else if (!repeat && (y >= ROW_Y0) && (y < (ROW_Y0 + (ROWS_VISIBLE * ROW_H))))
    {
        int k = s_top + ((y - ROW_Y0) / ROW_H);
        if (k < n)
        {
            s_sel = k;
        }
    }
    else
    {
        /* touch outside any control */
    }
    if (redraw)
    {
        s_dirty = true;
    }
}

/**
 * @brief Handle a touch event (press edge or auto-repeat).
 * @param x,y screen coordinates, @param repeat true for auto-repeat events, @param now_ms current time
 * @return nothing
 */
static void on_touch(int x, int y, bool repeat, uint32_t now_ms)
{
    if (s_scr == SCR_MAIN)
    {
        touch_main(x, y, repeat);
    }
    else if (s_scr == SCR_OPEN)
    {
        touch_open(x, y, repeat, now_ms);
    }
    else if (s_scr == SCR_SET)
    {
        touch_settings(x, y, repeat);
    }
    else
    {
        /* SCR_CAL is handled in ui_poll() */
    }
}

/**
 * @brief Calibration screen: draw the target and record one raw touch per target.
 * @param was_down [in/out] touch state of the previous call
 * @return nothing
 */
static void cal_poll(bool *was_down)
{
    if (s_dirty)
    {
        cal_draw();
        s_dirty = false;
    }
    int rx;
    int ry;
    bool down = touch_raw(&rx, &ry);
    if (down && !*was_down)
    {
        sleep_ms(UI_CAL_SETTLE_MS);
        if (touch_raw(&rx, &ry))
        {
            s_cal_raw[s_cal_step][0] = rx;
            s_cal_raw[s_cal_step][1] = ry;
            s_cal_step++;
            if (s_cal_step >= CAL_POINTS)
            {
                cal_finish();
                go(SCR_MAIN);
            }
            else
            {
                s_dirty = true;
            }
        }
    }
    *was_down = down;
}

/**
 * @brief Init LCD + touch; start in calibration when no calibration is stored.
 * @return nothing
 */
void ui_init(void)
{
    lcd_init();
    touch_init();
    go((touch_cal()->variant < 0) ? SCR_CAL : SCR_MAIN);
}

/**
 * @brief Call from the core0 main loop (~every 15 ms): touch handling + redraw.
 *        Also feeds the heater UI heartbeat.
 * @return nothing
 */
void ui_poll(void)
{
    static uint32_t last_draw;
    static uint32_t repeat_ms; /**< time of the last auto-repeat event */
    static bool was_down;
    uint32_t now = to_ms_since_boot(get_absolute_time());
    heater_kick();

    if (s_scr == SCR_CAL)
    {
        cal_poll(&was_down);
    }
    else
    {
        int x;
        int y;
        bool down = touch_read(&x, &y);
        if (down && !was_down)
        {
            s_press_ms = now;
            repeat_ms = now;
            on_touch(x, y, false, now);
        }
        else if (down && ((now - s_press_ms) > UI_REPEAT_DELAY_MS) && ((now - repeat_ms) > UI_REPEAT_MS))
        {
            repeat_ms = now;
            on_touch(x, y, true, now);
        }
        else
        {
            /* no touch event */
        }
        was_down = down;

        if (s_dirty)
        {
            if (s_scr == SCR_MAIN)
            {
                main_static();
            }
            else if (s_scr == SCR_OPEN)
            {
                open_static();
            }
            else
            {
                settings_draw();
            }
            s_dirty = false;
            last_draw = 0u;
        }
        if (((s_scr == SCR_MAIN) || (s_scr == SCR_OPEN)) && ((now - last_draw) >= UI_REFRESH_MS))
        {
            last_draw = now;
            heater_status_t st;
            heater_get_status(&st);
            if (s_scr == SCR_MAIN)
            {
                main_values(&st);
            }
            else
            {
                open_values(&st);
            }
        }
    }
}

/**
 * @brief Restart touch calibration (debug console / button combo).
 * @return nothing
 */
void ui_start_cal(void)
{
    go(SCR_CAL);
}
