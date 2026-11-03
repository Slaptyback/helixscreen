// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Serial console commands. "snap": the frame the panel shows comes back as raw-deflated
// RGB565, base64 on numbered, crc32-checked "SNAP:" lines between HELIX-SNAP
// markers. "snapline N": line N of the last snap again. "tap X Y": a touch
// at panel coordinates. "drag X1 Y1 X2 Y2 MS": a finger moved from one point to the
// other over MS milliseconds, logged as "[drag]" and "[perf]" lines (touch_input.h,
// lvgl_glue.h). "notes": every notification since boot as "NOTE:" lines.
// "stack": the UI thread's stack high-water mark, internal/PSRAM heap and the
// LVGL image cache's fill as one "STACK:" line, then each FreeRTOS task's
// stack high-water mark and size on "TASK:" lines. "pwm N" (0-100) and "disp 0|1": the
// backlight's raw PWM duty and enable line, for measuring a board whose dimming is not
// mapped yet (board_display_backlight_pwm/_enable); a board without them logs that.
// scripts/esp32_serial_snapshot.py drives snap and tap and writes a PNG.

#ifdef __cplusplus
extern "C" {
#endif

/// Start the console reader. Call once, after the console is up.
void serial_snapshot_start(void);

/// Take and stream a requested snapshot. Call from the LVGL thread only.
void serial_snapshot_poll(void);

#if HELIX_EXTRA_COMPONENT
/// An image with an extra component (extra_component.h): a typed line this console's grammar
/// does not know goes to `handler` on the reader task, and `help` to both (console_route_line).
/// A line longer than CONSOLE_LINE_MAX - 1 (200 in such a build, main/CMakeLists.txt) is
/// dropped whole, as every console line is. Set it before the reader starts.
void serial_snapshot_set_extra_handler(void (*handler)(const char* line));
#endif

#ifdef __cplusplus
}
#endif
