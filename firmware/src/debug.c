/**
 * @file debug.c
 * @brief USB-serial debug console: pin levels for multimeter checks, wiring test through
 *        the touch foil, raw LCD commands, colour fills, slow bus.
 *        Commands end with Enter. "help" lists them.
 *
 * MISRA C:2012 deviations in this file: Rule 21.6 (console I/O via <stdio.h>), Rule 11.4
 * (calinfo reads the calibration sector through the XIP flash window).
 */
#include "debug.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board_pins.h"
#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "heater_ctrl.h"
#include "scpi.h"
#include "lcd.h"
#include "ui.h"
#include "touch.h"
#include "hardware/flash.h"
#include "pico/stdlib.h"

#define ADC_GPIO0      26u     /**< GPIO of ADC input 0 */
#define ADC_SETTLE_US  50u     /**< settle time after switching the ADC input */
#define ADC_AVG        8u      /**< readings averaged */
#define ADC_FULL       4095u   /**< 12-bit full scale */
#define VREF_MV        3300u   /**< ADC reference [mV] */
#define WIRE_DATA_PINS 8u      /**< LCD data pins driven by the wiring test */
#define WALK_HOLD_MS   2000u   /**< hold time per pin in "walk" */
#define RST_PULSE_MS   20u     /**< ILI9325 reset pulse */
#define RST_WAIT_MS    150u    /**< wait after reset */
#define SEQ_DELAY      0xFFFFu /**< init9325 table: next value is a delay [ms] */
#define REG_GRAM_X     0x20u   /**< ILI9325 GRAM address X */
#define REG_GRAM_Y     0x21u   /**< ILI9325 GRAM address Y */
#define REG_GRAM_WR    0x22u   /**< ILI9325 GRAM write */
#define MAGENTA_HI     0xF8u   /**< RGB565 magenta 0xF81F */
#define MAGENTA_LO     0x1Fu
#define RGB565_RED     ((uint16_t)0xF800u)
#define RGB565_GREEN   ((uint16_t)0x07E0u)
#define RGB565_BLUE    ((uint16_t)0x001Fu)
#define CMD_MAX_DATA   16 /**< data bytes accepted by "cmd" */
#define HEX            16 /**< number base of hex arguments */
#define DEC            10 /**< number base of decimal arguments */
#define HZ_PER_KHZ     1000.0f
#define PERCENT        100.0f
#define LINE_BUF       80 /**< console line length */

static bool s_pause;          /**< UI stopped, console owns the LCD pins */
static bool s_status = false; /**< periodic status print enabled */

/** LCD pin with its name (multimeter / wiring checks). */
typedef struct
{
    uint pin;
    const char *name;
} pin_name_t;

// clang-format off
static const pin_name_t PINS[] = {
    {PIN_LCD_D0,     "LCD_D0"}, {PIN_LCD_D0 + 1u, "LCD_D1"}, {PIN_LCD_D0 + 2u, "LCD_D2"},
    {PIN_LCD_D0 + 3u, "LCD_D3"}, {PIN_LCD_D0 + 4u, "LCD_D4"}, {PIN_LCD_D0 + 5u, "LCD_D5"},
    {PIN_LCD_D0 + 6u, "LCD_D6"}, {PIN_LCD_D0 + 7u, "LCD_D7"}, {PIN_LCD_WR, "LCD_WR"},
    {PIN_LCD_RS, "LCD_RS"},     {PIN_LCD_CS, "LCD_CS"},     {PIN_LCD_RST, "LCD_RST"},
};
// clang-format on
#define NPINS (sizeof PINS / sizeof PINS[0])

/** @brief true while the console owns the LCD (UI must not run). @return flag */
bool debug_ui_paused(void)
{
    return s_pause;
}
/** @brief true when the 1 s status line should be printed. @return flag */
bool debug_status_on(void)
{
    return s_status;
}

/**
 * @brief Parse an integer argument (errno-checked strtol).
 * @param s text, @param base number base
 * @return value, 0 on a missing, invalid or out-of-range number
 */
