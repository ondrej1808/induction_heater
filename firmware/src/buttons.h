/**
 * @file buttons.h
 * @brief Front-panel push buttons START / STOP / LESS / MORE (to GND, internal pull-ups).
 */
#pragma once
#include <stdbool.h>

/**
 * @brief Configure the four button GPIOs as inputs with pull-ups.
 * @return nothing
 */
void buttons_init(void);

/**
 * @brief Poll buttons (call every ~15 ms) and act on press edges after 2 equal samples.
 *        START = heater start, STOP = stop + clear fault, LESS / MORE = PDM power -/+10 % (10..100 %).
 * @return nothing
 */
void buttons_poll(void);

/**
 * @brief Raw level check of STOP (used at power-up to enter touch calibration).
 * @return true while STOP is held down
 */
bool buttons_stop_held(void);
