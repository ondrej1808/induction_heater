/**
 * @file touch.c
 * @brief Resistive touch measurement on shared LCD pins + calibration stored in the
 *        last flash sector (written via flash_safe_execute, core1 is a lockout victim).
 */
#include "touch.h"

#include <stdlib.h>
#include <string.h>

#include "board_pins.h"
#include "hardware/adc.h"
#include "hardware/flash.h"
#include "hardware/gpio.h"
#include "lcd.h"
#include "pico/flash.h"
#include "pico/time.h"

#define CAL_MAGIC        0x54434831u /* "TCH1" */
#define CAL_OFFSET       (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)
#define PRESS_MIN        250   /**< pressure threshold (12-bit units) */
#define SAMPLES          4     /**< ADC readings averaged per value */
#define ADC_MAX          4095  /**< full scale of the 12-bit ADC */
#define RAW_EDGE         50    /**< raw readings closer than this to 0 / ADC_MAX are rejected */
#define ADC_GPIO0        26u   /**< GPIO of ADC input 0 */
#define ADC_SETTLE_US    20u   /**< settle time after switching the ADC input */
#define FLASH_TIMEOUT_MS 1000u /**< max wait for core1 lockout before a flash write */
#define NVARIANTS        2     /**< known shield wirings of the touch foil */
/* default calibration (until the user calibrates): raw 500..3500 -> full screen */
#define DEF_RAW_LO   500.0f
#define DEF_RAW_SPAN 3000.0f

typedef struct
{
    uint xp; /**< X+ foil electrode */
    uint ym; /**< Y- */
    uint yp; /**< Y+ */
    uint xm; /**< X- */
} tpins_t;

// clang-format off
static const tpins_t VARIANT[NVARIANTS] = {
    {PIN_LCD_D0,     PIN_LCD_D0 + 1, PIN_LCD_CS, PIN_LCD_RS},
    {PIN_LCD_D0 + 6, PIN_LCD_D0 + 7, PIN_LCD_WR, PIN_LCD_RS},
};
// clang-format on

static touch_cal_t s_cal;

/**
 * @brief Drive a pin as push-pull output.
 * @param pin GPIO, @param v level
 * @return nothing
 */
static void out(uint pin, bool v)
{
    gpio_init(pin);
    gpio_put(pin, v);
    gpio_set_dir(pin, GPIO_OUT);
}

/** @brief Make a pin high-impedance input. @param pin GPIO @return nothing */
static void hiz(uint pin)
{
    gpio_init(pin);
    gpio_set_dir(pin, GPIO_IN);
    gpio_disable_pulls(pin);
}

/**
 * @brief Averaged ADC reading of an ADC-capable pin (GP26..28).
 * @param pin GPIO
 * @return 12-bit value
 */
static int adc_pin(uint pin)
{
    adc_gpio_init(pin);
    adc_select_input(pin - ADC_GPIO0);
    sleep_us(ADC_SETTLE_US);
    uint32_t s = 0u;
    for (int i = 0; i < SAMPLES; i++)
    {
        s += (uint32_t)adc_read();
    }
    return (int)(s / (uint32_t)SAMPLES);
}

/**
 * @brief Measure one variant: raw X, raw Y and pressure.
 * @param v pin set, @param rx,ry,rz outputs (12-bit)
 * @return nothing
 */
static void measure(const tpins_t *v, int *rx, int *ry, int *rz)
{
    /* X: XP=1, XM=0, read YP */
    out(v->xp, true);
    out(v->xm, false);
    hiz(v->ym);
    *rx = adc_pin(v->yp);
    /* Y: YP=1, YM=0, read XM */
    out(v->yp, true);
    out(v->ym, false);
    hiz(v->xp);
    *ry = adc_pin(v->xm);
    /* pressure: XP=0, YM=1, read XM and YP */
    out(v->xp, false);
    out(v->ym, true);
    int z1 = adc_pin(v->xm);
    int z2 = adc_pin(v->yp);
    *rz = ADC_MAX - (z2 - z1);
}

