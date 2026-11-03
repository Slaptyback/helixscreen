// SPDX-License-Identifier: GPL-3.0-or-later
#include "serial_snapshot.h"

#include "app_boot.h"
#include "board_display.h"
#include "console_command.h"
#include "driver/uart.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_private/freertos_debug.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "lvgl_glue.h"
#include "mbedtls/base64.h"
#include "miniz.h"
#include "src/core/lv_global.h"
#include "touch_input.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static const char* TAG = "serial_snapshot";
static atomic_bool s_requested;
static atomic_bool s_notes_requested;
static atomic_bool s_stack_requested;
static atomic_int s_resend_line = -1;
// Backlight measurement requests, run on the UI thread with the rest of the panel's I2C.
static atomic_int s_pwm_request = -1;
static atomic_int s_disp_request = -1;

#if HELIX_EXTRA_COMPONENT
// An extra component's console (extra_component.h): the lines this grammar does not know, and
// `help`, whose own answer the UI thread prints. The build gives this file a longer line
// (CONSOLE_LINE_MAX, main/CMakeLists.txt), held on the reader's stack.
static void (*s_extra)(const char* line);
static atomic_bool s_help_requested;
#define READER_STACK_BYTES (2560 + 256) // the longer line, and the handler's call

void serial_snapshot_set_extra_handler(void (*handler)(const char* line)) {
    s_extra = handler;
}
#else
#define READER_STACK_BYTES 2560
#endif

// Reads the console UART through its driver: without one, nothing delivers
// received bytes. Log output keeps writing the same UART as before.
static void reader_task(void* arg) {
    (void)arg;
    console_line line = {0};
    for (;;) {
        uint8_t byte;
        if (uart_read_bytes(CONFIG_ESP_CONSOLE_UART_NUM, &byte, 1, pdMS_TO_TICKS(200)) != 1) {
            continue;
        }
        if (console_line_feed(&line, byte)) {
#if HELIX_EXTRA_COMPONENT
            const console_route route = console_route_line(line.buf, s_extra != NULL);
            if (route == CONSOLE_ROUTE_HELP) {
                atomic_store(&s_help_requested, true);
            }
            if ((route == CONSOLE_ROUTE_EXTRA || route == CONSOLE_ROUTE_HELP) && s_extra) {
                s_extra(line.buf);
            }
            if (route != CONSOLE_ROUTE_OWN) {
                continue;
            }
#endif
            const console_cmd cmd = console_parse_line(line.buf);
            switch (cmd.kind) {
            case CONSOLE_CMD_SNAP:
                atomic_store(&s_requested, true);
                break;
            case CONSOLE_CMD_NOTES:
                atomic_store(&s_notes_requested, true);
                break;
            case CONSOLE_CMD_STACK:
                atomic_store(&s_stack_requested, true);
                break;
            case CONSOLE_CMD_SNAPLINE:
                atomic_store(&s_resend_line, cmd.a);
                break;
            case CONSOLE_CMD_TAP:
                touch_input_inject_tap(cmd.a, cmd.b);
                break;
            case CONSOLE_CMD_PWM:
                atomic_store(&s_pwm_request, cmd.a);
                break;
            case CONSOLE_CMD_DISP:
                atomic_store(&s_disp_request, cmd.a);
                break;
            case CONSOLE_CMD_DRAG:
                touch_input_inject_drag(cmd.a, cmd.b, cmd.c, cmd.d, cmd.e);
                break;
            case CONSOLE_CMD_NONE:
                break;
            }
        }
        // Every typed line gets an answer, a dropped one included.
        if (line.dropped) {
            // No formatting: this task runs on a small stack.
            fputs("console: line too long, dropped\n", stdout);
        }
    }
}

void serial_snapshot_start(void) {
    if (!uart_is_driver_installed(CONFIG_ESP_CONSOLE_UART_NUM) &&
        uart_driver_install(CONFIG_ESP_CONSOLE_UART_NUM, 256, 0, 0, NULL, 0) != ESP_OK) {
        ESP_LOGW(TAG, "console UART driver unavailable; snapshots unavailable");
        return;
    }
    if (xTaskCreate(reader_task, "snap_rx", READER_STACK_BYTES, NULL, 1, NULL) != pdPASS) {
        ESP_LOGW(TAG, "no memory for the console reader; snapshots unavailable");
    }
}

