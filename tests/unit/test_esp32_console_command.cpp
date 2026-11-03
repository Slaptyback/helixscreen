// Copyright (C) 2025-2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later
//
// TEST_MIRROR_OK: exercises the shipped ESP32 header unmodified --
//                 firmware/helixscreen-esp32/main/console_command.h. That
//                 is production firmware code; this gate only scans include/ and src/, so
//                 a firmware/ include reads to it as no include at all.

/**
 * @file test_esp32_console_command.cpp
 * @brief The ESP32 serial console's command grammar (snap, notes, stack, snapline, tap, pwm,
 *        disp, drag), and which lines go to an extra component's handler.
 */

#include "firmware/helixscreen-esp32/main/console_command.h"

#include <string>
#include <vector>

#include "../catch_amalgamated.hpp"

TEST_CASE("Console command: bare words", "[esp32][console]") {
    CHECK(console_parse_line("snap").kind == CONSOLE_CMD_SNAP);
    CHECK(console_parse_line("notes").kind == CONSOLE_CMD_NOTES);
    CHECK(console_parse_line("stack").kind == CONSOLE_CMD_STACK);
    CHECK(console_parse_line("snap ").kind == CONSOLE_CMD_NONE);
    CHECK(console_parse_line("stacks").kind == CONSOLE_CMD_NONE);
    CHECK(console_parse_line("").kind == CONSOLE_CMD_NONE);
}

TEST_CASE("Console command: tap X Y", "[esp32][console]") {
    const console_cmd cmd = console_parse_line("tap 208 110");
    CHECK(cmd.kind == CONSOLE_CMD_TAP);
    CHECK(cmd.a == 208);
    CHECK(cmd.b == 110);

    const console_cmd spaced = console_parse_line("tap  0   32767");
    CHECK(spaced.kind == CONSOLE_CMD_TAP);
    CHECK(spaced.a == 0);
    CHECK(spaced.b == 32767);
}

TEST_CASE("Console command: snapline N", "[esp32][console]") {
    const console_cmd cmd = console_parse_line("snapline 1234");
    CHECK(cmd.kind == CONSOLE_CMD_SNAPLINE);
    CHECK(cmd.a == 1234);
    CHECK(console_parse_line("snapline 0").a == 0);
    CHECK(console_parse_line("snapline 2147483647").kind == CONSOLE_CMD_SNAPLINE);
}

TEST_CASE("Console command: garbage is no command", "[esp32][console]") {
    for (const char* line :
         {"tap", "tap 1", "tap 1 2 3", "tap 1 2x", "tap x 2", "tap1 2", "tap -1 5", "tap +1 5",
          "tap 1 -5", "snapline", "snapline ", "snapline x", "snapline5", "snapline 5 ",
          "snapline -1", "\x01\xff", "snapfoo 1"}) {
        INFO(line);
        CHECK(console_parse_line(line).kind == CONSOLE_CMD_NONE);
    }
}

TEST_CASE("Console command: out-of-range numbers are no command", "[esp32][console]") {
    CHECK(console_parse_line("tap 32768 1").kind == CONSOLE_CMD_NONE);
    CHECK(console_parse_line("tap 1 32768").kind == CONSOLE_CMD_NONE);
    CHECK(console_parse_line("snapline 2147483648").kind == CONSOLE_CMD_NONE);
    CHECK(console_parse_line("snapline 99999999999999999999").kind == CONSOLE_CMD_NONE);
}

TEST_CASE("Console command: pwm N, a duty in percent", "[esp32][console]") {
    const console_cmd cmd = console_parse_line("pwm 50");
    CHECK(cmd.kind == CONSOLE_CMD_PWM);
    CHECK(cmd.a == 50);
    CHECK(console_parse_line("pwm 0").kind == CONSOLE_CMD_PWM);
    CHECK(console_parse_line("pwm 0").a == 0);
    CHECK(console_parse_line("pwm 100").a == 100);
    CHECK(console_parse_line("pwm  7").a == 7);
}

TEST_CASE("Console command: disp 0 or 1", "[esp32][console]") {
    CHECK(console_parse_line("disp 0").kind == CONSOLE_CMD_DISP);
    CHECK(console_parse_line("disp 0").a == 0);
    CHECK(console_parse_line("disp 1").kind == CONSOLE_CMD_DISP);
    CHECK(console_parse_line("disp 1").a == 1);
}

TEST_CASE("Console command: pwm and disp refuse what they cannot write", "[esp32][console]") {
    for (const char* line : {"pwm", "pwm ", "pwm 101", "pwm -1", "pwm 5 ", "pwm50", "pwm x", "disp",
                             "disp 2", "disp -1", "disp 1 ", "disp1", "displ 1"}) {
        INFO(line);
        CHECK(console_parse_line(line).kind == CONSOLE_CMD_NONE);
    }
}

TEST_CASE("Console command: drag X1 Y1 X2 Y2 MS", "[esp32][console]") {
    const console_cmd cmd = console_parse_line("drag 500 450 500 150 800");
    CHECK(cmd.kind == CONSOLE_CMD_DRAG);
    CHECK(cmd.a == 500);
    CHECK(cmd.b == 450);
    CHECK(cmd.c == 500);
    CHECK(cmd.d == 150);
    CHECK(cmd.e == 800);

    const console_cmd spaced = console_parse_line("drag  0 32767  1   2 10000");
    CHECK(spaced.kind == CONSOLE_CMD_DRAG);
    CHECK(spaced.b == 32767);
    CHECK(spaced.e == 10000);
    CHECK(console_parse_line("drag 1 2 3 4 0").kind == CONSOLE_CMD_DRAG);
}

