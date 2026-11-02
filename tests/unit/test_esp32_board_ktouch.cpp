// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
//
// TEST_MIRROR_OK: exercises the shipped ESP32 board header unmodified --
//                 firmware/helixscreen-esp32/boards/ktouch.h. That is production
//                 firmware configuration; this gate only scans include/ and src/, so a
//                 firmware/ include reads to it as no include at all.

/**
 * @file test_esp32_board_ktouch.cpp
 * @brief The BTT K-Touch board table, and the invariants every ESP32 board header
 *        must hold (pins, scan-out geometry, layout tier).
 */

#include "ui_breakpoint.h"

#include "../test_helpers/esp32_board_facts.h"
#include "firmware/helixscreen-esp32/boards/ktouch.h"

#include <set>

#include "../catch_amalgamated.hpp"

namespace helix::test {

Esp32BoardFacts ktouch_board_facts() {
    return HELIX_ESP32_BOARD_FACTS();
}

// What any board header must hold. Pin facts are the ESP32-S3's: GPIO 22-25 do
// not exist, 26-37 belong to the octal flash and PSRAM of an N16R8/N8R8 module,
// and 43/44 are UART0, the serial console.
void check_esp32_board_invariants(const Esp32BoardFacts& f) {
    INFO("board " << f.name);
    CHECK_FALSE(f.name.empty());
    CHECK(f.data_pins.size() == 16);

    CHECK(f.first_shared_gpio() == -1);
    for (const auto& [role, pin] : f.gpios()) {
        INFO(role << " on GPIO " << pin);
        CHECK(pin >= 0);
        CHECK(pin <= 48);
        CHECK_FALSE((pin >= 22 && pin <= 37));
        CHECK_FALSE((pin == 43 || pin == 44));
    }

    // A board with an expander drives its resets and backlight through it; one
    // without has nothing else to drive them with.
    if (f.io_expander) {
        CHECK(f.pin_lcd_reset == -1);
        CHECK(f.touch_rst == -1);
        CHECK(f.backlight_pin == -1);
    } else {
        CHECK(f.backlight_pin >= 0);
    }

    // esp_lcd refills one bounce buffer per EOF; the frame must split into an
    // even number of them, or the ring and the frame drift apart.
    REQUIRE(f.bounce_lines > 0);
    CHECK(f.v_res % f.bounce_lines == 0);
    CHECK((f.v_res / f.bounce_lines) % 2 == 0);
    CHECK(f.draw_buf_lines > 0);
    CHECK(f.band_lines > 0);
    CHECK(f.band_lines <= f.bounce_lines);

    // The presenter's beam model assumes a frame of 25-60 Hz.
    const double frame_s = static_cast<double>(f.h_res + f.hsync_pw + f.hsync_bp + f.hsync_fp) *
                           (f.v_res + f.vsync_pw + f.vsync_bp + f.vsync_fp) / f.pclk_hz;
    CHECK(1.0 / frame_s > 25.0);
    CHECK(1.0 / frame_s < 60.0);

    CHECK((f.ui_large_tier == 1) ==
          (breakpoint_for(std::min(f.h_res, f.v_res)) == UiBreakpoint::Large));
}

} // namespace helix::test

TEST_CASE("ESP32 K-Touch board: the table the K-Touch image is built from",
          "[esp32][esp32_board]") {
    const auto f = helix::test::ktouch_board_facts();
    CHECK(f.name == "btt-ktouch");
    CHECK(f.h_res == 800);
    CHECK(f.v_res == 480);
    CHECK(f.pclk_hz == 14800000);
    CHECK(f.pin_hsync == -1);
    CHECK(f.pin_vsync == -1);
    CHECK(f.pin_de == 38);
    CHECK(f.pin_pclk == 5);
    CHECK(f.pin_lcd_reset == 46);
    CHECK(f.data_pins ==
          std::vector<int>{17, 18, 48, 47, 39, 11, 12, 13, 14, 15, 16, 6, 7, 8, 9, 10});
    CHECK(f.backlight_pin == 21);
    CHECK(f.i2c_scl == 1);
    CHECK(f.i2c_sda == 2);
    CHECK(f.touch_irq == 40);
    CHECK(f.touch_rst == 41);
    CHECK(f.io_expander == 0);
    CHECK(f.bounce_lines == 20);
    CHECK(f.draw_buf_lines == 24);
    CHECK(f.band_lines == 10);
    CHECK(f.ui_large_tier == 0);
}

TEST_CASE("ESP32 K-Touch board: passes every board's invariants", "[esp32][esp32_board]") {
    helix::test::check_esp32_board_invariants(helix::test::ktouch_board_facts());
}
