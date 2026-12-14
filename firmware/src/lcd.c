/**
 * @file lcd.c
 * @brief ILI9341 driver on PIO1 (8-bit 8080 write bus). RS/CS/RST are SIO GPIOs.
 *        The bus pins are temporarily released for resistive-touch measurement.
 */
#include "lcd.h"

#include <string.h>

#include "board_pins.h"
#include "font8x16.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "lcd.pio.h"
#include "pico/time.h"

/* bus and timing */
#define BUS_BITS     8u   /**< D0..D7 */
#define BUS_CLKDIV   4.0f /**< PIO clock 125 MHz / 4 -> 128 ns per byte */
#define RST_HIGH_MS  5u   /**< RST high before the reset pulse */
#define RST_PULSE_MS 20u  /**< RST low */
#define RST_WAIT_MS  150u /**< wait after reset release */
#define INIT_WAIT_MS 150u /**< wait after commands flagged INIT_DELAY */
#define ADDR_BYTES   4    /**< CASET / PASET: start and end, 16 bit each */
/* font */
#define FONT_FIRST 32u   /**< first glyph in FONT8X16 (space) */
#define FONT_LAST  126u  /**< last glyph ('~') */
#define FONT_MSB   0x80u /**< leftmost pixel of a glyph row */

static PIO s_lcd_pio = pio1;
static uint s_lcd_sm;

/* ILI9341 command codes (datasheet V1.11, chapter 8). */
#define ILI_SWRESET  0x01 /**< software reset, wait 5..120 ms */
#define ILI_SLPOUT   0x11 /**< sleep out (DC/DC on), wait 120 ms */
#define ILI_GAMSET   0x26 /**< gamma curve select */
#define ILI_DISPON   0x29 /**< display on */
#define ILI_CASET    0x2A /**< column address set: x start, x end (16 bit each) */
#define ILI_PASET    0x2B /**< page (row) address set: y start, y end */
#define ILI_RAMWR    0x2C /**< memory write: pixels follow */
#define ILI_MADCTL   0x36 /**< memory access control (orientation, RGB/BGR) */
#define ILI_COLMOD   0x3A /**< pixel format */
#define ILI_FRMCTR1  0xB1 /**< frame rate (normal mode) */
#define ILI_DFUNCTR  0xB6 /**< display function control */
#define ILI_PWCTR1   0xC0 /**< power control 1: GVDD level */
#define ILI_PWCTR2   0xC1 /**< power control 2: step-up factor */
#define ILI_VMCTR1   0xC5 /**< VCOM control 1: VCOMH / VCOML */
#define ILI_VMCTR2   0xC7 /**< VCOM control 2: VCOM offset */
#define ILI_PWCTRA   0xCB /**< power control A: REG_VD, VBC */
#define ILI_PWCTRB   0xCF /**< power control B */
#define ILI_GMCTRP1  0xE0 /**< positive gamma correction (15 bytes) */
#define ILI_GMCTRN1  0xE1 /**< negative gamma correction (15 bytes) */
#define ILI_DTCA     0xE8 /**< driver timing control A */
#define ILI_DTCB     0xEA /**< driver timing control B */
#define ILI_PWRSEQ   0xED /**< power-on sequence control */
#define ILI_UNDOC_EF 0xEF /**< not in the datasheet; part of the common vendor init */
#define ILI_EN3G     0xF2 /**< 3-gamma function enable */
#define ILI_PUMPRC   0xF7 /**< pump ratio control */

/* Parameter values. Where the datasheet does not give a clear meaning, the vendor
   (panel maker) recommended bytes are kept and named *_VENDOR. */
#define UNDOC_EF_VENDOR   0x03, 0x80, 0x02             /**< undocumented register */
#define PWCTRB_VENDOR     0x00, 0xC1, 0x30             /**< power control B (0x30: ESD protection on) */
#define PWRSEQ_VENDOR     0x64, 0x03, 0x12, 0x81       /**< soft start, power-on order, DDVDH enhance */
#define DTCA_VENDOR       0x85, 0x00, 0x78             /**< gate non-overlap, EQ and pre-charge timing */
#define PWCTRA_VD16_VBC56 0x39, 0x2C, 0x00, 0x34, 0x02 /**< REG_VD = 1.6 V, VBC = 5.6 V */
#define PUMP_DDVDH_2VCI   0x20                         /**< DDVDH = 2 x VCI */
#define DTCB_ZERO         0x00, 0x00                   /**< gate driver timing: 0 units */
#define PWCTR1_GVDD460    0x23                         /**< GVDD = 4.60 V */
#define PWCTR2_STEPUP     0x10                         /**< step-up circuit factor */
#define VMCTR1_425_M150   0x3E, 0x28                   /**< VCOMH = 4.25 V, VCOML = -1.5 V */
#define VMCTR2_VENDOR     0x86                         /**< VCOM offset */
#define COLMOD_16BPP      0x55                         /**< RGB565, 16 bit per pixel */
#define FRMCTR1_79HZ      0x00, 0x18                   /**< fosc/1, 24 clocks per line = 79 Hz */
#define DFUNCTR_320LINES  0x08, 0x82, 0x27             /**< scan mode, normally white, 320 lines */
#define EN3G_OFF          0x00                         /**< 3-gamma control disabled */
#define GAMMA_CURVE1      0x01                         /**< gamma curve 1 (G2.2) */
#define GAMMA_POS_VENDOR  0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08, 0x4E, 0xF1, 0x37, 0x07, 0x10, 0x03, 0x0E, 0x09, 0x00
#define GAMMA_NEG_VENDOR  0x00, 0x0E, 0x14, 0x03, 0x11, 0x07, 0x31, 0xC1, 0x48, 0x08, 0x0F, 0x0C, 0x31, 0x36, 0x0F

