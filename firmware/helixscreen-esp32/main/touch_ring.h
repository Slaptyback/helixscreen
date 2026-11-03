// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The queue between the touch polling task and LVGL's read callback. The task reads
// the controller on its own schedule and queues every press, move and release; the
// callback drains the queue one sample per read and asks LVGL to read again while
// samples remain, so a tap made during a long UI cycle still arrives as a press and
// a release instead of being missed. One producer and one consumer, no lock. Free
// of ESP-IDF so the host suite tests it.

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int16_t x;
    int16_t y;
    bool pressed;
} touch_sample;

// A power of two. At the task's 10ms poll, a finger moving the whole time fills it
// in 640ms of UI stall; past that, moves are dropped and the reader falls back to
// the latest reading once the queue drains.
#define TOUCH_RING_CAP 64u

typedef struct {
    touch_sample buf[TOUCH_RING_CAP];
    uint32_t head; // next slot written; the producer's
    uint32_t tail; // next slot read; the consumer's
} touch_ring;

// Producer side. False when full; the sample is not queued.
static inline bool touch_ring_push(touch_ring* r, touch_sample s) {
    const uint32_t head = __atomic_load_n(&r->head, __ATOMIC_RELAXED);
    const uint32_t tail = __atomic_load_n(&r->tail, __ATOMIC_ACQUIRE);
    if (head - tail >= TOUCH_RING_CAP) {
        return false;
    }
    r->buf[head % TOUCH_RING_CAP] = s;
    __atomic_store_n(&r->head, head + 1, __ATOMIC_RELEASE);
    return true;
}

// Consumer side. False when empty.
static inline bool touch_ring_pop(touch_ring* r, touch_sample* out) {
    const uint32_t tail = __atomic_load_n(&r->tail, __ATOMIC_RELAXED);
    const uint32_t head = __atomic_load_n(&r->head, __ATOMIC_ACQUIRE);
    if (head == tail) {
        return false;
    }
    *out = r->buf[tail % TOUCH_RING_CAP];
    __atomic_store_n(&r->tail, tail + 1, __ATOMIC_RELEASE);
    return true;
}

// One LVGL read: the oldest queued sample, with *more set while others wait behind
// it; with nothing queued, latest (the controller's most recent reading).
static inline touch_sample touch_ring_next(touch_ring* r, touch_sample latest, bool* more) {
    touch_sample s;
    if (!touch_ring_pop(r, &s)) {
        *more = false;
        return latest;
    }
    *more =
        __atomic_load_n(&r->head, __ATOMIC_ACQUIRE) != __atomic_load_n(&r->tail, __ATOMIC_RELAXED);
    return s;
}

// Whether cur is worth queueing after prev: a press, a release, or a move while
// pressed.
static inline bool touch_sample_changed(touch_sample prev, touch_sample cur) {
    if (prev.pressed != cur.pressed) {
        return true;
    }
    return cur.pressed && (prev.x != cur.x || prev.y != cur.y);
}

// The latest reading as one word, so the reader takes it whole. Coordinates are
// 0..32767.
static inline uint32_t touch_sample_pack(touch_sample s) {
    return ((uint32_t)s.x & 0x7FFFu) | (((uint32_t)s.y & 0x7FFFu) << 15) |
           ((uint32_t)(s.pressed ? 1 : 0) << 30);
}

static inline touch_sample touch_sample_unpack(uint32_t w) {
    touch_sample s;
    s.x = (int16_t)(w & 0x7FFFu);
    s.y = (int16_t)((w >> 15) & 0x7FFFu);
    s.pressed = ((w >> 30) & 1u) != 0;
    return s;
}