static long parse_long(const char *s, int base)
{
    errno = 0;
    long v = strtol(s, NULL, base);
    if (errno != 0)
    {
        v = 0;
    }
    return v;
}

/**
 * @brief Parse a float argument (errno-checked strtof).
 * @param s text
 * @return value, 0 on a missing, invalid or out-of-range number
 */
static float parse_float(const char *s)
{
    errno = 0;
    float v = strtof(s, NULL);
    if (errno != 0)
    {
        v = 0.0f;
    }
    return v;
}

/**
 * @brief Parse a 0/1 level argument.
 * @param s text
 * @return true for a non-zero number
 */
static bool parse_level(const char *s)
{
    return (parse_long(s, DEC) != 0);
}

/**
 * @brief Drive a GPIO as push-pull output.
 * @param pin GPIO, @param v level
 * @return nothing
 */
static void drive(uint pin, bool v)
{
    gpio_init(pin);
    gpio_put(pin, v);
    gpio_set_dir(pin, GPIO_OUT);
}

/**
 * @brief True for LCD pins only (the console must never touch the gate-drive pins).
 * @param pin GPIO
 * @return true when pin is one of PINS[]
 */
static bool is_lcd_pin(uint pin)
{
    bool found = false;
    for (size_t i = 0u; (!found) && (i < NPINS); i++)
    {
        found = (PINS[i].pin == pin);
    }
    return found;
}

/**
 * @brief Read an ADC pin (GP26..28) averaged, in millivolts.
 * @param pin GPIO 26..28
 * @return voltage [mV]
 */
static int adc_mv(uint pin)
{
    adc_gpio_init(pin);
    adc_select_input(pin - ADC_GPIO0);
    sleep_us(ADC_SETTLE_US);
    uint32_t s = 0u;
    for (uint32_t i = 0u; i < ADC_AVG; i++)
    {
        s += (uint32_t)adc_read();
    }
    return (int)(((s / ADC_AVG) * VREF_MV) / ADC_FULL);
}

/**
 * @brief Wiring test through the touch foil: drive XP/YM candidates, read RS/CS/WR via ADC.
 *        A connected foil pulls the ADC pin towards the driven level (~foil resistance).
 * @return nothing (prints a table)
 */
static void wire_test(void)
{
    const uint adc_pins[3] = {PIN_LCD_RS, PIN_LCD_CS, PIN_LCD_WR};
    const char *const adc_names[3] = {"RS", "CS", "WR"};
    (void)printf("drive pin -> mV on RS / CS / WR (others hi-Z). Expect ~3300 or ~0 where foil connects,\n"
                 "~mid/float elsewhere. Variant A: D0-RS, D1-CS. Variant B: D6-RS, D7-WR.\n");
    for (uint d = 0u; d < WIRE_DATA_PINS; d++)
    {
        for (size_t i = 0u; i < NPINS; i++)
        {
            gpio_init(PINS[i].pin);
            gpio_set_dir(PINS[i].pin, GPIO_IN);
            gpio_pull_down(PINS[i].pin);
        }
        drive(PIN_LCD_D0 + d, true);
        (void)printf("  D%u=1:", d);
        for (size_t a = 0u; a < 3u; a++)
        {
            gpio_pull_down(adc_pins[a]);
            (void)printf("  %s=%4d", adc_names[a], adc_mv(adc_pins[a]));
        }
        (void)printf("\n");
    }
}

/**
 * @brief Hold every LCD pin high for 2 s one after another (others low) - follow with a meter.
 * @return nothing
 */
static void walk(void)
{
    for (size_t i = 0u; i < NPINS; i++)
    {
        drive(PINS[i].pin, false);
    }
    for (size_t i = 0u; i < NPINS; i++)
    {
        (void)printf("  %-7s (GP%2u) = 1 for 2 s\n", PINS[i].name, PINS[i].pin);
        gpio_put(PINS[i].pin, true);
        sleep_ms(WALK_HOLD_MS);
        gpio_put(PINS[i].pin, false);
    }
}

