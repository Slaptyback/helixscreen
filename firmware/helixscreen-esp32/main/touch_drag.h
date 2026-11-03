// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A drag injected from the serial console ("drag X1 Y1 X2 Y2 MS"), as the touch
// reads see it. Free of ESP-IDF so the host suite tests it.

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int16_t x1;
    int16_t y1;
    int16_t x2;
    int16_t y2;
    int32_t ms;
} touch_drag;

// Where the finger is elapsed_ms after the drag pressed: on the straight line from
// (x1, y1) to (x2, y2) at constant speed, reaching the end at ms. False once ms has
// passed, which the read reports as a release.
static inline bool touch_drag_point(const touch_drag* d, int32_t elapsed_ms, int16_t* x,
                                    int16_t* y) {
    if (elapsed_ms > d->ms) {
        return false;
    }
    if (d->ms <= 0) {
        *x = d->x2;
        *y = d->y2;
        return true;
    }
    *x = (int16_t)(d->x1 + (int32_t)(d->x2 - d->x1) * elapsed_ms / d->ms);
    *y = (int16_t)(d->y1 + (int32_t)(d->y2 - d->y1) * elapsed_ms / d->ms);
    return true;
}