/* Init table encoding: command, count, data...; count | INIT_DELAY = wait 150 ms after. */
#define INIT_DELAY 0x80 /**< flag in the count byte: wait 150 ms after the command */
#define INIT_NMASK 0x7F /**< mask of the data byte count */
#define INIT_END   0x00 /**< table terminator (command 0x00 = NOP is never sent) */

/** Table entry: command, byte count (computed by the compiler), data bytes. */
#define INIT_CMD(c, ...) (c), (uint8_t)sizeof((const uint8_t[]){__VA_ARGS__}), __VA_ARGS__
/** Table entry without data, followed by a 150 ms wait. */
#define INIT_CMD_WAIT(c) (c), INIT_DELAY

/** ILI9341 init sequence, consumed by lcd_init(). */
// clang-format off
static const uint8_t s_init_seq[] = {
    INIT_CMD_WAIT(ILI_SWRESET),
    INIT_CMD(ILI_UNDOC_EF, UNDOC_EF_VENDOR),
    INIT_CMD(ILI_PWCTRB,   PWCTRB_VENDOR),
    INIT_CMD(ILI_PWRSEQ,   PWRSEQ_VENDOR),
    INIT_CMD(ILI_DTCA,     DTCA_VENDOR),
    INIT_CMD(ILI_PWCTRA,   PWCTRA_VD16_VBC56),
    INIT_CMD(ILI_PUMPRC,   PUMP_DDVDH_2VCI),
    INIT_CMD(ILI_DTCB,     DTCB_ZERO),
    INIT_CMD(ILI_PWCTR1,   PWCTR1_GVDD460),
    INIT_CMD(ILI_PWCTR2,   PWCTR2_STEPUP),
    INIT_CMD(ILI_VMCTR1,   VMCTR1_425_M150),
    INIT_CMD(ILI_VMCTR2,   VMCTR2_VENDOR),
    INIT_CMD(ILI_MADCTL,   LCD_MADCTL),          /* orientation, see board_pins.h */
    INIT_CMD(ILI_COLMOD,   COLMOD_16BPP),
    INIT_CMD(ILI_FRMCTR1,  FRMCTR1_79HZ),
    INIT_CMD(ILI_DFUNCTR,  DFUNCTR_320LINES),
    INIT_CMD(ILI_EN3G,     EN3G_OFF),
    INIT_CMD(ILI_GAMSET,   GAMMA_CURVE1),
    INIT_CMD(ILI_GMCTRP1,  GAMMA_POS_VENDOR),
    INIT_CMD(ILI_GMCTRN1,  GAMMA_NEG_VENDOR),
    INIT_CMD_WAIT(ILI_SLPOUT),
    INIT_CMD_WAIT(ILI_DISPON),
    INIT_END,
};
// clang-format on

/**
 * @brief Block until all queued bytes are clocked out (SM stalled on empty FIFO).
 * @return nothing
 */
static void wait_idle(void)
{
    uint32_t mask = 1u << (PIO_FDEBUG_TXSTALL_LSB + s_lcd_sm);
    s_lcd_pio->fdebug = mask;
    while ((s_lcd_pio->fdebug & mask) == 0u)
    {
        tight_loop_contents();
    }
}

/**
 * @brief Queue one byte on the bus (blocking when FIFO is full).
 * @param b byte
 * @return nothing
 */
static inline void put8(uint8_t b)
{
    pio_sm_put_blocking(s_lcd_pio, s_lcd_sm, b);
}

/**
 * @brief Send a command byte (RS low).
 * @param c command
 * @return nothing
 */
static void cmd(uint8_t c)
{
    wait_idle();
    gpio_put(PIN_LCD_RS, false);
    put8(c);
    wait_idle();
    gpio_put(PIN_LCD_RS, true);
}