/**
 * @brief Write one 16-bit register (ILI9325/ST7781/ILI9328 family: 16-bit index then data).
 * @param reg register index, @param val value
 * @return nothing
 */
static void w16(uint16_t reg, uint16_t val)
{
    const uint8_t a[2] = {(uint8_t)((uint32_t)reg >> 8u), (uint8_t)reg};
    const uint8_t b[2] = {(uint8_t)((uint32_t)val >> 8u), (uint8_t)val};
    lcd_raw(false, a, 2);
    lcd_raw(true, b, 2);
}

/**
 * @brief Reset + ILI9325/ILI9328/ST7781 init, then fill the screen magenta.
 * @return nothing
 */
static void init9325(void)
{
    /* register, value pairs from the vendor init; SEQ_DELAY, ms = wait */
    // clang-format off
    static const uint16_t seq[] = {
        0xE5, 0x78F0, 0x01, 0x0100, 0x02, 0x0700, 0x03, 0x1030, 0x04, 0x0000, 0x08, 0x0207,
        0x09, 0x0000, 0x0A, 0x0000, 0x0C, 0x0000, 0x0D, 0x0000, 0x0F, 0x0000, 0x10, 0x0000,
        0x11, 0x0007, 0x12, 0x0000, 0x13, 0x0000, 0x07, 0x0001, SEQ_DELAY, 200,
        0x10, 0x1690, 0x11, 0x0227, SEQ_DELAY, 50, 0x12, 0x000D, SEQ_DELAY, 50, 0x13, 0x1200,
        0x29, 0x000A, 0x2B, 0x000D, SEQ_DELAY, 50, 0x20, 0x0000, 0x21, 0x0000,
        0x50, 0x0000, 0x51, 0x00EF, 0x52, 0x0000, 0x53, 0x013F, 0x60, 0xA700, 0x61, 0x0001,
        0x6A, 0x0000, 0x80, 0, 0x81, 0, 0x82, 0, 0x83, 0, 0x84, 0, 0x85, 0,
        0x90, 0x0010, 0x92, 0x0000, 0x07, 0x0133, SEQ_DELAY, 50,
    };
    // clang-format on
    lcd_bus_reclaim();
    drive(PIN_LCD_RST, false);
    sleep_ms(RST_PULSE_MS);
    gpio_put(PIN_LCD_RST, true);
    sleep_ms(RST_WAIT_MS);
    for (size_t i = 0u; i < (sizeof seq / sizeof seq[0]); i += 2u)
    {
        if (seq[i] == SEQ_DELAY)
        {
            sleep_ms((uint32_t)seq[i + 1u]);
        }
        else
        {
            w16(seq[i], seq[i + 1u]);
        }
    }
    w16(REG_GRAM_X, 0u);
    w16(REG_GRAM_Y, 0u);
    const uint8_t idx[2] = {0x00u, REG_GRAM_WR};
    const uint8_t px[2] = {MAGENTA_HI, MAGENTA_LO};
    lcd_raw(false, idx, 2);
    for (int i = 0; i < (LCD_W * LCD_H); i++)
    {
        lcd_raw(true, px, 2);
    }
}

/** @brief Print the command list. @return nothing */
static void help(void)
{
    (void)printf("\n--- debug console ---\n"
                 "help             this list\n"
                 "q                status print on/off\n"
                 "pause / resume   stop UI (console owns LCD pins) / reinit LCD + UI\n"
                 "pin <gp> <0|1>   set LCD GPIO level (multimeter); 'pin all 0|1' = all LCD pins\n"
                 "walk             each LCD pin high 2 s in turn\n"
                 "wire             wiring test through touch foil (ADC on RS/CS/WR)\n"
                 "init             reset + ILI9341 init sequence\n"
                 "fill <r|g|b|w|k> fill screen\n"
                 "cmd <hex> [..]   raw LCD command + data bytes, e.g. 'cmd 29', 'cmd 36 e8'\n"
                 "div <n>          PIO bus clock divider (default 4, try 100 = slow)\n"
                 "rst <0|1>        LCD_RST level\n"
                 "calinfo/calsave  show / store touch calibration\n"
                 "open [kHz] [%%]  open loop: fixed f + duty (e.g. 'open 80 50'), again to change\n"
                 "stop             outputs off / clear fault\n"
                 "cal              restart touch calibration (or hold STOP at power-up)\n"
                 "init9325         ILI9325/9328/ST7781 init + magenta fill\n"
                 "w16 <reg> <val>  16-bit register write (hex)\n");
}

