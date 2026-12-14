/**
 * @file lcd.h
 * @brief ILI9341 over 8-bit parallel bus (PIO1), simple drawing + 8x16 text.
 */
#pragma once
#include <stdint.h>
#include <stdbool.h>

/* ILI9341 MADCTL bits (memory access control, orientation). */
#define MADCTL_MY  0x80u /**< row address order (vertical flip) */
#define MADCTL_MV  0x20u /**< row/column exchange (landscape) */
#define MADCTL_BGR 0x08u /**< BGR colour filter order (panel is BGR) */

#define LCD_FONT_W 8  /**< glyph width [px] at scale 1 */
#define LCD_FONT_H 16 /**< glyph height [px] at scale 1 */

/** RGB888 -> RGB565 (unsigned arithmetic, r/g/b 0..255). */
#define RGB565(r, g, b) \
    ((uint16_t)((((uint32_t)(r) & 0xF8u) << 8u) | (((uint32_t)(g) & 0xFCu) << 3u) | ((uint32_t)(b) >> 3u)))
#define C_BLACK  ((uint16_t)0x0000u)
#define C_WHITE  ((uint16_t)0xFFFFu)
#define C_GREY   RGB565(70u, 70u, 70u)
#define C_DGREY  RGB565(34u, 34u, 34u)
#define C_RED    RGB565(210u, 30u, 30u)
#define C_GREEN  RGB565(30u, 170u, 30u)
#define C_YELLOW RGB565(255u, 200u, 60u)
#define C_BLUE   RGB565(60u, 160u, 255u)
#define C_ORANGE RGB565(255u, 160u, 60u)

void lcd_init(void);
void lcd_fill_rect(int x, int y, int w, int h, uint16_t color);
void lcd_fill(uint16_t color);
void lcd_text(int x, int y, const char *s, uint16_t fg, uint16_t bg, int scale);
int lcd_text_width(const char *s, int scale);
void lcd_bus_release(void);
void lcd_bus_reclaim(void);
void lcd_cmd(uint8_t c, const uint8_t *d, int n);
void lcd_set_clkdiv(float div);
void lcd_raw(bool rs, const uint8_t *d, int n);