TEST_CASE("Console command: drag refuses a short, long or out-of-range line", "[esp32][console]") {
    for (const char* line :
         {"drag", "drag 1 2 3 4", "drag 1 2 3 4 5 6", "drag 1 2 3 4 5 ", "drag 1 2 3 4 10001",
          "drag 32768 1 1 1 1", "drag 1 1 1 32768 1", "drag -1 2 3 4 5", "drag1 2 3 4 5",
          "drags 1 2 3 4 5", "drag 1 2 3 4 x"}) {
        INFO(line);
        CHECK(console_parse_line(line).kind == CONSOLE_CMD_NONE);
    }
}

namespace {

// Feeds a whole string; returns the lines that ended, as the reader would parse them.
std::vector<std::string> feed(console_line* l, const std::string& bytes) {
    std::vector<std::string> out;
    for (char c : bytes) {
        if (console_line_feed(l, static_cast<unsigned char>(c))) {
            out.emplace_back(l->buf);
        }
    }
    return out;
}

} // namespace

TEST_CASE("Console line: the longest drag fits whole", "[esp32][console]") {
    console_line l = {};
    const auto lines = feed(&l, "drag 32767 32767 32767 32767 10000\n");
    REQUIRE(lines.size() == 1);
    CHECK(lines[0] == "drag 32767 32767 32767 32767 10000");
    CHECK(console_parse_line(lines[0].c_str()).kind == CONSOLE_CMD_DRAG);
}

TEST_CASE("Console line: a line too long is dropped whole, never cut short", "[esp32][console]") {
    console_line l = {};
    const std::string too_long =
        "drag 100 300 900 300 500" + std::string(CONSOLE_LINE_MAX, ' ') + "\n";
    CHECK(feed(&l, too_long.substr(0, too_long.size() - 1)).empty());
    CHECK_FALSE(l.dropped);
    CHECK(feed(&l, "\n").empty());
    // The byte that ended it says so, so the reader can answer the line.
    CHECK(l.dropped);
    const auto next = feed(&l, "snap\n");
    CHECK_FALSE(l.dropped);
    REQUIRE(next.size() == 1);
    CHECK(next[0] == "snap");
}

TEST_CASE("Console line: CR and LF each end a line, and the empty one between is no command",
          "[esp32][console]") {
    console_line l = {};
    const auto lines = feed(&l, "tap 1 2\r\nnotes\n");
    REQUIRE(lines.size() == 3);
    CHECK(lines[0] == "tap 1 2");
    CHECK(lines[1] == "");
    CHECK(console_parse_line(lines[1].c_str()).kind == CONSOLE_CMD_NONE);
    CHECK(lines[2] == "notes");
}

// An extra component (HELIX_EXTRA_COMPONENT_DIRS, docs/devel/ESP32_WAVESHARE_7B.md) takes the
// lines this grammar does not know; the console's own words always stay here, a malformed one
// included, and `help` is answered by both.
TEST_CASE("Console route: own words stay, the rest goes to the extra handler", "[esp32][console]") {
    for (const char* own : {"snap", "notes", "stack", "snapline 3", "tap 1 2", "pwm 50", "disp 1",
                            "drag 1 2 3 4 500"}) {
        INFO(own);
        CHECK(console_route_line(own, true) == CONSOLE_ROUTE_OWN);
        CHECK(console_route_line(own, false) == CONSOLE_ROUTE_OWN);
    }
    // A malformed own word is still the console's (ignored, as before), never the extra's.
    for (const char* malformed :
         {"tap", "tap 1", "pwm 101", "disp 2", "drag 1 2", "snapline x", "snap ", "stack 1"}) {
        INFO(malformed);
        CHECK(console_route_line(malformed, true) == CONSOLE_ROUTE_OWN);
    }
    for (const char* other : {"status", "stats", "set printer tcp", "show", "save", "reboot",
                              "stop 1", "tapx", "snapshot", "dragon", "drag1 2 3 4 5"}) {
        INFO(other);
        CHECK(console_route_line(other, true) == CONSOLE_ROUTE_EXTRA);
        CHECK(console_route_line(other, false) == CONSOLE_ROUTE_NONE);
    }
    CHECK(console_route_line("help", true) == CONSOLE_ROUTE_HELP);
    CHECK(console_route_line("help", false) == CONSOLE_ROUTE_HELP);
    CHECK(console_route_line("", true) == CONSOLE_ROUTE_NONE);
    CHECK(console_route_line("", false) == CONSOLE_ROUTE_NONE);
}

TEST_CASE("Console route: the help line names every own word", "[esp32][console]") {
    const char* help = CONSOLE_HELP_LINE;
    for (const char* word : {"snap", "snapline", "notes", "stack", "tap", "pwm", "disp", "drag"}) {
        INFO(word);
        CHECK(strstr(help, word) != nullptr);
    }
}
