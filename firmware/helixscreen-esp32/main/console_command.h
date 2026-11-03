// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The serial console's command grammar, free of ESP-IDF so the host suite tests it.
// It runs on the console reader task, whose stack is small, so numbers go through
// strtol rather than newlib's much deeper sscanf.

#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    CONSOLE_CMD_NONE,
    CONSOLE_CMD_SNAP,
    CONSOLE_CMD_NOTES,
    CONSOLE_CMD_STACK,
    CONSOLE_CMD_SNAPLINE, // a = line number
    CONSOLE_CMD_TAP,      // a = x, b = y, panel coordinates
    CONSOLE_CMD_PWM,      // a = backlight PWM duty, percent
    CONSOLE_CMD_DISP,     // a = backlight enable line, 0 or 1
    CONSOLE_CMD_DRAG,     // (a, b) to (c, d), panel coordinates, over e milliseconds
} console_cmd_kind;

typedef struct {
    console_cmd_kind kind;
    int a;
    int b;
    int c;
    int d;
    int e;
} console_cmd;

// Tap coordinates are carried as int16_t into the touch driver.
#define CONSOLE_TAP_COORD_MAX 32767L
#define CONSOLE_SNAPLINE_MAX 2147483647L
// pwm takes a percent, disp a line level.
#define CONSOLE_PWM_MAX 100L
#define CONSOLE_DISP_MAX 1L
// A drag's duration, in milliseconds.
#define CONSOLE_DRAG_MS_MAX 10000L

// Reads one or more spaces then a non-negative decimal no larger than max from *p,
// and advances *p past it. No sign, no other leading characters.
static inline bool console_parse_number(const char** p, long max, int* out) {
    const char* s = *p;
    if (*s != ' ') {
        return false;
    }
    while (*s == ' ') {
        ++s;
    }
    if (*s < '0' || *s > '9') {
        return false;
    }
    char* end = NULL;
    errno = 0;
    const long v = strtol(s, &end, 10);
    if (errno == ERANGE || v > max) {
        return false;
    }
    *out = (int)v;
    *p = end;
    return true;
}

// A command with trailing characters, a missing or out-of-range number, or an
// unknown word is CONSOLE_CMD_NONE.
static inline console_cmd console_parse_line(const char* line) {
    console_cmd cmd = {CONSOLE_CMD_NONE, 0, 0, 0, 0, 0};
    if (strcmp(line, "snap") == 0) {
        cmd.kind = CONSOLE_CMD_SNAP;
    } else if (strcmp(line, "notes") == 0) {
        cmd.kind = CONSOLE_CMD_NOTES;
    } else if (strcmp(line, "stack") == 0) {
        cmd.kind = CONSOLE_CMD_STACK;
    } else if (strncmp(line, "snapline", 8) == 0) {
        const char* p = line + 8;
        if (console_parse_number(&p, CONSOLE_SNAPLINE_MAX, &cmd.a) && *p == '\0') {
            cmd.kind = CONSOLE_CMD_SNAPLINE;
        }
    } else if (strncmp(line, "tap", 3) == 0) {
        const char* p = line + 3;
        if (console_parse_number(&p, CONSOLE_TAP_COORD_MAX, &cmd.a) &&
            console_parse_number(&p, CONSOLE_TAP_COORD_MAX, &cmd.b) && *p == '\0') {
            cmd.kind = CONSOLE_CMD_TAP;
        }
    } else if (strncmp(line, "pwm", 3) == 0) {
        const char* p = line + 3;
        if (console_parse_number(&p, CONSOLE_PWM_MAX, &cmd.a) && *p == '\0') {
            cmd.kind = CONSOLE_CMD_PWM;
        }
    } else if (strncmp(line, "drag", 4) == 0) {
        const char* p = line + 4;
        if (console_parse_number(&p, CONSOLE_TAP_COORD_MAX, &cmd.a) &&
            console_parse_number(&p, CONSOLE_TAP_COORD_MAX, &cmd.b) &&
            console_parse_number(&p, CONSOLE_TAP_COORD_MAX, &cmd.c) &&
            console_parse_number(&p, CONSOLE_TAP_COORD_MAX, &cmd.d) &&
            console_parse_number(&p, CONSOLE_DRAG_MS_MAX, &cmd.e) && *p == '\0') {
            cmd.kind = CONSOLE_CMD_DRAG;
        }
    } else if (strncmp(line, "disp", 4) == 0) {
        const char* p = line + 4;
        if (console_parse_number(&p, CONSOLE_DISP_MAX, &cmd.a) && *p == '\0') {
            cmd.kind = CONSOLE_CMD_DISP;
        }
    }
    return cmd;
}

