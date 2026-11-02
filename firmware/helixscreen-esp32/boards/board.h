// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The board table this image is built for: boards/<HELIX_BOARD>.h, chosen with
// `idf.py -DHELIX_BOARD=<name>` (default ktouch; main/CMakeLists.txt passes the
// header's name in). Firmware sources include this, never a board header by name.
#pragma once

#ifndef HELIX_BOARD_HEADER
#define HELIX_BOARD_HEADER "ktouch.h"
#endif
#include HELIX_BOARD_HEADER

// Every key a board header must define, so a new board that forgets one fails here
// instead of compiling against a default nobody chose.
#if !defined(BOARD_NAME) || !defined(BOARD_LCD_H_RES) || !defined(BOARD_LCD_V_RES) ||              \
    !defined(BOARD_LCD_PCLK_HZ) || !defined(BOARD_LCD_PCLK_ACTIVE_NEG) ||                          \
    !defined(BOARD_LCD_HSYNC_PW) || !defined(BOARD_LCD_HSYNC_BP) ||                                \
    !defined(BOARD_LCD_HSYNC_FP) || !defined(BOARD_LCD_VSYNC_PW) ||                                \
    !defined(BOARD_LCD_VSYNC_BP) || !defined(BOARD_LCD_VSYNC_FP) ||                                \
    !defined(BOARD_LCD_PIN_RESET) || !defined(BOARD_LCD_PIN_HSYNC) ||                              \
    !defined(BOARD_LCD_PIN_VSYNC) || !defined(BOARD_LCD_PIN_DE) || !defined(BOARD_LCD_PIN_PCLK) || \
    !defined(BOARD_LCD_DATA_PINS) || !defined(BOARD_BACKLIGHT_PIN) ||                              \
    !defined(BOARD_TOUCH_I2C_SCL) || !defined(BOARD_TOUCH_I2C_SDA) ||                              \
    !defined(BOARD_TOUCH_PIN_IRQ) || !defined(BOARD_TOUCH_PIN_RST) ||                              \
    !defined(BOARD_IO_EXPANDER) || !defined(BOARD_LCD_BOUNCE_LINES) ||                             \
    !defined(BOARD_UI_DRAW_BUF_LINES) || !defined(BOARD_UI_BAND_LINES) ||                          \
    !defined(BOARD_UI_LARGE_TIER)
#error "board header is missing a BOARD_* key (see boards/ktouch.h for the full set)"
#endif

#if BOARD_IO_EXPANDER &&                                                                           \
    (!defined(BOARD_IO_EXPANDER_I2C_ADDR) || !defined(BOARD_EXIO_TOUCH_RST) ||                     \
     !defined(BOARD_EXIO_LCD_DISP) || !defined(BOARD_EXIO_LCD_RST) ||                              \
     !defined(BOARD_EXIO_LCD_VDD_EN) || !defined(BOARD_EXIO_INITIAL))
#error "a board with BOARD_IO_EXPANDER names its address, its lines and BOARD_EXIO_INITIAL"
#endif