/**
 * @brief Send a command followed by parameter bytes.
 * @param c command, @param d parameters, @param n parameter count
 * @return nothing
 */
static void cmd_data(uint8_t c, const uint8_t *d, int n)
{
    cmd(c);
    for (int i = 0; i < n; i++)
    {
        put8(d[i]);
    }
}

/**
 * @brief Set drawing window and start memory write.
 * @param x,y top-left, @param w,h size in pixels
 * @return nothing
 */
static void window(int x, int y, int w, int h)
{
    const uint32_t x0 = (uint32_t)x;
    const uint32_t x1 = (uint32_t)((x + w) - 1);
    const uint32_t y0 = (uint32_t)y;
    const uint32_t y1 = (uint32_t)((y + h) - 1);
    const uint8_t ca[ADDR_BYTES] = {(uint8_t)(x0 >> 8u), (uint8_t)x0, (uint8_t)(x1 >> 8u), (uint8_t)x1};
    const uint8_t pa[ADDR_BYTES] = {(uint8_t)(y0 >> 8u), (uint8_t)y0, (uint8_t)(y1 >> 8u), (uint8_t)y1};
    cmd_data(ILI_CASET, ca, ADDR_BYTES);
    cmd_data(ILI_PASET, pa, ADDR_BYTES);
    cmd(ILI_RAMWR);
}

/**
 * @brief Hand D0..D7 and WR to PIO1 (after init or touch measurement).
 * @return nothing
 */
void lcd_bus_reclaim(void)
{
    for (uint i = 0u; i < BUS_BITS; i++)
    {
        pio_gpio_init(s_lcd_pio, PIN_LCD_D0 + i);
    }
    pio_gpio_init(s_lcd_pio, PIN_LCD_WR);
    gpio_init(PIN_LCD_RS);
    gpio_set_dir(PIN_LCD_RS, GPIO_OUT);
    gpio_put(PIN_LCD_RS, true);
    gpio_init(PIN_LCD_CS);
    gpio_set_dir(PIN_LCD_CS, GPIO_OUT);
    gpio_put(PIN_LCD_CS, false);
}

/**
 * @brief Finish pending writes and deselect the LCD so touch.c may use the pins.
 *        WR is parked high by PIO until touch.c takes it over.
 * @return nothing
 */
void lcd_bus_release(void)
{
    wait_idle();
    gpio_put(PIN_LCD_CS, true);
}

/**
 * @brief Init PIO bus, reset and configure ILI9341 (RGB565, landscape), clear screen.
 * @return nothing
 */
/**
 * @brief One-time setup of the PIO1 state machine that drives the 8080 bus.
 * @return nothing
 */
static void bus_setup(void)
{
    s_lcd_sm = (uint)pio_claim_unused_sm(s_lcd_pio, true);
    uint off = pio_add_program(s_lcd_pio, &lcd_par8_program);
    pio_sm_config c = lcd_par8_program_get_default_config(off);
    sm_config_set_out_pins(&c, PIN_LCD_D0, BUS_BITS);
    sm_config_set_sideset_pins(&c, PIN_LCD_WR);
    sm_config_set_out_shift(&c, true, true, BUS_BITS);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&c, BUS_CLKDIV);
    pio_sm_set_pins_with_mask(s_lcd_pio, s_lcd_sm, 1u << PIN_LCD_WR, (0xFFu << PIN_LCD_D0) | (1u << PIN_LCD_WR));
    pio_sm_set_consecutive_pindirs(s_lcd_pio, s_lcd_sm, PIN_LCD_D0, BUS_BITS, true);
    pio_sm_set_consecutive_pindirs(s_lcd_pio, s_lcd_sm, PIN_LCD_WR, 1u, true);
    pio_sm_init(s_lcd_pio, s_lcd_sm, off, &c);
    pio_sm_set_enabled(s_lcd_pio, s_lcd_sm, true);
}

/**
 * @brief Init PIO bus (first call only), reset and configure ILI9341 (RGB565, landscape), clear screen.
 * @return nothing
 */
void lcd_init(void)
{
    static bool s_pio_ready;
    if (!s_pio_ready)
    {
        bus_setup();
        s_pio_ready = true;
    }
    lcd_bus_reclaim();

    gpio_init(PIN_LCD_RST);
    gpio_set_dir(PIN_LCD_RST, GPIO_OUT);
    gpio_put(PIN_LCD_RST, true);
    sleep_ms(RST_HIGH_MS);
    gpio_put(PIN_LCD_RST, false);
    sleep_ms(RST_PULSE_MS);
    gpio_put(PIN_LCD_RST, true);
    sleep_ms(RST_WAIT_MS);

    size_t i = 0u;
    while (s_init_seq[i] != INIT_END)
    {
        const uint8_t c0 = s_init_seq[i];
        const uint8_t n = s_init_seq[i + 1u];
        const size_t nd = (size_t)n & (size_t)INIT_NMASK;
        cmd_data(c0, &s_init_seq[i + 2u], (int)nd);
        i += 2u + nd;
        if (((uint32_t)n & (uint32_t)INIT_DELAY) != 0u)
        {
            wait_idle();
            sleep_ms(INIT_WAIT_MS);
        }
    }
    lcd_fill(C_BLACK);
}

