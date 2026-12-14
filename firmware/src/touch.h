/**
 * @file touch.h
 * @brief 4-wire resistive touch sharing pins with the mcufriend LCD bus.
 *
 * Two shield variants exist (auto-detected on the first firm press):
 *   A: XP = LCD_D0, YM = LCD_D1, YP = LCD_CS, XM = LCD_RS
 *   B: XP = LCD_D6, YM = LCD_D7, YP = LCD_WR, XM = LCD_RS
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    uint32_t magic;
    int8_t variant; /**< -1 unknown, 0 = A, 1 = B */
    bool swap_xy;   /**< raw X axis drives screen Y */
    float ax;       /**< screen_x = ax * raw + bx */
    float bx;
    float ay; /**< screen_y = ay * raw + by */
    float by;
} touch_cal_t;

void touch_init(void);
bool touch_raw(int *rx, int *ry);
bool touch_read(int *x, int *y);
touch_cal_t *touch_cal(void);
bool touch_cal_save(void);
