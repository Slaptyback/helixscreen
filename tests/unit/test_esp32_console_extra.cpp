// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
//
// TEST_MIRROR_OK: exercises the shipped ESP32 header unmodified --
//                 firmware/helixscreen-esp32/main/console_command.h, built as main builds it
//                 in an image with an extra component (main/CMakeLists.txt: CONSOLE_LINE_MAX=200).
//                 That is production firmware code; this gate only scans include/ and src/, so
//                 a firmware/ include reads to it as no include at all.

/**
 * @file test_esp32_console_extra.cpp
 * @brief The console's lines in an image with an extra component: 199 characters whole, a
 *        longer one dropped whole, and the routing of a long extra line.
 */

#define CONSOLE_LINE_MAX 200
#include "firmware/helixscreen-esp32/main/console_command.h"

#include <string>
#include <vector>

#include "../catch_amalgamated.hpp"

namespace {

std::vector<std::string> feed_extra(console_line* l, const std::string& bytes) {
    std::vector<std::string> out;
    for (char c : bytes) {
        if (console_line_feed(l, static_cast<unsigned char>(c))) {
            out.emplace_back(l->buf);
        }
    }
    return out;
}

} // namespace

TEST_CASE("Console line, extra build: 199 characters come whole and go to the extra",
          "[esp32][console]") {
    STATIC_REQUIRE(sizeof(console_line{}.buf) == 200);
    console_line l = {};
    const std::string line = "set name " + std::string(199 - 9, 'n');
    const auto lines = feed_extra(&l, line + "\n");
    REQUIRE(lines.size() == 1);
    CHECK(lines[0] == line);
    CHECK(console_route_line(lines[0].c_str(), true) == CONSOLE_ROUTE_EXTRA);
}

TEST_CASE("Console line, extra build: 200 characters are dropped whole, never cut short",
          "[esp32][console]") {
    console_line l = {};
    CHECK(feed_extra(&l, "set name " + std::string(200 - 9, 'n') + "\r\n").size() ==
          1); // the empty LF line
    console_line m = {};
    CHECK(feed_extra(&m, "set name " + std::string(200 - 9, 'n') + "\n").empty());
    const auto next = feed_extra(&m, "status\n");
    REQUIRE(next.size() == 1);
    CHECK(next[0] == "status");
    CHECK(console_route_line(next[0].c_str(), true) == CONSOLE_ROUTE_EXTRA);
}

// The reader (serial_snapshot.c) hands the extra handler only a line console_line_feed()
// returned whole, and answers `console: line too long, dropped` when `dropped` is set: so an
// over-long line gets the reader's answer and never reaches the extra component.
TEST_CASE("Console line, extra build: an over-long line is marked dropped and never delivered",
          "[esp32][console]") {
    console_line l = {};
    const std::string too_long = "set name " + std::string(250, 'n');
    int delivered = 0;
    for (char c : too_long) {
        delivered += console_line_feed(&l, static_cast<unsigned char>(c)) ? 1 : 0;
        CHECK_FALSE(l.dropped);
    }
    CHECK_FALSE(console_line_feed(&l, '\n')); // not whole: nothing for the parser or the extra
    CHECK(l.dropped);                         // the byte that ended it: the reader answers
    CHECK(delivered == 0);
    CHECK(l.buf[0] == '\0');
    // the next byte clears the mark, and the next line is whole again
    CHECK_FALSE(console_line_feed(&l, 's'));
    CHECK_FALSE(l.dropped);
    for (char c : std::string("tats")) {
        console_line_feed(&l, static_cast<unsigned char>(c));
    }
    CHECK(console_line_feed(&l, '\n'));
    CHECK_FALSE(l.dropped);
    CHECK(std::string(l.buf) == "stats");
    // exactly 199 characters: whole, delivered, not dropped
    console_line m = {};
    for (char c : std::string(199, 'x')) {
        console_line_feed(&m, static_cast<unsigned char>(c));
    }
    CHECK(console_line_feed(&m, '\n'));
    CHECK_FALSE(m.dropped);
}
