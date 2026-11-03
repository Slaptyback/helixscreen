// SPDX-License-Identifier: GPL-3.0-or-later
//
// HelixScreen ESP32 target — entry point.
// Boot order: storage mount → UI pthread (created FIRST) → network task. The UI
// pthread's thread body brings up the panel + LVGL + the real shell; creating
// the pthread before the net task keeps the boot's two internal-DRAM allocation
// gates (40KB UI stack, then the 32KB RGB bounce DMA in board_display_init)
// ahead of WiFi. Fitting both also required moving the app core's large statics
// to PSRAM (see lvgl_glue.c / sdkconfig.defaults) — ordering alone wasn't
// enough; the internal-DRAM demand simply exceeded the free budget.

#include "app_boot.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "lvgl_glue.h"
#include "sdkconfig.h"
#include "storage_mount.h"

#if HELIX_EXTRA_COMPONENT
#include "extra_component.h"
#include "serial_snapshot.h"

// The UI thread's pass: HelixScreen's own, then the extra component's (extra_component.h).
static void ui_tick_with_extra(void) {
    app_boot_tick();
    helix_extra_ui_tick();
}
#endif

#if CONFIG_HELIX_NET_HIL
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Defined in net_hil.cpp (Plan 3 Task 10). Test-only network HIL scenario,
// disabled by default — see main/Kconfig.projbuild.
extern void net_hil_start(void);

static void net_hil_task(void* arg) {
    (void)arg;
    net_hil_start();
    vTaskDelete(NULL);
}
#endif

static const char* TAG = "helixscreen";

// Defined in the helixnet component. Referenced (never called) so the linker
// keeps the EspMoonrakerClient in the image; the real transport is wired into
// MoonrakerManager's ESP arm from the app core (app_boot.cpp).
extern void helixnet_link_probe(void);
static void (*volatile s_helixnet_keep)(void) = helixnet_link_probe;

void app_main(void) {
    (void)s_helixnet_keep;
    const esp_partition_t* running = esp_ota_get_running_partition();
    ESP_LOGI(TAG, "helixscreen-esp32 booting from partition '%s' @ 0x%08" PRIx32, running->label,
             running->address);

    // Assets (/assets, read-only frogfs) and config (/config, writable
    // LittleFS) must be mounted before the UI reads them. Fatal-ish: the shell
    // boots off /assets, so a failure here is loud rather than a silent missing
    // file later.
    esp_err_t storage_err = storage_mount();
    if (storage_err != ESP_OK) {
        ESP_LOGE(TAG, "storage_mount failed: %s (asset/config storage unavailable)",
                 esp_err_to_name(storage_err));
    }

    // Create the UI pthread FIRST — its thread body brings up the panel + LVGL +
    // the real shell. This precedes the network task spawn below so the boot's
    // internal-DRAM allocations (pthread stack, then the RGB bounce DMA) run
    // before WiFi (see lvgl_glue.h).
#if HELIX_EXTRA_COMPONENT
    // An extra component (extra_component.h): the console's unknown lines go to it, its UI-thread
    // work runs after HelixScreen's, and its own thread starts after the UI thread, so the boot's
    // internal-DRAM gates are claimed first.
    serial_snapshot_set_extra_handler(helix_extra_console_line);
    lvgl_glue_start(app_boot_ui, ui_tick_with_extra);
    helix_extra_start();
#else
    lvgl_glue_start(app_boot_ui, app_boot_tick);
#endif

#if CONFIG_HELIX_NET_HIL
    // Network bring-up runs in its own task: the UI must come up
    // unconditionally, never behind WiFi — association without DHCP (weak RSSI,
    // dead AP, wrong creds) otherwise leaves the device on a black screen
    // indefinitely.
    xTaskCreate(net_hil_task, "net_hil_start", 8192, NULL, 5, NULL);
#endif
}
