// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rosetta_stop.h"

#include "ui_timer_guard.h"
#include "ui_update_queue.h"

#include "app_globals.h"
#include "helix-xml/src/xml/lv_xml.h"
#include "i_moonraker_api.h"
#include "lvgl/src/others/translation/lv_translation.h"
#include "printer_discovery.h"
#include "printer_state.h"
#include "static_subject_registry.h"
#include "subject_managed_panel.h"

#include <spdlog/spdlog.h>

#include <map>

namespace helix::rosetta {

using nlohmann::json;

namespace {

// A press's line and a confirmed "Stopped" each stand this long (words.lua: the plugin's
// own 30 s).
constexpr uint32_t kFadeMs = 30000;
constexpr uint32_t kRefreshMs = 1000;

SubjectManager s_subjects;
bool s_subjects_initialized = false;
lv_subject_t s_absent;
lv_subject_t s_line;
lv_subject_t s_alert;
char s_line_buf[256];
helix::ui::LvglTimerGuard s_timer;

helix::IMoonrakerAPI* s_api = nullptr;
json s_plugin;                       // mmuhub_printer, deltas merged field by field
std::map<std::string, json> s_units; // unit name -> its pushed stop
bool s_plugin_seen = false;
std::optional<StopPress> s_press;
uint32_t s_press_ms = 0;
std::string s_record_state; // the stop record's state last seen; empty before the first
bool s_record_seen = false;
uint32_t s_stopped_ms = 0; // when a stop was confirmed while watching; 0 when none

const char* translate(const char* english) {
    return lv_tr(english);
}

StopEnv current_env() {
    StopEnv env;
    auto& net = get_printer_state().network_state();
    env.connected = lv_subject_get_int(net.get_printer_connection_state_subject()) == 2;
    env.klippy = lv_subject_get_int(net.get_klippy_state_subject()) == 0 ? "ready" : "not ready";
    const auto stop = s_plugin.is_object() ? s_plugin.find("stop") : s_plugin.end();
    env.stop = (s_plugin.is_object() && stop != s_plugin.end()) ? *stop : json();
    const auto link = s_plugin.is_object() ? s_plugin.find("rosetta") : s_plugin.end();
    env.rosetta = (s_plugin.is_object() && link != s_plugin.end()) ? *link : json();
    for (const auto& [name, unit_stop] : s_units) {
        env.units.push_back({name, unit_stop});
    }
    const uint32_t now = lv_tick_get();
    if (s_press && lv_tick_diff(now, s_press_ms) > kFadeMs) {
        s_press.reset();
    }
    env.press = s_press;
    env.recent_stopped = s_stopped_ms != 0 && lv_tick_diff(now, s_stopped_ms) <= kFadeMs;
    env.plugin = s_plugin_seen;
    env.stop_relay = relay_known(s_plugin, "MMUHUB_STOP") == true;
    return env;
}

void refresh() {
    if (!s_subjects_initialized) {
        return;
    }
    const StopLine line = state_line(current_env(), translate);
    if (line.text != lv_subject_get_string(&s_line)) {
        lv_subject_copy_string(&s_line, line.text.c_str());
    }
    if (lv_subject_get_int(&s_alert) != (line.alert ? 1 : 0)) {
        lv_subject_set_int(&s_alert, line.alert ? 1 : 0);
    }
    if (lv_subject_get_int(&s_absent) != (s_plugin_seen ? 0 : 1)) {
        lv_subject_set_int(&s_absent, s_plugin_seen ? 0 : 1);
    }
}

// The line reads the link and the clock as well as status frames, so it is refreshed
// each second once the printer plugin has been heard.
void ensure_timer() {
    if (!s_timer.get()) {
        s_timer.reset(lv_timer_create([](lv_timer_t*) { refresh(); }, kRefreshMs, nullptr));
    }
}

void forget() {
    s_plugin = json();
    s_units.clear();
    s_plugin_seen = false;
    s_press.reset();
    s_record_state.clear();
    s_record_seen = false;
    s_stopped_ms = 0;
    s_timer.reset();
}

// "Stopped" stands for a stop confirmed while watching, never for one already over when
// the screen first looked.
void note_record_state() {
    const auto it = s_plugin.find("stop");
    std::string state;
    if (it != s_plugin.end() && it->is_object()) {
        const auto st = it->find("state");
        if (st != it->end() && st->is_string()) {
            state = st->get<std::string>();
        }
    }
    if (s_record_seen && state == "stopped" && s_record_state != "stopped") {
        s_stopped_ms = lv_tick_get();
    }
    s_record_state = state;
    s_record_seen = true;
}

void on_stop_clicked(lv_event_t*) {
    press();
}

} // namespace

json required_status_objects(const helix::PrinterDiscovery& hw) {
    json objects = json::object();
    bool plugin = false;
    for (const auto& name : hw.printer_objects()) {
        if (name == kPrinterPluginObject) {
            plugin = true;
            objects[name] = json::array({"relays", "stop", "rosetta"});
        } else if (name.rfind(kUnitObjectPrefix, 0) == 0) {
            objects[name] = json::array({"stop"});
        }
    }
    return plugin ? objects : json::object();
}

void init_subjects() {
    if (s_subjects_initialized) {
        return;
    }
    UI_MANAGED_SUBJECT_INT(s_absent, 1, "rosetta_stop_absent", s_subjects);
    UI_MANAGED_SUBJECT_STRING(s_line, s_line_buf, "", "rosetta_stop_line", s_subjects);
    UI_MANAGED_SUBJECT_INT(s_alert, 0, "rosetta_stop_alert", s_subjects);
    lv_xml_register_event_cb(nullptr, "on_rosetta_stop", on_stop_clicked);
    s_subjects_initialized = true;

    StaticSubjectRegistry::instance().register_deinit("RosettaStop", []() {
        s_timer.reset();
        if (s_subjects_initialized && lv_is_initialized()) {
            s_subjects.deinit_all();
        }
        s_subjects_initialized = false;
    });
}

void attach(helix::IMoonrakerAPI* api) {
    s_api = api;
    if (!api) {
        forget();
        refresh();
    }
}

void on_status(const json& status) {
    if (!status.is_object()) {
        return;
    }
    bool touched = false;
    const auto plugin = status.find(kPrinterPluginObject);
    if (plugin != status.end() && plugin->is_object()) {
        if (!s_plugin.is_object()) {
            s_plugin = json::object();
        }
        for (auto it = plugin->begin(); it != plugin->end(); ++it) {
            s_plugin[it.key()] = it.value();
        }
        s_plugin_seen = true;
        note_record_state();
        touched = true;
    }
    for (auto it = status.begin(); it != status.end(); ++it) {
        if (it.key().rfind(kUnitObjectPrefix, 0) != 0 || !it->is_object()) {
            continue;
        }
        const auto stop = it->find("stop");
        if (stop != it->end()) {
            s_units[it.key().substr(std::char_traits<char>::length(kUnitObjectPrefix))] = *stop;
            touched = true;
        }
    }
    if (touched) {
        if (s_plugin_seen) {
            ensure_timer();
        }
        refresh();
    }
}

void press() {
    if (!s_api || relay_known(s_plugin, "MMUHUB_STOP") != true) {
        // Nothing can reach Rosetta: the state line already says why, in red.
        spdlog::warn("[RosettaStop] STOP not sent: {}",
                     s_api ? "the printer plugin lists no MMUHUB_STOP relay" : "no printer");
        refresh();
        return;
    }
    spdlog::info("[RosettaStop] STOP from the screen: {}", kStopLine);
    s_api->execute_gcode(
        kStopLine,
        []() {
            helix::ui::queue_update("RosettaStop::sent", []() {
                s_press = StopPress{true, ""};
                s_press_ms = lv_tick_get();
                refresh();
            });
        },
        [](const MoonrakerError& err) {
            const std::string why = err.user_message();
            helix::ui::queue_update("RosettaStop::refused", [why]() {
                s_press = StopPress{false, why};
                s_press_ms = lv_tick_get();
                refresh();
            });
        });
}

} // namespace helix::rosetta
