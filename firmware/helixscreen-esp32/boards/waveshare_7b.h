// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Waveshare ESP32-S3-Touch-LCD-7B board table (ESP32-S3 N16R8, 1024x600 RGB565,
// GT911 touch, a CH32V003 I/O expander at I2C 0x24). Select with
// -DHELIX_BOARD=waveshare_7b. The panel timing, the pins and the expander lines are
// Waveshare's for this board (github.com/waveshareteam/ESP32-S3-Touch-LCD-7B,
// examples/Arduino/examples/16_LVGL_V9_DEMO/rgb_lcd_port.h and the panel
// configuration Rosetta Hub's lite board firmware ports from it), and that
// configuration brought this panel and its GT911 up on the owner's board.
#pragma once

#define BOARD_NAME "waveshare-7b"

#define BOARD_LCD_H_RES 1024
#define BOARD_LCD_V_RES 600
// Waveshare runs this panel at 30MHz. 25MHz (27.3Hz frame) shows no flicker on the
// board and cuts scan-out's share of the PSRAM bus, which flash code fetches share:
// full-screen renders measured about 6% faster and the presenter's late blit at the
// bottom band fell from 2-3ms to under 1ms (docs/devel/ESP32_WAVESHARE_7B.md).
#define BOARD_LCD_PCLK_HZ 25000000
#define BOARD_LCD_HSYNC_PW 162
#define BOARD_LCD_HSYNC_BP 152
#define BOARD_LCD_HSYNC_FP 48
#define BOARD_LCD_VSYNC_PW 45
#define BOARD_LCD_VSYNC_BP 13
#define BOARD_LCD_VSYNC_FP 3
#define BOARD_LCD_PCLK_ACTIVE_NEG 1

// The panel's reset is expander line BOARD_EXIO_LCD_RST, not a GPIO.
#define BOARD_LCD_PIN_RESET -1
#define BOARD_LCD_PIN_HSYNC 46
#define BOARD_LCD_PIN_VSYNC 3
#define BOARD_LCD_PIN_DE 5
#define BOARD_LCD_PIN_PCLK 7
// D0-D15: B0-B4, G0-G5, R0-R4 (16-bit RGB565 parallel)
#define BOARD_LCD_DATA_PINS {14, 38, 18, 17, 10, 39, 0, 45, 48, 47, 21, 1, 2, 42, 41, 40}

// The backlight is switched by the expander's DISP line (BOARD_EXIO_LCD_DISP); GPIO 2
// is data line D12.
#define BOARD_BACKLIGHT_PIN -1

// One I2C bus for the GT911 and the expander.
#define BOARD_TOUCH_I2C_SCL 9
#define BOARD_TOUCH_I2C_SDA 8
#define BOARD_TOUCH_PIN_IRQ 4
// The GT911's reset is expander line BOARD_EXIO_TOUCH_RST. Held in reset with IRQ
// low, it answers at 0x5D.
#define BOARD_TOUCH_PIN_RST -1

#define BOARD_IO_EXPANDER 1
#define BOARD_IO_EXPANDER_I2C_ADDR 0x24
#define BOARD_EXIO_TOUCH_RST 1
#define BOARD_EXIO_LCD_DISP 2
#define BOARD_EXIO_LCD_RST 3
#define BOARD_EXIO_SD_PWR 4
// Low routes GPIO 19/20 to the USB-C port, high to the CAN transceiver.
#define BOARD_EXIO_USB_SEL 5
#define BOARD_EXIO_LCD_VDD_EN 6
// Every line high (panel powered, backlight on, resets released, SD powered)
// except USB_SEL, which selects USB.
#define BOARD_EXIO_INITIAL 0xDF

// Panel buffers, in lines. The SoC and its internal SRAM are the K-Touch's, so each
// buffer keeps at most the K-Touch's bytes at this width (tests/unit/
// test_esp32_board_waveshare_7b.cpp): bounce 2 x 30,720 B, draw 36,864 B, band 14,336 B.
// 15-line bounce buffers split the 600-line frame into 40, an even count. Not yet
// measured for underruns at this pclk; the [scanout] log line is the check.
#define BOARD_LCD_BOUNCE_LINES 15
#define BOARD_UI_DRAW_BUF_LINES 18
#define BOARD_UI_BAND_LINES 7

// 600 on the narrow axis is the large layout tier (include/ui_breakpoint.h).
#define BOARD_UI_LARGE_TIER 1
