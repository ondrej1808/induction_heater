/**
 * @file scpi.h
 * @brief SCPI-style remote control over USB serial (see scpi.c for the command list).
 */
#pragma once
#include <stdbool.h>

bool scpi_exec(char *line);
