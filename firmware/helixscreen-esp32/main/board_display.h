// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "esp_err.h"
#include "esp_lcd_panel_ops.h"

#include <stdbool.h>
#include <stdint.h>

// Brings up the RGB panel (reset, esp_lcd config, bounce buffers) and the
// LEDC backlight at full brightness. Aborts on failure (nothing to fall
// back to on a display device).
esp_lcd_panel_handle_t board_display_init(void);

// 0-100. LEDC 11-bit duty under the hood.
void board_display_backlight(uint8_t percent);

// For measuring a backlight whose dimming is not mapped yet (the serial console's pwm and
// disp): the raw PWM duty in percent, and the enable line. ESP_ERR_NOT_SUPPORTED on a board
// without them.
esp_err_t board_display_backlight_pwm(uint8_t percent);
esp_err_t board_display_backlight_enable(bool on);
