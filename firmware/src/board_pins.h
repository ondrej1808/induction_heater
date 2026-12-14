/**
 * @file board_pins.h
 * @brief Pin map: Raspberry Pi Pico (RP2040) + mcufriend 8-bit TFT shield (ILI9341, resistive touch).
 *
 * Heater:   GP2 HS gate, GP3 LS gate, GP4 phase comparator (see heater_ctrl.h)
 * LCD bus:  GP6..GP13 = LCD_D0..D7 (consecutive, driven by PIO1), GP27 = LCD_WR (PIO side-set)
 * LCD ctrl: GP26 = LCD_RS (D/C), GP28 = LCD_CS, GP14 = LCD_RST, LCD_RD tied to 3V3
 * Touch:    shares pins with the LCD; needs ADC on LCD_RS and on LCD_CS or LCD_WR,
 *           therefore RS/WR/CS sit on the three ADC pins GP26/27/28.
 * SD card:  GP16 SD_DO (SPI0 RX), GP17 SD_SS, GP18 SD_SCK, GP19 SD_DI (reserved, not fitted)
 * Buttons:  GP20 START, GP21 STOP, GP22 LESS, GP15 MORE (to GND); UART0 GP0/GP1 -> ESP32 bridge
 * Power:    shield powered from 3V3 only (SN74HC245 buffers then run at 3.3 V)
 */
#pragma once

#define PIN_LCD_D0  6  /**< D0..D7 = GP6..GP13 */
#define PIN_LCD_WR  27 /**< ADC1 */
#define PIN_LCD_RS  26 /**< ADC0 */
#define PIN_LCD_CS  28 /**< ADC2 */
#define PIN_LCD_RST 14

#define PIN_BTN_START 20 /**< push button to GND (internal pull-up) */
#define PIN_BTN_STOP  21 /**< push button to GND - stop + fault reset */
#define PIN_BTN_LESS  22 /**< push button to GND - PDM power -10 % */
#define PIN_BTN_MORE  15 /**< push button to GND - PDM power +10 % */

/* GP16..GP19: microSD slot of the shield (DO, SS, SCK, DI) - wired but unused */

#define LCD_W 320
#define LCD_H 240
/** ILI9341 MADCTL for landscape: 0xA8 (MY|MV|BGR) on this shield; 0x68 = upside down, 0x28/0xE8 = mirrored. */
#define LCD_MADCTL (MADCTL_MY | MADCTL_MV | MADCTL_BGR) /* = 0xA8, bits in lcd.h */
