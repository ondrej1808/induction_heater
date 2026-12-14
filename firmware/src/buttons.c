/**
 * @file buttons.c
 * @brief Front-panel push buttons: GPIO setup, 2-sample debounce, press actions.
 *        Runs on core0; talks to core1 only through heater_cmd_*() and single
 *        32-bit writes to the live config (power_pct).
 */
#include "buttons.h"

#include "board_pins.h"
#include "heater_ctrl.h"
#include "pico/stdlib.h"

#define N_BTN        4     /**< number of front-panel buttons */
#define PWR_STEP_PCT 10.0f /**< LESS / MORE power step [%] */
#define PWR_MIN_PCT  10.0f /**< power limits reachable with LESS / MORE [%] */
#define PWR_MAX_PCT  100.0f
static const uint BTN_PINS[N_BTN] = {PIN_BTN_START, PIN_BTN_STOP, PIN_BTN_LESS, PIN_BTN_MORE};

/**
 * @brief Configure the four push buttons (to GND, internal pull-ups).
 * @return nothing
 */
void buttons_init(void)
{
    for (int i = 0; i < N_BTN; i++)
    {
        gpio_init(BTN_PINS[i]);
        gpio_set_dir(BTN_PINS[i], GPIO_IN);
        gpio_pull_up(BTN_PINS[i]);
    }
}

/**
 * @brief Execute the action of one pressed button.
 * @param pin GPIO of the button that was just pressed
 * @return nothing
 */
static void on_press(uint pin)
{
    heater_cfg_t *c = heater_cfg();
    if (pin == PIN_BTN_STOP)
    {
        heater_cmd_stop();
        heater_cmd_reset();
    }
    else if (pin == PIN_BTN_START)
    {
        heater_cmd_start();
    }
    else if (pin == PIN_BTN_LESS)
    {
        if (c->power_pct > PWR_MIN_PCT)
        {
            c->power_pct -= PWR_STEP_PCT;
        }
    }
    else if (c->power_pct < PWR_MAX_PCT)
    {
        c->power_pct += PWR_STEP_PCT; /* MORE: PDM power +10 % */
    }
    else
    {
        /* MORE at maximum power: nothing to do */
    }
}

/**
 * @brief Poll buttons (call every ~15 ms), act on press edge after 2 equal samples.
 * @return nothing
 */
void buttons_poll(void)
{
    static bool prev[N_BTN] = {true, true, true, true};   /* level of the previous poll, true = released */
    static bool stable[N_BTN] = {true, true, true, true}; /* debounced level */
    for (int i = 0; i < N_BTN; i++)
    {
        bool v = gpio_get(BTN_PINS[i]);
        if ((v == prev[i]) && (v != stable[i]))
        {
            stable[i] = v;
            if (!v)
            {
                on_press(BTN_PINS[i]);
            }
        }
        prev[i] = v;
    }
}

/**
 * @brief Raw level check of STOP (power-up calibration request).
 * @return true while STOP is held down
 */
bool buttons_stop_held(void)
{
    return !gpio_get(PIN_BTN_STOP);
}
