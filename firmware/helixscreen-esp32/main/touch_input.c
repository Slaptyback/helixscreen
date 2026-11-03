// SPDX-License-Identifier: GPL-3.0-or-later
#include "touch_input.h"

#include "board.h"
#include "board_io.h"
#include "driver/i2c_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch_gt911.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "lvgl_glue.h"
#include "touch_drag.h"
#include "touch_ring.h"

static const char* TAG = "touch";

// On a board with an I/O expander the bus is shared with it (board_io.c owns it),
// so a failed probe leaves it up; otherwise the bus is the touch controller's own.
#if BOARD_IO_EXPANDER
#define TOUCH_RELEASE_BUS(bus) ((void)(bus))
#else
#define TOUCH_RELEASE_BUS(bus) i2c_del_master_bus(bus)
#endif
static esp_lcd_touch_handle_t s_touch;
static bool s_available;

// The controller is polled by its own task above the UI thread's priority, so a
// long lv_timer_handler cycle delays a touch instead of losing it: every press,
// move and release waits in s_ring for the next read. Without the task (it could
// not be created) the read callback polls the controller itself.
#define TOUCH_POLL_MS 10
#define TOUCH_TASK_STACK 4096
#define TOUCH_TASK_PRIO 6
static touch_ring s_ring;
static uint32_t s_latest; // touch_sample_pack() of the newest reading
static bool s_polled_by_task;

// A tap injected from the serial console: reported as a press for a few reads
// so LVGL registers it, then the real controller takes over and reads release.
static volatile int16_t s_inject_x;
static volatile int16_t s_inject_y;
static volatile int s_inject_reads;

void touch_input_inject_tap(int x, int y) {
    s_inject_x = (int16_t)x;
    s_inject_y = (int16_t)y;
    s_inject_reads = 3;
}

// A drag injected from the serial console. The request is copied on the next
// read, which runs on the UI thread, as everything after it does.
#define DRAG_SETTLE_MS 1500
static touch_drag s_drag_request;
static volatile bool s_drag_pending;
static touch_drag s_drag;
static bool s_drag_active;
static int64_t s_drag_t0_us;
static int64_t s_drag_last_read_us;
static uint32_t s_drag_reads;
static uint32_t s_drag_gap_max_us;

void touch_input_inject_drag(int x1, int y1, int x2, int y2, int ms) {
    s_drag_request = (touch_drag){(int16_t)x1, (int16_t)y1, (int16_t)x2, (int16_t)y2, ms};
    s_drag_pending = true;
}

// True while an injected drag owns the reads; fills data with its point.
static bool drag_read(lv_indev_data_t* data) {
    const int64_t now = esp_timer_get_time();
    if (s_drag_pending) {
        s_drag = s_drag_request;
        s_drag_pending = false;
        s_drag_active = true;
        s_drag_t0_us = now;
        s_drag_last_read_us = now;
        s_drag_reads = 0;
        s_drag_gap_max_us = 0;
        lvgl_glue_perf_begin();
    }
    if (!s_drag_active) {
        return false;
    }
    const uint32_t gap = (uint32_t)(now - s_drag_last_read_us);
    if (gap > s_drag_gap_max_us) {
        s_drag_gap_max_us = gap;
    }
    s_drag_last_read_us = now;
    s_drag_reads++;
    int16_t x = 0;
    int16_t y = 0;
    if (touch_drag_point(&s_drag, (int32_t)((now - s_drag_t0_us) / 1000), &x, &y)) {
        data->point.x = x;
        data->point.y = y;
        data->state = LV_INDEV_STATE_PRESSED;
        return true;
    }
    s_drag_active = false;
    ESP_LOGI(TAG, "[drag] %ldms: %lu touch reads, longest gap %lums", (long)s_drag.ms,
             (unsigned long)s_drag_reads, (unsigned long)(s_drag_gap_max_us / 1000));
    lvgl_glue_perf_end(DRAG_SETTLE_MS);
    data->state = LV_INDEV_STATE_RELEASED;
    return true;
}

// One read of the controller.
static touch_sample read_controller(void) {
    esp_lcd_touch_read_data(s_touch);
    uint16_t x, y;
    uint8_t cnt = 0;
    touch_sample s = {0, 0, false};
    if (esp_lcd_touch_get_coordinates(s_touch, &x, &y, NULL, &cnt, 1) && cnt) {
        s.x = (int16_t)x;
        s.y = (int16_t)y;
        s.pressed = true;
    }
    return s;
}

