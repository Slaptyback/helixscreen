// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
//
// TEST_MIRROR_OK: exercises the shipped ESP32 header unmodified --
//                 firmware/helixscreen-esp32/main/touch_drag.h. That is production
//                 firmware code; this gate only scans include/ and src/, so a firmware/
//                 include reads to it as no include at all.

/**
 * @file test_esp32_touch_drag.cpp
 * @brief Where an injected serial-console drag puts the finger at each touch read.
 */

#include "firmware/helixscreen-esp32/main/touch_drag.h"

#include "../catch_amalgamated.hpp"

namespace {

struct Point {
    bool pressed;
    int x;
    int y;
};

Point at(const touch_drag& d, int32_t elapsed_ms) {
    int16_t x = -1;
    int16_t y = -1;
    const bool pressed = touch_drag_point(&d, elapsed_ms, &x, &y);
    return {pressed, x, y};
}

} // namespace

TEST_CASE("Touch drag: starts at the first point and ends at the second", "[esp32][touch_drag]") {
    const touch_drag d = {500, 450, 300, 150, 800};
    const Point start = at(d, 0);
    CHECK(start.pressed);
    CHECK(start.x == 500);
    CHECK(start.y == 450);

    const Point end = at(d, 800);
    CHECK(end.pressed);
    CHECK(end.x == 300);
    CHECK(end.y == 150);
}

TEST_CASE("Touch drag: moves at constant speed along the line", "[esp32][touch_drag]") {
    const touch_drag d = {500, 450, 300, 150, 800};
    const Point quarter = at(d, 200);
    CHECK(quarter.pressed);
    CHECK(quarter.x == 450);
    CHECK(quarter.y == 375);

    const Point half = at(d, 400);
    CHECK(half.x == 400);
    CHECK(half.y == 300);
}

TEST_CASE("Touch drag: releases once its time has passed", "[esp32][touch_drag]") {
    const touch_drag d = {10, 20, 30, 40, 100};
    CHECK_FALSE(at(d, 101).pressed);
    CHECK_FALSE(at(d, 5000).pressed);
}

TEST_CASE("Touch drag: a zero-length drag presses at its end point once", "[esp32][touch_drag]") {
    const touch_drag d = {10, 20, 30, 40, 0};
    const Point first = at(d, 0);
    CHECK(first.pressed);
    CHECK(first.x == 30);
    CHECK(first.y == 40);
    CHECK_FALSE(at(d, 1).pressed);
}