/**
 * @brief Load calibration from flash (or defaults) and init the ADC.
 * @return nothing
 */
void touch_init(void)
{
    adc_init();
    /* MISRA 11.4 deviation: calibration is read from memory-mapped flash (XIP) */
    const touch_cal_t *f = (const touch_cal_t *)(XIP_BASE + CAL_OFFSET);
    if (f->magic == CAL_MAGIC)
    {
        s_cal = *f;
    }
    else
    {
        s_cal.magic = CAL_MAGIC;
        s_cal.variant = -1;
        s_cal.swap_xy = false;
        s_cal.ax = (float)LCD_W / DEF_RAW_SPAN;
        s_cal.bx = -((float)LCD_W * DEF_RAW_LO) / DEF_RAW_SPAN;
        s_cal.ay = (float)LCD_H / DEF_RAW_SPAN;
        s_cal.by = -((float)LCD_H * DEF_RAW_LO) / DEF_RAW_SPAN;
    }
}

/**
 * @brief Read raw touch coordinates; auto-detects the shield variant on first press.
 *        Temporarily takes the LCD bus pins, then gives them back to the LCD.
 * @param rx,ry raw 12-bit coordinates (valid when touched)
 * @return true when pressed
 */
bool touch_raw(int *rx, int *ry)
{
    lcd_bus_release();
    bool pressed = false;
    for (int v = 0; (v < NVARIANTS) && !pressed; v++)
    {
        if ((s_cal.variant < 0) || (v == (int)s_cal.variant))
        {
            int x;
            int y;
            int z;
            measure(&VARIANT[v], &x, &y, &z);
            if ((z > PRESS_MIN) && (x > RAW_EDGE) && (x < (ADC_MAX - RAW_EDGE)) && (y > RAW_EDGE) &&
                (y < (ADC_MAX - RAW_EDGE)))
            {
                pressed = true;
                *rx = x;
                *ry = y;
                if (s_cal.variant < 0)
                {
                    s_cal.variant = (int8_t)v;
                }
            }
        }
    }
    lcd_bus_reclaim();
    return pressed;
}

/**
 * @brief Read calibrated screen coordinates.
 * @param x,y screen position [px]
 * @return true when pressed
 */
bool touch_read(int *x, int *y)
{
    int rx;
    int ry;
    bool pressed = touch_raw(&rx, &ry);
    if (pressed)
    {
        int a = s_cal.swap_xy ? ry : rx;
        int b = s_cal.swap_xy ? rx : ry;
        *x = (int)((s_cal.ax * (float)a) + s_cal.bx);
        *y = (int)((s_cal.ay * (float)b) + s_cal.by);
        if (*x < 0)
        {
            *x = 0;
        }
        if (*x >= LCD_W)
        {
            *x = LCD_W - 1;
        }
        if (*y < 0)
        {
            *y = 0;
        }
        if (*y >= LCD_H)
        {
            *y = LCD_H - 1;
        }
    }
    return pressed;
}

/** @brief Access calibration (UI fills it). @return pointer */
touch_cal_t *touch_cal(void)
{
    return &s_cal;
}

/** @brief flash_safe_execute worker. @param p unused @return nothing */
static void do_write(void *p)
{
    (void)p;
    static uint8_t page[FLASH_PAGE_SIZE];
    const uint8_t *src = (const uint8_t *)&s_cal; /* byte view of the calibration */
    (void)memset(page, 0xFF, sizeof page);
    (void)memcpy(page, src, sizeof s_cal);
    flash_range_erase(CAL_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(CAL_OFFSET, page, FLASH_PAGE_SIZE);
}

/**
 * @brief Persist calibration to the last flash sector. Call only with heater IDLE
 *        (core1 is parked during the erase).
 * @return true on success
 */
bool touch_cal_save(void)
{
    s_cal.magic = CAL_MAGIC;
    return (flash_safe_execute(do_write, NULL, FLASH_TIMEOUT_MS) == PICO_OK);
}