// The last dump stays in PSRAM so "snapline N" can resend one line of it.
// Task-context output (esp_log, printf) shares one locked stdout, so it never
// lands inside a line, though a log written in pieces (the WiFi driver's) can
// leave its prefix in front of one. ROM/ISR output such as a task_wdt report
// can split a line; its crc catches that.
#define SNAP_LINE_BYTES 57 // -> one 76-char base64 line

static unsigned char* s_dump;
static size_t s_dump_len;
static size_t s_dump_cap;

// Grown in fixed steps, so the buffer stays close to the compressed size.
#define SNAP_GROW_BYTES (16 * 1024)

static mz_bool put_buf(const void* buf, int len, void* user) {
    (void)user;
    if (s_dump_len + (size_t)len > s_dump_cap) {
        const size_t need = s_dump_len + (size_t)len;
        const size_t cap = (need + SNAP_GROW_BYTES - 1) / SNAP_GROW_BYTES * SNAP_GROW_BYTES;
        unsigned char* grown = heap_caps_realloc(s_dump, cap, MALLOC_CAP_SPIRAM);
        if (!grown) {
            return MZ_FALSE;
        }
        s_dump = grown;
        s_dump_cap = cap;
    }
    memcpy(s_dump + s_dump_len, buf, (size_t)len);
    s_dump_len += (size_t)len;
    return MZ_TRUE;
}

static void print_line(size_t seq) {
    const unsigned char* raw = s_dump + seq * SNAP_LINE_BYTES;
    size_t len = s_dump_len - seq * SNAP_LINE_BYTES;
    if (len > SNAP_LINE_BYTES) {
        len = SNAP_LINE_BYTES;
    }
    unsigned char b64[80];
    size_t n = 0;
    mbedtls_base64_encode(b64, sizeof(b64), &n, raw, len);
    // The crc covers "<seq> " too, so a damaged sequence number fails the line.
    char seq_text[12];
    const int seq_len = snprintf(seq_text, sizeof(seq_text), "%u ", (unsigned)seq);
    const mz_ulong crc = mz_crc32(mz_crc32(0, (const unsigned char*)seq_text, seq_len), raw, len);
    printf("SNAP:%s%08lx %.*s\n", seq_text, (unsigned long)crc, (int)n, b64);
}

// One "TASK:" line per FreeRTOS task, fewest free stack bytes first: the
// least free since the task started, and the span of its stack. The span can
// read up to 15 bytes under the depth the task was created with, since the
// port aligns the stack's top to 16 bytes. A task that exits between the
// state read and its snapshot leaves its own row unreliable and nothing
// worse: the memory of a freed TCB stays mapped.
static void print_task_stacks(void) {
    // Room for a few tasks created between the count and the state read.
    const UBaseType_t room = uxTaskGetNumberOfTasks() + 4;
    TaskStatus_t* tasks = heap_caps_malloc(room * sizeof(TaskStatus_t), MALLOC_CAP_SPIRAM);
    if (!tasks) {
        printf("TASK: no memory for %u task records\n", (unsigned)room);
        return;
    }
    const UBaseType_t n = uxTaskGetSystemState(tasks, room, NULL);
    for (UBaseType_t i = 1; i < n; ++i) {
        const TaskStatus_t t = tasks[i];
        UBaseType_t j = i;
        for (; j > 0 && tasks[j - 1].usStackHighWaterMark > t.usStackHighWaterMark; --j) {
            tasks[j] = tasks[j - 1];
        }
        tasks[j] = t;
    }
    for (UBaseType_t i = 0; i < n; ++i) {
        unsigned size = 0;
        TaskSnapshot_t snap;
        if (vTaskGetSnapshot(tasks[i].xHandle, &snap) == pdTRUE && tasks[i].pxStackBase &&
            snap.pxEndOfStack > tasks[i].pxStackBase) {
            size = (unsigned)((const uint8_t*)snap.pxEndOfStack -
                              (const uint8_t*)tasks[i].pxStackBase) +
                   1u;
        }
        printf("TASK: %-16.16s min_free=%u size=%u prio=%u\n", tasks[i].pcTaskName,
               (unsigned)tasks[i].usStackHighWaterMark, size, (unsigned)tasks[i].uxCurrentPriority);
    }
    printf("TASK: %u tasks\n", (unsigned)n);
    heap_caps_free(tasks);
}

