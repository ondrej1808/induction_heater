/**
 * @file debug.h
 * @brief USB-serial debug console for LCD bus / wiring bring-up (type "help").
 */
#pragma once
#include <stdbool.h>

void debug_poll(void);
bool debug_ui_paused(void);
bool debug_status_on(void);
