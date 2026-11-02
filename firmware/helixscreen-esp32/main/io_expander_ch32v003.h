// SPDX-License-Identifier: GPL-3.0-or-later AND Apache-2.0
//
// Copyright (C) 2026 Slaptyback. Ported for Rosetta Hub; see NOTICE beside this file: this
// file is GPL-3.0-or-later and carries Apache-2.0 material, whose notice follows.
// The I/O expander of the Waveshare ESP32-S3-Touch-LCD-7B: a CH32V003 running
// Waveshare's expander firmware at I2C 0x24. The registers and what each access does
// are Waveshare's io_extension.c and io_extension.h (github.com/waveshareteam/
// ESP32-S3-Touch-LCD-7B, commit c652c902db607f7ffb376257393cfd7657aa6428,
// examples/ESP-IDF/*/components/io_extension, Apache-2.0), as Rosetta Hub's lite board
// firmware ports them in edge/esp32/lite_budget/esp_io_expander_ch32v003.c, whose
// driver shape is Espressif's esp_io_expander_ch422g.c (ESP32_IO_Expander 1.0.1,
// SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD, Apache-2.0).
//
// Free of ESP-IDF so the host suite tests it: the bus is a transfer callback, which
// board_io.c binds to the IDF I2C master driver.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CH32V003_I2C_ADDRESS 0x24
#define CH32V003_PIN_COUNT 8

// io_extension.h
#define CH32V003_REG_MODE 0x02   // direction of EXIO0-7, bit 1 = output (write only)
#define CH32V003_REG_OUTPUT 0x03 // output levels, the whole byte per write
#define CH32V003_REG_INPUT 0x04  // input levels, one byte read
#define CH32V003_REG_PWM 0x05    // PWM duty, 0-255
#define CH32V003_REG_ADC 0x06    // ADC, two bytes read, low byte first

// IO_EXTENSION_Pwm_Output's cap, "to prevent the screen from completely turning off".
#define CH32V003_PWM_MAX_PERCENT 97

// One transaction: write tx_len bytes, then read rx_len (0 = write only). 0 on success.
typedef int (*ch32v003_xfer_fn)(void* ctx, const uint8_t* tx, size_t tx_len, uint8_t* rx,
                                size_t rx_len);

typedef struct {
    ch32v003_xfer_fn xfer;
    void* ctx;
    uint8_t output; // the levels the chip last accepted (Waveshare's Last_io_value)
    bool ready;
} ch32v003_t;

static inline int ch32v003_write_reg(ch32v003_t* dev, uint8_t reg, uint8_t value) {
    const uint8_t frame[2] = {reg, value};
    return dev->xfer(dev->ctx, frame, sizeof(frame), NULL, 0);
}

// IO_EXTENSION_Init: every line an output. The output byte is written too, so the
// chip holds initial_output from here, not whatever it powered up with.
static inline int ch32v003_init(ch32v003_t* dev, ch32v003_xfer_fn xfer, void* ctx,
                                uint8_t initial_output) {
    dev->xfer = xfer;
    dev->ctx = ctx;
    dev->output = initial_output;
    dev->ready = false;
    if (ch32v003_write_reg(dev, CH32V003_REG_MODE, 0xFF) != 0)
        return -1;
    if (ch32v003_write_reg(dev, CH32V003_REG_OUTPUT, initial_output) != 0)
        return -1;
    dev->ready = true;
    return 0;
}

// IO_EXTENSION_Output: one line's level, written as the whole output byte on every
// call. A failed write leaves the cached byte at what the chip last accepted.
static inline int ch32v003_set_level(ch32v003_t* dev, unsigned pin, bool high) {
    if (!dev->ready || pin >= CH32V003_PIN_COUNT)
        return -1;
    const uint8_t bit = (uint8_t)(1u << pin);
    const uint8_t next = high ? (uint8_t)(dev->output | bit) : (uint8_t)(dev->output & ~bit);
    if (ch32v003_write_reg(dev, CH32V003_REG_OUTPUT, next) != 0)
        return -1;
    dev->output = next;
    return 0;
}

// IO_EXTENSION_Input: all eight input levels.
static inline int ch32v003_read_inputs(ch32v003_t* dev, uint8_t* out) {
    if (!dev->ready)
        return -1;
    const uint8_t reg = CH32V003_REG_INPUT;
    return dev->xfer(dev->ctx, &reg, 1, out, 1);
}

// IO_EXTENSION_Adc_Input.
static inline int ch32v003_read_adc(ch32v003_t* dev, uint16_t* out) {
    if (!dev->ready)
        return -1;
    const uint8_t reg = CH32V003_REG_ADC;
    uint8_t raw[2] = {0, 0};
    if (dev->xfer(dev->ctx, &reg, 1, raw, sizeof(raw)) != 0)
        return -1;
    *out = (uint16_t)((raw[1] << 8) | raw[0]);
    return 0;
}

// IO_EXTENSION_Pwm_Output: percent of 255, capped at CH32V003_PWM_MAX_PERCENT.
static inline int ch32v003_set_pwm(ch32v003_t* dev, uint8_t percent) {
    if (!dev->ready)
        return -1;
    if (percent > CH32V003_PWM_MAX_PERCENT)
        percent = CH32V003_PWM_MAX_PERCENT;
    return ch32v003_write_reg(dev, CH32V003_REG_PWM, (uint8_t)(percent * 255u / 100u));
}