static void touch_task(void* arg) {
    (void)arg;
    touch_sample queued = {0, 0, false};
    uint32_t dropped = 0;
    while (true) {
        touch_sample s = read_controller();
        if (!s.pressed) {
            // A release reports no point; it happens where the finger last was.
            s.x = queued.x;
            s.y = queued.y;
        }
        __atomic_store_n(&s_latest, touch_sample_pack(s), __ATOMIC_RELEASE);
        if (touch_sample_changed(queued, s)) {
            if (touch_ring_push(&s_ring, s)) {
                queued = s;
                if (dropped) {
                    ESP_LOGW(TAG, "touch queue was full: %lu samples dropped",
                             (unsigned long)dropped);
                    dropped = 0;
                }
            } else {
                dropped++;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(TOUCH_POLL_MS));
    }
}

static void indev_read(lv_indev_t* indev, lv_indev_data_t* data) {
    (void)indev;
    if (drag_read(data)) {
        return;
    }
    if (s_inject_reads > 0) {
        --s_inject_reads;
        data->point.x = s_inject_x;
        data->point.y = s_inject_y;
        data->state = LV_INDEV_STATE_PRESSED;
        return;
    }
    touch_sample t;
    if (s_polled_by_task) {
        bool more = false;
        t = touch_ring_next(
            &s_ring, touch_sample_unpack(__atomic_load_n(&s_latest, __ATOMIC_ACQUIRE)), &more);
        data->continue_reading = more;
    } else {
        t = read_controller();
    }
    if (t.pressed) {
        data->point.x = t.x;
        data->point.y = t.y;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

bool touch_input_init(void) {
    s_available = false;
#if BOARD_IO_EXPANDER
    i2c_master_bus_handle_t bus = board_io_i2c_bus();
    if (!bus) {
        ESP_LOGE(TAG, "no i2c bus for the GT911");
        return false;
    }
    // The GT911's reset is an expander line, so esp_lcd_touch cannot pulse it
    // (rst_gpio_num is -1): reset it here, IRQ held low, which leaves it at 0x5D.
    esp_err_t err = board_io_touch_reset();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GT911 reset through the I/O expander failed: %s - continuing without touch",
                 esp_err_to_name(err));
        return false;
    }
#else
    i2c_master_bus_config_t bus_cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = 0,
        .scl_io_num = BOARD_TOUCH_I2C_SCL,
        .sda_io_num = BOARD_TOUCH_I2C_SDA,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus = NULL;
    esp_err_t err = i2c_new_master_bus(&bus_cfg, &bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c master bus init failed: %s", esp_err_to_name(err));
        return false;
    }
#endif

    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
    err = esp_lcd_new_panel_io_i2c(bus, &io_cfg, &io);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GT911 panel io init failed: %s", esp_err_to_name(err));
        TOUCH_RELEASE_BUS(bus);
        return false;
    }

    esp_lcd_touch_config_t tp_cfg = {
        .x_max = BOARD_LCD_H_RES,
        .y_max = BOARD_LCD_V_RES,
        .rst_gpio_num = BOARD_TOUCH_PIN_RST,
        .int_gpio_num = BOARD_TOUCH_PIN_IRQ,
    };
    // This is the step that actually talks to the controller (GT911 product-ID
    // read), so a degraded or disconnected touch ribbon fails here rather than
    // at bus creation. It must not be fatal: aborting leaves the board in a
    // reset loop with a perfectly usable display.
    err = esp_lcd_touch_new_i2c_gt911(io, &tp_cfg, &s_touch);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GT911 probe failed: %s - continuing without touch", esp_err_to_name(err));
        s_touch = NULL;
        esp_lcd_panel_io_del(io);
        TOUCH_RELEASE_BUS(bus);
        return false;
    }

    // Registration happens only after a successful probe: indev_read
    // dereferences s_touch unconditionally, so a registered read callback with
    // a null handle would fault on the first render tick.
    lv_indev_t* indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, indev_read);
    s_polled_by_task =
        xTaskCreate(touch_task, "touch", TOUCH_TASK_STACK, NULL, TOUCH_TASK_PRIO, NULL) == pdPASS;
    if (!s_polled_by_task) {
        ESP_LOGW(TAG, "no memory for the touch task; the UI thread polls touch");
    }
    s_available = true;
    ESP_LOGI(TAG, "GT911 indev registered%s", s_polled_by_task ? ", polled by its own task" : "");
    return true;
}

bool touch_input_available(void) {
    return s_available;
}