/**
 * @brief Console commands that drive LCD pins or the LCD controller directly.
 * @param t command word, @param a1,a2 first two arguments or NULL
 * @return true when t was one of these commands
 */
static bool exec_lcd(const char *t, const char *a1, const char *a2)
{
    bool done = true;
    if ((strcmp(t, "pin") == 0) && (a1 != NULL) && (a2 != NULL))
    {
        s_pause = true;
        if (strcmp(a1, "all") == 0)
        {
            for (size_t i = 0u; i < NPINS; i++)
            {
                drive(PINS[i].pin, parse_level(a2));
            }
            (void)printf("ok\n");
        }
        else
        {
            const long gp = parse_long(a1, DEC);
            if ((gp >= 0) && is_lcd_pin((uint)gp))
            {
                drive((uint)gp, parse_level(a2));
                (void)printf("ok\n");
            }
            else
            {
                (void)printf("only LCD pins allowed\n");
            }
        }
    }
    else if (strcmp(t, "walk") == 0)
    {
        s_pause = true;
        walk();
    }
    else if (strcmp(t, "wire") == 0)
    {
        s_pause = true;
        wire_test();
    }
    else if (strcmp(t, "init") == 0)
    {
        s_pause = true;
        lcd_init();
        (void)printf("init done\n");
    }
    else if ((strcmp(t, "fill") == 0) && (a1 != NULL))
    {
        s_pause = true;
        lcd_bus_reclaim();
        uint16_t c = C_BLACK;
        switch (a1[0])
        {
            case 'r': c = RGB565_RED; break;
            case 'g': c = RGB565_GREEN; break;
            case 'b': c = RGB565_BLUE; break;
            case 'w': c = C_WHITE; break;
            default: c = C_BLACK; break;
        }
        lcd_fill(c);
        (void)printf("filled\n");
    }
    else if ((strcmp(t, "div") == 0) && (a1 != NULL))
    {
        lcd_set_clkdiv(parse_float(a1));
        (void)printf("div %s\n", a1);
    }
    else if ((strcmp(t, "rst") == 0) && (a1 != NULL))
    {
        drive(PIN_LCD_RST, parse_level(a1));
        (void)printf("ok\n");
    }
    else if (strcmp(t, "init9325") == 0)
    {
        s_pause = true;
        init9325();
        (void)printf("9325 done\n");
    }
    else if ((strcmp(t, "w16") == 0) && (a1 != NULL) && (a2 != NULL))
    {
        s_pause = true;
        lcd_bus_reclaim();
        w16((uint16_t)parse_long(a1, HEX), (uint16_t)parse_long(a2, HEX));
        (void)printf("ok\n");
    }
    else
    {
        done = false;
    }
    return done;
}

/**
 * @brief "cmd <hex> [..]": raw LCD command with up to CMD_MAX_DATA data bytes.
 * @param a1 command byte text, @param a2 first data byte text or NULL (more follow via strtok)
 * @return nothing
 */
static void exec_cmd(const char *a1, const char *a2)
{
    s_pause = true;
    lcd_bus_reclaim();
    uint8_t d[CMD_MAX_DATA] = {0u};
    int n = 0;
    const uint8_t c = (uint8_t)parse_long(a1, HEX);
    const char *x = a2;
    while ((x != NULL) && (n < CMD_MAX_DATA))
    {
        d[n] = (uint8_t)parse_long(x, HEX);
        n++;
        x = strtok(NULL, " ");
    }
    lcd_cmd(c, d, n);
    (void)printf("cmd %02X + %d bytes\n", c, n);
}