static size_t line_count(void) {
    return (s_dump_len + SNAP_LINE_BYTES - 1) / SNAP_LINE_BYTES;
}

void serial_snapshot_poll(void) {
#if HELIX_EXTRA_COMPONENT
    if (atomic_exchange(&s_help_requested, false)) {
        printf("%s\n", CONSOLE_HELP_LINE);
    }
#endif
    if (atomic_exchange(&s_stack_requested, false)) {
        // The high-water mark is the least free stack since boot, so it covers
        // every screen drawn so far, not just the one showing now.
        // The internal and PSRAM minimums are likewise the lowest since boot.
        lv_cache_t* img_cache = LV_GLOBAL_DEFAULT()->img_cache;
        printf("STACK: ui min_free=%u of %u; internal free=%u largest=%u min_free=%u; "
               "psram free=%u largest=%u min_free=%u; imgcache=%u of %u\n",
               (unsigned)uxTaskGetStackHighWaterMark(NULL), (unsigned)lvgl_glue_ui_stack_bytes(),
               (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
               (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
               (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
               (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
               (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM),
               (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM),
               img_cache ? (unsigned)lv_cache_get_size(img_cache, NULL) : 0u,
               img_cache ? (unsigned)lv_cache_get_max_size(img_cache, NULL) : 0u);
        print_task_stacks();
    }
    if (atomic_exchange(&s_notes_requested, false)) {
        app_boot_print_notifications();
    }
    const int pwm = atomic_exchange(&s_pwm_request, -1);
    if (pwm >= 0) {
        esp_err_t err = board_display_backlight_pwm((uint8_t)pwm);
        if (err != ESP_OK)
            ESP_LOGW(TAG, "pwm %d: %s", pwm, esp_err_to_name(err));
    }
    const int disp = atomic_exchange(&s_disp_request, -1);
    if (disp >= 0) {
        esp_err_t err = board_display_backlight_enable(disp != 0);
        if (err != ESP_OK)
            ESP_LOGW(TAG, "disp %d: %s", disp, esp_err_to_name(err));
    }
    const int resend = atomic_exchange(&s_resend_line, -1);
    if (resend >= 0 && (size_t)resend < line_count()) {
        print_line((size_t)resend);
    }
    if (!atomic_exchange(&s_requested, false)) {
        return;
    }
    // Rows are compressed straight from the frame the panel shows, so the only
    // large allocations are the compressor and the compressed output.
    uint32_t w = 0;
    uint32_t h = 0;
    size_t stride = 0;
    const uint8_t* frame = lvgl_glue_frame(&w, &h, &stride);
    tdefl_compressor* comp = heap_caps_malloc(sizeof(tdefl_compressor), MALLOC_CAP_SPIRAM);
    if (!comp) {
        printf("\n=====HELIX-SNAP-ERROR no memory for the compressor (%u bytes)\n",
               (unsigned)sizeof(tdefl_compressor));
        return;
    }
    s_dump_len = 0;
    tdefl_init(comp, put_buf, NULL, 128);
    tdefl_status status = TDEFL_STATUS_OKAY;
    for (uint32_t y = 0; y < h && status == TDEFL_STATUS_OKAY; ++y) {
        status = tdefl_compress_buffer(comp, frame + y * stride, w * 2,
                                       y + 1 == h ? TDEFL_FINISH : TDEFL_NO_FLUSH);
    }
    heap_caps_free(comp);
    if (status != TDEFL_STATUS_DONE) {
        s_dump_len = 0;
        printf("\n=====HELIX-SNAP-ERROR no memory for the compressed image\n");
        return;
    }

    // Streaming at 115200 baud takes seconds; yielding every line keeps this
    // CPU's idle task, and so the task watchdog, fed meanwhile.
    const size_t lines = line_count();
    printf("\n=====HELIX-SNAP %lu %lu RGB565 DEFLATE %u %08lx %u\n", (unsigned long)w,
           (unsigned long)h, (unsigned)s_dump_len, (unsigned long)mz_crc32(0, s_dump, s_dump_len),
           (unsigned)lines);
    for (size_t seq = 0; seq < lines; ++seq) {
        print_line(seq);
        vTaskDelay(1);
    }
    printf("=====HELIX-SNAP-END %u\n", (unsigned)s_dump_len);
    // The host repeats "snap" until a dump starts; those repeats are answered
    // by this dump, and another would replace the lines it may still resend.
    atomic_store(&s_requested, false);
}
