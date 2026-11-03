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
 *        disp, drag).
 */

#include "firmware/helixscreen-esp32/main/console_command.h"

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