/**
 * @brief Fill a rectangle (clipped to the screen).
 * @param x,y top-left [px], @param w,h size [px], @param color RGB565
 * @return nothing
 */
void lcd_fill_rect(int x, int y, int w, int h, uint16_t color)
{
    int x0 = x;
    int y0 = y;
    int ww = w;
    int hh = h;
    if (x0 < 0)
    {
        ww += x0;
        x0 = 0;
    }
    if (y0 < 0)
    {
        hh += y0;
        y0 = 0;
    }
    if ((x0 + ww) > LCD_W)
    {
        ww = LCD_W - x0;
    }
    if ((y0 + hh) > LCD_H)
    {
        hh = LCD_H - y0;
    }
    if ((ww > 0) && (hh > 0))
    {
        window(x0, y0, ww, hh);
        const uint8_t hi = (uint8_t)((uint32_t)color >> 8u);
        const uint8_t lo = (uint8_t)((uint32_t)color & 0xFFu);
        for (int i = ww * hh; i > 0; i--)
        {
            put8(hi);
            put8(lo);
        }
    }
}

/** @brief Fill the whole screen. @param color RGB565 @return nothing */
void lcd_fill(uint16_t color)
{
    lcd_fill_rect(0, 0, LCD_W, LCD_H, color);
}

/**
 * @brief Width of a string in pixels.
 * @param s text, @param scale integer magnification
 * @return width [px]
 */
int lcd_text_width(const char *s, int scale)
{
    return (int)strlen(s) * LCD_FONT_W * scale;
}

/**
 * @brief Draw text with opaque background (overwrites old text in place).
 * @param x,y top-left [px], @param s ASCII text, @param fg,bg RGB565, @param scale 1..4
 * @return nothing
 */
void lcd_text(int x, int y, const char *s, uint16_t fg, uint16_t bg, int scale)
{
    const int cw = LCD_FONT_W * scale; /* glyph cell width [px] */
    int cx = x;
    for (size_t k = 0u; (s[k] != '\0') && ((cx + cw) <= LCD_W); k++)
    {
        uint32_t ch = (uint32_t)(unsigned char)s[k];
        if ((ch < FONT_FIRST) || (ch > FONT_LAST))
        {
            ch = (uint32_t)'?';
        }
        const uint8_t *g = FONT8X16[ch - FONT_FIRST];
        window(cx, y, cw, LCD_FONT_H * scale);
        for (int row = 0; row < LCD_FONT_H; row++)
        {
            for (int sy = 0; sy < scale; sy++)
            {
                for (uint32_t col = 0u; col < (uint32_t)LCD_FONT_W; col++)
                {
                    const uint16_t c = (((uint32_t)g[row] & (FONT_MSB >> col)) != 0u) ? fg : bg;
                    for (int sx = 0; sx < scale; sx++)
                    {
                        put8((uint8_t)((uint32_t)c >> 8u));
                        put8((uint8_t)((uint32_t)c & 0xFFu));
                    }
                }
            }
        }
        cx += cw;
    }
}

/**
 * @brief Send a raw command + parameters (debug console).
 * @param c command byte, @param d parameter bytes, @param n count
 * @return nothing
 */
void lcd_cmd(uint8_t c, const uint8_t *d, int n)
{
    cmd_data(c, d, n);
    wait_idle();
}

/**
 * @brief Change PIO bus clock divider (slower WR strobe for debugging).
 * @param div divider of 125 MHz (default 4; WR period = 4 * div cycles)
 * @return nothing
 */
void lcd_set_clkdiv(float div)
{
    wait_idle();
    pio_sm_set_clkdiv(s_lcd_pio, s_lcd_sm, div);
}

/**
 * @brief Raw bus write with chosen RS level (debug: other controllers, 16-bit registers).
 * @param rs RS/DC level (0 = index/command, 1 = data), @param d bytes, @param n count
 * @return nothing
 */
void lcd_raw(bool rs, const uint8_t *d, int n)
{
    wait_idle();
    gpio_put(PIN_LCD_RS, rs);
    for (int i = 0; i < n; i++)
    {
        put8(d[i]);
    }
    wait_idle();
    gpio_put(PIN_LCD_RS, 1);
}
