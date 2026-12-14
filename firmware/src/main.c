/**
 * @file main.c
 * @brief Induction heater PLL firmware for Raspberry Pi Pico (RP2040, no Wi-Fi).
 *
 * core0: touch TFT UI, front buttons (buttons.c) (mcufriend ILI9341 shield) + USB status print
 * core1: real-time PLL control loop (heater_ctrl.c, PIO0)
 */
#include <stdio.h>

#include "heater_ctrl.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "ui.h"
#include "debug.h"

#include "buttons.h"

#define MAIN_LOOP_MS     15u   /**< core0 main loop period */
#define STATUS_PERIOD_MS 1000u /**< period of the optional USB status line */

/**
 * @brief Entry point: heater PIO first (PIO0), core1 loop, then UI (PIO1) + buttons.
 * @return never
 */
int main(void)
{
    stdio_init_all();
    buttons_init();
    heater_init();
    multicore_launch_core1(heater_core1_entry);
    ui_init();
    if (buttons_stop_held())
    {
        ui_start_cal(); /* STOP held at power-up = recalibrate */
    }

    uint32_t last_print = 0u;
    for (;;)
    {
        buttons_poll();
        debug_poll();
        if (!debug_ui_paused())
        {
            ui_poll();
        }
        else
        {
            heater_kick();
        }
        uint32_t now = to_ms_since_boot(get_absolute_time());
        if (debug_status_on() && ((now - last_print) >= STATUS_PERIOD_MS))
        {
            last_print = now;
            heater_status_t s;
            heater_get_status(&s);
            (void)printf("%-8s f=%7.0f Hz theta=%6.1f phi=%6.1f n=%lu %s\n", heater_state_name(s.state), (double)s.f_hz,
                         (double)s.theta_deg, (double)s.phi_raw_deg, (unsigned long)s.samples, s.fault);
        }
        sleep_ms(MAIN_LOOP_MS);
    }
}