/**
 * @brief Print the stored (flash) and active (RAM) touch calibration.
 * @return nothing
 */
static void calinfo(void)
{
    const touch_cal_t *f = (const touch_cal_t *)(XIP_BASE + PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE);
    const touch_cal_t *r = touch_cal();
    (void)printf("flash: magic=%08lx var=%d swap=%d ax=%.4f bx=%.1f ay=%.4f by=%.1f\n", (unsigned long)f->magic,
                 (int)f->variant, f->swap_xy ? 1 : 0, (double)f->ax, (double)f->bx, (double)f->ay, (double)f->by);
    (void)printf("ram:   magic=%08lx var=%d swap=%d ax=%.4f bx=%.1f ay=%.4f by=%.1f\n", (unsigned long)r->magic,
                 (int)r->variant, r->swap_xy ? 1 : 0, (double)r->ax, (double)r->bx, (double)r->ay, (double)r->by);
}

/**
 * @brief Execute one console line.
 * @param line zero-terminated command text (modified by strtok)
 * @return nothing
 */
static void exec(char *line)
{
    const char *t = strtok(line, " ");
    if (t != NULL)
    {
        const char *a1 = strtok(NULL, " ");
        const char *a2 = strtok(NULL, " ");
        if ((strcmp(t, "help") == 0) || (strcmp(t, "?") == 0))
        {
            help();
        }
        else if (strcmp(t, "q") == 0)
        {
            s_status = !s_status;
        }
        else if (strcmp(t, "pause") == 0)
        {
            s_pause = true;
            lcd_bus_release();
        }
        else if (strcmp(t, "resume") == 0)
        {
            lcd_init();
            s_pause = false;
            (void)printf("LCD reinit, UI running\n");
        }
        else if (exec_lcd(t, a1, a2))
        {
            /* handled */
        }
        else if ((strcmp(t, "cmd") == 0) && (a1 != NULL))
        {
            exec_cmd(a1, a2);
        }
        else if (strcmp(t, "cal") == 0)
        {
            lcd_init();
            s_pause = false;
            ui_start_cal();
            (void)printf("touch calibration\n");
        }
        else if (strcmp(t, "open") == 0)
        {
            heater_cfg_t *c = heater_cfg();
            if (a1 != NULL)
            {
                c->open_f_hz = parse_float(a1) * HZ_PER_KHZ;
            }
            if (a2 != NULL)
            {
                c->open_duty = parse_float(a2) / PERCENT;
            }
            heater_cmd_open();
            (void)printf("open loop f=%.2f kHz duty=%.0f %%\n", (double)(c->open_f_hz / HZ_PER_KHZ),
                         (double)(c->open_duty * PERCENT));
        }
        else if (strcmp(t, "stop") == 0)
        {
            heater_cmd_stop();
            heater_cmd_reset();
            (void)printf("stop\n");
        }
        else if (strcmp(t, "calinfo") == 0)
        {
            calinfo();
        }
        else if (strcmp(t, "calsave") == 0)
        {
            (void)printf("save %s\n", touch_cal_save() ? "OK" : "FAILED");
        }
        else
        {
            (void)printf("? '%s' - type help\n", t);
        }
    }
}

/**
 * @brief Non-blocking: collect characters from USB serial, run a command on Enter.
 * @return nothing
 */
void debug_poll(void)
{
    static char buf[LINE_BUF];
    static size_t n;
    int ch = getchar_timeout_us(0u);
    while (ch != PICO_ERROR_TIMEOUT)
    {
        if ((ch == (int)'\r') || (ch == (int)'\n'))
        {
            if (n > 0u)
            {
                buf[n] = '\0';
                if (!scpi_exec(buf)) /* SCPI: no echo */
                {
                    (void)printf("> %s\n", buf);
                    exec(buf);
                }
                n = 0u;
            }
        }
        else if (n < (sizeof buf - 1u))
        {
            buf[n] = (char)ch;
            n++;
        }
        else
        {
            /* line too long: drop the character */
        }
        ch = getchar_timeout_us(0u);
    }
}