// A console line as the reader collects it, byte by byte. Room for the longest command
// (a drag with five full numbers is 34 characters) and then some; a build whose console
// takes longer lines defines a larger size before including this header.
#ifndef CONSOLE_LINE_MAX
#define CONSOLE_LINE_MAX 64
#endif

typedef struct {
    char buf[CONSOLE_LINE_MAX];
    size_t len;
    bool overflow; // this line outgrew buf; it is dropped when it ends
    bool dropped;  // the byte just fed ended a line too long for buf
} console_line;

// Feeds one byte. True when a line ended (CR or LF) whole: buf holds it, NUL-ended,
// for console_parse_line. A line longer than buf is dropped whole when it ends,
// never parsed cut short: a cut drag can still parse, with other numbers. The byte
// that ends a dropped line sets `dropped`, so the reader can still answer it.
static inline bool console_line_feed(console_line* l, int c) {
    l->dropped = false;
    if (c == '\r' || c == '\n') {
        const bool whole = !l->overflow;
        l->dropped = !whole;
        l->buf[whole ? l->len : 0] = '\0';
        l->len = 0;
        l->overflow = false;
        return whole;
    }
    if (l->len < sizeof(l->buf) - 1) {
        l->buf[l->len++] = (char)c;
    } else {
        l->overflow = true;
    }
    return false;
}

// Where a typed line goes when the image carries an extra component with a console of its own
// (HELIX_EXTRA_COMPONENT, serial_snapshot.c): this console's own words stay here, `help` is
// answered by both, every other line goes to the extra handler.
typedef enum {
    CONSOLE_ROUTE_NONE,  // nothing to do (an empty line; any unknown line without an extra)
    CONSOLE_ROUTE_OWN,   // this grammar's word, well formed or not (console_parse_line)
    CONSOLE_ROUTE_EXTRA, // the extra component's line
    CONSOLE_ROUTE_HELP,  // `help`: this console's words, and the extra's own help
} console_route;

// The one-line answer to `help` for this console's own words.
#define CONSOLE_HELP_LINE                                                                          \
    "screen console: snap | snapline N | notes | stack | tap X Y | drag X1 Y1 X2 Y2 MS | pwm N | " \
    "disp 0|1"

static inline console_route console_route_line(const char* line, bool has_extra) {
    static const char* const own[] = {"snap", "snapline", "notes", "stack",
                                      "tap",  "pwm",      "disp",  "drag"};
    if (line[0] == '\0') {
        return CONSOLE_ROUTE_NONE;
    }
    // The first word, as far as the first space.
    size_t word = 0;
    while (line[word] != '\0' && line[word] != ' ') {
        ++word;
    }
    for (size_t i = 0; i < sizeof(own) / sizeof(own[0]); ++i) {
        if (strlen(own[i]) == word && strncmp(line, own[i], word) == 0) {
            return CONSOLE_ROUTE_OWN;
        }
    }
    if (word == 4 && strncmp(line, "help", 4) == 0 && line[4] == '\0') {
        return CONSOLE_ROUTE_HELP;
    }
    return has_extra ? CONSOLE_ROUTE_EXTRA : CONSOLE_ROUTE_NONE;
}
