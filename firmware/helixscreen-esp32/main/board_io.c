// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
#include "board_io.h"

#if BOARD_IO_EXPANDER

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "io_expander_ch32v003.h"

static const char* TAG = "board_io";

// The expander is a microcontroller, not a register chip: Waveshare's driver gives
// each transfer 100ms, and so does this one.
#define EXPANDER_I2C_TIMEOUT_MS 100
#define EXPANDER_I2C_HZ 400000

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_expander_dev;
static ch32v003_t s_expander;

i2c_master_bus_handle_t board_io_i2c_bus(void) {
    if (s_bus)
        return s_bus;
    i2c_master_bus_config_t cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = 0,
        .scl_io_num = BOARD_TOUCH_I2C_SCL,
        .sda_io_num = BOARD_TOUCH_I2C_SDA,
        .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_master_bus(&cfg, &s_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c master bus init failed: %s", esp_err_to_name(err));
        s_bus = NULL;
    }
    return s_bus;
}

static int expander_xfer(void* ctx, const uint8_t* tx, size_t tx_len, uint8_t* rx, size_t rx_len) {
    i2c_master_dev_handle_t dev = (i2c_master_dev_handle_t)ctx;
    esp_err_t err =
        rx_len ? i2c_master_transmit_receive(dev, tx, tx_len, rx, rx_len, EXPANDER_I2C_TIMEOUT_MS)
               : i2c_master_transmit(dev, tx, tx_len, EXPANDER_I2C_TIMEOUT_MS);
    return err == ESP_OK ? 0 : -1;
}

esp_err_t board_io_panel_power_on(void) {
    i2c_master_bus_handle_t bus = board_io_i2c_bus();
    if (!bus)
        return ESP_FAIL;
    if (!s_expander_dev) {
        i2c_device_config_t dev_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = BOARD_IO_EXPANDER_I2C_ADDR,
            .scl_speed_hz = EXPANDER_I2C_HZ,
        };
        esp_err_t err = i2c_master_bus_add_device(bus, &dev_cfg, &s_expander_dev);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "expander device add failed: %s", esp_err_to_name(err));
            return err;
        }
    }
    if (ch32v003_init(&s_expander, expander_xfer, s_expander_dev, BOARD_EXIO_INITIAL) != 0) {
        ESP_LOGE(TAG, "I/O expander at 0x%02x did not answer: the panel has no power",
                 BOARD_IO_EXPANDER_I2C_ADDR);
        return ESP_FAIL;
    }
    // The panel's reset, as the board's own configuration pulses it.
    if (ch32v003_set_level(&s_expander, BOARD_EXIO_LCD_RST, false) != 0)
        return ESP_FAIL;
    vTaskDelay(pdMS_TO_TICKS(10));
    if (ch32v003_set_level(&s_expander, BOARD_EXIO_LCD_RST, true) != 0)
        return ESP_FAIL;
    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_LOGI(TAG, "I/O expander up at 0x%02x, lines 0x%02x", BOARD_IO_EXPANDER_I2C_ADDR,
             s_expander.output);
    return ESP_OK;
}

esp_err_t board_io_set(unsigned exio, bool high) {
    if (!s_expander.ready)
        return ESP_ERR_INVALID_STATE;
    return ch32v003_set_level(&s_expander, exio, high) == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t board_io_set_pwm(uint8_t percent) {
    if (!s_expander.ready)
        return ESP_ERR_INVALID_STATE;
    if (ch32v003_set_pwm(&s_expander, percent) != 0)
        return ESP_FAIL;
    const unsigned capped = percent > CH32V003_PWM_MAX_PERCENT ? CH32V003_PWM_MAX_PERCENT : percent;
    ESP_LOGI(TAG, "expander PWM %u%% (duty %u of 255)", capped, capped * 255u / 100u);
    return ESP_OK;
}

esp_err_t board_io_touch_reset(void) {
    if (!s_expander.ready)
        return ESP_ERR_INVALID_STATE;
    gpio_config_t irq = {.pin_bit_mask = 1ULL << BOARD_TOUCH_PIN_IRQ, .mode = GPIO_MODE_OUTPUT};
    esp_err_t err = gpio_config(&irq);
    if (err != ESP_OK)
        return err;
    gpio_set_level(BOARD_TOUCH_PIN_IRQ, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    err = board_io_set(BOARD_EXIO_TOUCH_RST, false);
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(100));
        err = board_io_set(BOARD_EXIO_TOUCH_RST, true);
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    gpio_reset_pin(BOARD_TOUCH_PIN_IRQ);
    return err;
}

#endif
