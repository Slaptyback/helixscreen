// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ESP32 board headers (firmware/helixscreen-esp32/boards/<name>.h) are flat
// BOARD_* macros, and two of them cannot share a translation unit. Each board's
// test includes its own header and captures it here as values, so the checks
// every board must pass are written once.

#pragma once

#include <algorithm>
#include <cstddef>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace helix::test {

struct Esp32BoardFacts {
    std::string name;
    int h_res = 0;
    int v_res = 0;
    int pclk_hz = 0;
    int hsync_pw = 0, hsync_bp = 0, hsync_fp = 0;
    int vsync_pw = 0, vsync_bp = 0, vsync_fp = 0;
    int pclk_active_neg = 0;
    int pin_hsync = -1, pin_vsync = -1, pin_de = -1, pin_pclk = -1, pin_lcd_reset = -1;
    std::vector<int> data_pins;
    int backlight_pin = -1;
    int i2c_scl = -1, i2c_sda = -1, touch_irq = -1, touch_rst = -1;
    int io_expander = 0;
    int bounce_lines = 0;
    int draw_buf_lines = 0;
    int band_lines = 0;
    int ui_large_tier = 0;

    // Internal SRAM the panel takes: the two bounce buffers at the boot gate,
    // the static LVGL draw buffer, the presenter's staging band.
    size_t bounce_bytes() const {
        return 2u * bounce_lines * h_res * 2u;
    }
    size_t draw_buf_bytes() const {
        return static_cast<size_t>(draw_buf_lines) * h_res * 2u;
    }
    size_t band_bytes() const {
        return static_cast<size_t>(band_lines) * h_res * 2u;
    }

    // Every GPIO the board drives, by role. -1 entries (not wired) are left out.
    std::vector<std::pair<std::string, int>> gpios() const {
        std::vector<std::pair<std::string, int>> out;
        auto add = [&](const char* role, int pin) {
            if (pin >= 0)
                out.emplace_back(role, pin);
        };
        add("hsync", pin_hsync);
        add("vsync", pin_vsync);
        add("de", pin_de);
        add("pclk", pin_pclk);
        add("lcd_reset", pin_lcd_reset);
        for (size_t i = 0; i < data_pins.size(); ++i)
            add(("data" + std::to_string(i)).c_str(), data_pins[i]);
        add("backlight", backlight_pin);
        add("i2c_scl", i2c_scl);
        add("i2c_sda", i2c_sda);
        add("touch_irq", touch_irq);
        add("touch_rst", touch_rst);
        return out;
    }

    // The first GPIO two roles share, or -1.
    int first_shared_gpio() const {
        std::set<int> seen;
        for (const auto& [role, pin] : gpios()) {
            if (!seen.insert(pin).second)
                return pin;
        }
        return -1;
    }
};

} // namespace helix::test

// Captures the BOARD_* macros of the board header included before this point.
#define HELIX_ESP32_BOARD_FACTS()                                                                  \
    [] {                                                                                           \
        helix::test::Esp32BoardFacts f;                                                            \
        f.name = BOARD_NAME;                                                                       \
        f.h_res = BOARD_LCD_H_RES;                                                                 \
        f.v_res = BOARD_LCD_V_RES;                                                                 \
        f.pclk_hz = BOARD_LCD_PCLK_HZ;                                                             \
        f.hsync_pw = BOARD_LCD_HSYNC_PW;                                                           \
        f.hsync_bp = BOARD_LCD_HSYNC_BP;                                                           \
        f.hsync_fp = BOARD_LCD_HSYNC_FP;                                                           \
        f.vsync_pw = BOARD_LCD_VSYNC_PW;                                                           \
        f.vsync_bp = BOARD_LCD_VSYNC_BP;                                                           \
        f.vsync_fp = BOARD_LCD_VSYNC_FP;                                                           \
        f.pclk_active_neg = BOARD_LCD_PCLK_ACTIVE_NEG;                                             \
        f.pin_hsync = BOARD_LCD_PIN_HSYNC;                                                         \
        f.pin_vsync = BOARD_LCD_PIN_VSYNC;                                                         \
        f.pin_de = BOARD_LCD_PIN_DE;                                                               \
        f.pin_pclk = BOARD_LCD_PIN_PCLK;                                                           \
        f.pin_lcd_reset = BOARD_LCD_PIN_RESET;                                                     \
        f.data_pins = BOARD_LCD_DATA_PINS;                                                         \
        f.backlight_pin = BOARD_BACKLIGHT_PIN;                                                     \
        f.i2c_scl = BOARD_TOUCH_I2C_SCL;                                                           \
        f.i2c_sda = BOARD_TOUCH_I2C_SDA;                                                           \
        f.touch_irq = BOARD_TOUCH_PIN_IRQ;                                                         \
        f.touch_rst = BOARD_TOUCH_PIN_RST;                                                         \
        f.io_expander = BOARD_IO_EXPANDER;                                                         \
        f.bounce_lines = BOARD_LCD_BOUNCE_LINES;                                                   \
        f.draw_buf_lines = BOARD_UI_DRAW_BUF_LINES;                                                \
        f.band_lines = BOARD_UI_BAND_LINES;                                                        \
        f.ui_large_tier = BOARD_UI_LARGE_TIER;                                                     \
        return f;                                                                                  \
    }()
