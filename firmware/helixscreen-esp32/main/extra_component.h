// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// An extra component: a component from outside this tree, built into the image when its folder
// is named in the HELIX_EXTRA_COMPONENT_DIRS cache variable (CMakeLists.txt). The build then
// defines HELIX_EXTRA_COMPONENT=1 for main and helixapp and links main to it, and the image
// calls the three functions below, which the component defines. Without the variable none of
// this is compiled: the image is byte for byte what it was.
//
// - helix_extra_start(): app_main, right after the UI thread is created. The component starts
//   its own thread here; it must not touch flash from a thread whose stack is in PSRAM.
// - helix_extra_ui_tick(): the UI thread, once per render-loop pass, after app_boot_tick(). The
//   place for anything that writes flash (NVS) or reads the app's settings.
// - helix_extra_console_line(): the console reader task (a small stack), for a typed line the
//   console's own grammar does not know (console_route_line), and for `help`. A line longer
//   than the reader holds (CONSOLE_LINE_MAX, 200 in such a build) never reaches it: it is
//   dropped whole. The component copies the line and returns.
//
// docs/devel/ESP32_WAVESHARE_7B.md, "An extra component: the Rosetta edge".

#ifdef __cplusplus
extern "C" {
#endif

#if HELIX_EXTRA_COMPONENT
void helix_extra_start(void);
void helix_extra_ui_tick(void);
void helix_extra_console_line(const char* line);
#endif

#ifdef __cplusplus
}
#endif
