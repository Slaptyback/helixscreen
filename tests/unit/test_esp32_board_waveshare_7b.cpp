// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
//
// TEST_MIRROR_OK: exercises the shipped ESP32 board header unmodified --
//                 firmware/helixscreen-esp32/boards/waveshare_7b.h. That is production
//                 firmware configuration; this gate only scans include/ and src/, so a
//                 firmware/ include reads to it as no include at all.

/**
 * @file test_esp32_board_waveshare_7b.cpp
 * @brief The Waveshare ESP32-S3-Touch-LCD-7B board table: the panel, pins and
 *        expander lines measured on the board, and what its buffers take of the
 *        internal SRAM the K-Touch's already fill.
 */

#include "ui_breakpoint.h"

#include "../test_helpers/esp32_board_facts.h"
#include "firmware/helixscreen-esp32/boards/waveshare_7b.h"

#include "../catch_amalgamated.hpp"

using helix::test::Esp32BoardFacts;

namespace helix::test {
Esp32BoardFacts ktouch_board_facts();                        // test_esp32_board_ktouch.cpp
void check_esp32_board_invariants(const Esp32BoardFacts& f); // test_esp32_board_ktouch.cpp
} // namespace helix::test

namespace {
const Esp32BoardFacts& board() {
    static const Esp32BoardFacts f = HELIX_ESP32_BOARD_FACTS();
    return f;
}
} // namespace

TEST_CASE("ESP32 7B board: the panel is the measured 1024x600 RGB565 at 30 MHz",
          "[esp32][esp32_board]") {
    const auto& f = board();
    CHECK(f.name == "waveshare-7b");
    CHECK(f.h_res == 1024);
    CHECK(f.v_res == 600);
    CHECK(f.pclk_hz == 30000000);
    CHECK(f.hsync_pw == 162);
    CHECK(f.hsync_bp == 152);
    CHECK(f.hsync_fp == 48);
    CHECK(f.vsync_pw == 45);
    CHECK(f.vsync_bp == 13);
    CHECK(f.vsync_fp == 3);
    CHECK(f.pclk_active_neg == 1);
}

TEST_CASE("ESP32 7B board: RGB, I2C and touch pins are the measured ones", "[esp32][esp32_board]") {
    const auto& f = board();
    CHECK(f.pin_hsync == 46);
    CHECK(f.pin_vsync == 3);
    CHECK(f.pin_de == 5);
    CHECK(f.pin_pclk == 7);
    CHECK(f.data_pins ==
          std::vector<int>{14, 38, 18, 17, 10, 39, 0, 45, 48, 47, 21, 1, 2, 42, 41, 40});
    CHECK(f.i2c_scl == 9);
    CHECK(f.i2c_sda == 8);
    CHECK(f.touch_irq == 4);
}

TEST_CASE("ESP32 7B board: resets, panel power and backlight are expander lines",
          "[esp32][esp32_board]") {
    const auto& f = board();
    CHECK(f.io_expander == 1);
    CHECK(BOARD_IO_EXPANDER_I2C_ADDR == 0x24);
    CHECK(f.pin_lcd_reset == -1);
    CHECK(f.touch_rst == -1);
    CHECK(f.backlight_pin == -1);
    CHECK(BOARD_EXIO_TOUCH_RST == 1);
    CHECK(BOARD_EXIO_LCD_DISP == 2);
    CHECK(BOARD_EXIO_LCD_RST == 3);
    CHECK(BOARD_EXIO_SD_PWR == 4);
    CHECK(BOARD_EXIO_USB_SEL == 5);
    CHECK(BOARD_EXIO_LCD_VDD_EN == 6);
    // The expander starts with the panel powered and released from reset, the
    // backlight on, and the USB-C port (not CAN) on GPIO 19/20.
    CHECK(BOARD_EXIO_INITIAL == (0xFF & ~(1 << BOARD_EXIO_USB_SEL)));
}

TEST_CASE("ESP32 7B board: passes every board's invariants", "[esp32][esp32_board]") {
    helix::test::check_esp32_board_invariants(board());
}

TEST_CASE("ESP32 7B board: renders the large layout tier", "[esp32][esp32_board]") {
    const auto& f = board();
    CHECK(breakpoint_for(std::min(f.h_res, f.v_res)) == UiBreakpoint::Large);
    CHECK(f.ui_large_tier == 1);
}

TEST_CASE("ESP32 7B board: the panel's internal SRAM stays within the K-Touch's",
          "[esp32][esp32_board]") {
    // Same SoC, same internal SRAM, same boot gates: every buffer the panel keeps
    // in internal RAM must fit where the K-Touch's does, however wide the panel.
    const auto& f = board();
    const auto k = helix::test::ktouch_board_facts();
    CHECK(f.bounce_bytes() <= k.bounce_bytes());
    CHECK(f.draw_buf_bytes() <= k.draw_buf_bytes());
    CHECK(f.band_bytes() <= k.band_bytes());
}
