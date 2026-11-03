// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
//
// TEST_MIRROR_OK: exercises the shipped ESP32 header unmodified --
//                 firmware/helixscreen-esp32/main/touch_ring.h. That is production
//                 firmware code; this gate only scans include/ and src/, so a firmware/
//                 include reads to it as no include at all.

/**
 * @file test_esp32_touch_ring.cpp
 * @brief The queue between the ESP32's touch polling task and LVGL's read callback.
 */

#include "firmware/helixscreen-esp32/main/touch_ring.h"

#include "../catch_amalgamated.hpp"

namespace {

touch_sample press(int x, int y) {
    return {static_cast<int16_t>(x), static_cast<int16_t>(y), true};
}

touch_sample release(int x, int y) {
    return {static_cast<int16_t>(x), static_cast<int16_t>(y), false};
}

bool same(const touch_sample& a, const touch_sample& b) {
    return a.x == b.x && a.y == b.y && a.pressed == b.pressed;
}

} // namespace

TEST_CASE("Touch ring: samples come out in the order they went in", "[esp32][touch_ring]") {
    touch_ring r = {};
    REQUIRE(touch_ring_push(&r, press(10, 20)));
    REQUIRE(touch_ring_push(&r, press(15, 25)));
    REQUIRE(touch_ring_push(&r, release(15, 25)));

    touch_sample s = {};
    REQUIRE(touch_ring_pop(&r, &s));
    CHECK(same(s, press(10, 20)));
    REQUIRE(touch_ring_pop(&r, &s));
    CHECK(same(s, press(15, 25)));
    REQUIRE(touch_ring_pop(&r, &s));
    CHECK(same(s, release(15, 25)));
    CHECK_FALSE(touch_ring_pop(&r, &s));
}

TEST_CASE("Touch ring: a full ring refuses a push and keeps what it holds", "[esp32][touch_ring]") {
    touch_ring r = {};
    for (unsigned i = 0; i < TOUCH_RING_CAP; i++) {
        REQUIRE(touch_ring_push(&r, press(static_cast<int>(i), 0)));
    }
    CHECK_FALSE(touch_ring_push(&r, press(999, 999)));

    touch_sample s = {};
    REQUIRE(touch_ring_pop(&r, &s));
    CHECK(s.x == 0);
    CHECK(touch_ring_push(&r, press(999, 999)));
}

TEST_CASE("Touch ring: keeps its order across many wraps", "[esp32][touch_ring]") {
    touch_ring r = {};
    touch_sample s = {};
    for (int i = 0; i < static_cast<int>(TOUCH_RING_CAP) * 5; i++) {
        REQUIRE(touch_ring_push(&r, press(i, i + 1)));
        REQUIRE(touch_ring_push(&r, press(i + 2, i + 3)));
        REQUIRE(touch_ring_pop(&r, &s));
        CHECK(s.x == i);
        REQUIRE(touch_ring_pop(&r, &s));
        CHECK(s.x == i + 2);
    }
    CHECK_FALSE(touch_ring_pop(&r, &s));
}

TEST_CASE("Touch ring: a tap queued during a long UI cycle reads as a press then a release",
          "[esp32][touch_ring]") {
    touch_ring r = {};
    REQUIRE(touch_ring_push(&r, press(300, 200)));
    REQUIRE(touch_ring_push(&r, release(300, 200)));
    const touch_sample latest = release(300, 200);

    bool more = false;
    const touch_sample first = touch_ring_next(&r, latest, &more);
    CHECK(same(first, press(300, 200)));
    CHECK(more);

    const touch_sample second = touch_ring_next(&r, latest, &more);
    CHECK(same(second, release(300, 200)));
    CHECK_FALSE(more);
}

TEST_CASE("Touch ring: with nothing queued the read is the latest reading", "[esp32][touch_ring]") {
    touch_ring r = {};
    bool more = true;
    const touch_sample held = touch_ring_next(&r, press(40, 50), &more);
    CHECK(same(held, press(40, 50)));
    CHECK_FALSE(more);
}

TEST_CASE("Touch ring: what is worth queueing", "[esp32][touch_ring]") {
    CHECK(touch_sample_changed(release(0, 0), press(5, 5)));
    CHECK(touch_sample_changed(press(5, 5), release(5, 5)));
    CHECK(touch_sample_changed(press(5, 5), press(6, 5)));
    CHECK(touch_sample_changed(press(5, 5), press(5, 6)));
    CHECK_FALSE(touch_sample_changed(press(5, 5), press(5, 5)));
    CHECK_FALSE(touch_sample_changed(release(5, 5), release(9, 9)));
}

TEST_CASE("Touch ring: a sample packs into one word and back", "[esp32][touch_ring]") {
    for (const touch_sample s : {press(0, 0), release(0, 0), press(1023, 599),
                                 release(32767, 32767), press(32767, 1), release(1, 32767)}) {
        CHECK(same(touch_sample_unpack(touch_sample_pack(s)), s));
    }
    CHECK(touch_sample_pack(press(7, 9)) != touch_sample_pack(release(7, 9)));
}
