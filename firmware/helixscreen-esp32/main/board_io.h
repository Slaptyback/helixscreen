// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A board whose panel power, resets and backlight sit on an I/O expander
// (BOARD_IO_EXPANDER in its board header) drives them through here, over the one
// I2C bus it shares with the touch controller. Compiles to nothing on a board
// without one. Call on the UI pthread: board_display_init() first, then touch.

#include "board.h"

#if BOARD_IO_EXPANDER

#include "driver/i2c_master.h"
#include "esp_err.h"

#include <stdbool.h>

// The board's I2C bus, created on first use. Touch and the expander both hang off
// it, so nothing else creates or deletes it. NULL when it could not be created.
i2c_master_bus_handle_t board_io_i2c_bus(void);

// The expander up with BOARD_EXIO_INITIAL (panel powered, backlight on, resets
// released), then a reset pulse on the panel. ESP_FAIL when the expander does not
// answer: the panel then has no power, and the caller carries on display-less
// rather than boot-looping.
esp_err_t board_io_panel_power_on(void);

// One expander line. ESP_ERR_INVALID_STATE before board_io_panel_power_on()
// succeeded.
esp_err_t board_io_set(unsigned exio, bool high);

// The expander's PWM output, in percent (ch32v003_set_pwm: capped at 97). Measurement
// only: what the duty does to the backlight is not known yet.
esp_err_t board_io_set_pwm(uint8_t percent);

// The GT911's reset on the expander with its interrupt line held low through it,
// which selects address 0x5D; the interrupt line is released to an input after.
esp_err_t board_io_touch_reset(void);

#endif
