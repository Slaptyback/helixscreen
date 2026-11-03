// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rosetta_stop.h"
#include "translation_loader.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>

namespace helix::rosetta {

using nlohmann::json;

namespace {

const char* tr_or_english(Translate tr, const char* english) {
    return tr ? tr(english) : english;
}

// One %s filled in; the translated template keeps the placeholder.
std::string fill(Translate tr, const char* english, const std::string& arg) {
    const char* fmt = tr_or_english(tr, english);
    const int n = std::snprintf(nullptr, 0, fmt, arg.c_str());
    if (n < 0) {
        return fmt;
    }
    std::string out(static_cast<size_t>(n) + 1, '\0');
    std::snprintf(out.data(), out.size(), fmt, arg.c_str());
    out.resize(static_cast<size_t>(n));
    return out;
}

std::string str_field(const json& obj, const char* key) {
    if (!obj.is_object()) {
        return {};
    }
    const auto it = obj.find(key);
    return (it != obj.end() && it->is_string()) ? it->get<std::string>() : std::string{};
}

std::string join_names(const std::vector<std::string>& names) {
    std::string out;
    for (const auto& n : names) {
        out += out.empty() ? n : ", " + n;
    }
    return out;
}

const json* units_of(const json& stop) {
    if (!stop.is_object()) {
        return nullptr;
    }
    const auto it = stop.find("units");
    return (it != stop.end() && it->is_object()) ? &*it : nullptr;
}

// The unit stops by name: the record's per-unit words, each overridden by the unit's own
// pushed stop (words.lua unit_states).
std::map<std::string, std::string> unit_states(const std::vector<UnitStop>& units,
                                               const json& stop) {
    std::map<std::string, std::string> out;
    if (const json* recorded = units_of(stop)) {
        for (auto it = recorded->begin(); it != recorded->end(); ++it) {
            out[it.key()] = it->is_string() ? it->get<std::string>() : std::string{};
        }
    }
    for (const auto& u : units) {
        const std::string state = str_field(u.stop, "state");
        if (u.stop.is_object() && !state.empty()) {
            out[u.name] = state;
        }
    }
    return out;
}

std::vector<std::string> names_with(const std::map<std::string, std::string>& states,
                                    const char* want) {
    std::vector<std::string> names;
    for (const auto& [name, state] : states) {
        if (state == want) {
            names.push_back(name);
        }
    }
    return names; // std::map keeps them in name order
}

// Whether the record's "failed" still stands (words.lua record_failed): a unit's own
// "cleared" or "stopped" wins over it, and a unit with no stop of its own keeps it.
bool record_failed(const json& stop, const std::vector<UnitStop>& units) {
    if (str_field(stop, "state") != "failed") {
        return false;
    }
    std::map<std::string, std::string> own;
    std::set<std::string> pushed;
    for (const auto& u : units) {
        pushed.insert(u.name);
        const std::string state = str_field(u.stop, "state");
        if (u.stop.is_object() && !state.empty()) {
            own[u.name] = state;
        }
    }
    std::map<std::string, std::string> recorded;
    if (const json* r = units_of(stop)) {
        for (auto it = r->begin(); it != r->end(); ++it) {
            recorded[it.key()] = it->is_string() ? it->get<std::string>() : std::string{};
        }
    }
    std::vector<std::string> candidates;
    for (const auto& [name, state] : recorded) {
        candidates.push_back(name);
    }
    if (candidates.empty()) {
        candidates.assign(pushed.begin(), pushed.end());
    }
    if (candidates.empty()) {
        return true;
    }
    for (const auto& name : candidates) {
        const auto o = own.find(name);
        if (o != own.end()) {
            if (o->second == "failed") {
                return true;
            }
            continue;
        }
        const auto r = recorded.find(name);
        if (pushed.count(name) > 0 || (r != recorded.end() && r->second == "failed")) {
            return true;
        }
    }
    return false;
}

StopLine make(std::string text, const char* rule, bool alert) {
    return {std::move(text), rule, alert};
}

} // namespace

std::optional<bool> relay_known(const json& printer_plugin, const char* command) {
    if (!printer_plugin.is_object()) {
        return std::nullopt;
    }
    const auto it = printer_plugin.find("relays");
    if (it == printer_plugin.end() || !it->is_array()) {
        return std::nullopt;
    }
    for (const auto& name : *it) {
        if (name.is_string() && name.get<std::string>() == command) {
            return true;
        }
    }
    return false;
}

StopLine state_line(const StopEnv& env, Translate tr) {
    // STOP is G-code, and G-code needs Klipper.
    if ((env.connected.has_value() && !*env.connected) ||
        (env.klippy.has_value() && *env.klippy != "ready")) {
        return make(tr_or_english(tr, TR_NOOP("Printer link down: STOP cannot reach Rosetta")),
                    "link", true);
    }
    // Without the relay a press would look sent and stop nothing.
    if (!env.stop_relay) {
        return make(
            tr_or_english(
                tr,
                TR_NOOP("STOP cannot reach Rosetta from this printer: use STOP on Rosetta's page")),
            "no_relay", true);
    }
    if (env.press && !env.press->ok) {
        const std::string err = env.press->err.empty()
                                    ? tr_or_english(tr, TR_NOOP("the printer refused it"))
                                    : env.press->err;
        return make(fill(tr, TR_NOOP("STOP not sent: %s"), err), "press_failed", true);
    }

    const auto states = unit_states(env.units, env.stop);
    const auto failed = names_with(states, "failed");
    if (!failed.empty() || record_failed(env.stop, env.units)) {
        if (failed.empty()) {
            return make(
                tr_or_english(tr, TR_NOOP("STOP failed: a unit takes no moves; printer held")),
                "failed", true);
        }
        return make(
            fill(tr, TR_NOOP("STOP failed: %s takes no moves; printer held"), join_names(failed)),
            "failed", true);
    }
    const std::string record_state = str_field(env.stop, "state");
    const auto stopping = names_with(states, "stopping");
    if (!stopping.empty() || record_state == "stopping") {
        if (stopping.empty()) {
            return make(tr_or_english(tr, TR_NOOP("Stopping…")), "stopping", false);
        }
        return make(fill(tr, TR_NOOP("Stopping %s…"), join_names(stopping)), "stopping", false);
    }
    if (record_state == "sent") {
        return make(tr_or_english(tr, TR_NOOP("STOP sent: waiting for Rosetta")), "sent", false);
    }
    if (record_state == "unanswered") {
        return make(tr_or_english(tr, TR_NOOP("Rosetta did not answer the STOP: printer held")),
                    "unanswered", true);
    }
    // Rosetta away, after the STOP's own states: those are the sharper facts.
    if (str_field(env.rosetta, "state") == "lost") {
        if (!str_field(env.rosetta, "held").empty()) {
            return make(tr_or_english(tr, TR_NOOP("Rosetta link down: printer held")),
                        "rosetta_held", true);
        }
        return make(tr_or_english(tr, TR_NOOP("Rosetta link down, nothing moving: not held")),
                    "rosetta_down", false);
    }
    if (env.press && env.press->ok && env.stop.is_null()) {
        return make(tr_or_english(tr, TR_NOOP("STOP sent to the printer plugin")), "press_sent",
                    false);
    }
    if (env.recent_stopped) {
        return make(tr_or_english(tr, TR_NOOP("Stopped")), "stopped", false);
    }
    if (!env.plugin) {
        return make(tr_or_english(tr, TR_NOOP("Rosetta's printer plugin is not reporting")),
                    "no_plugin", false);
    }
    if (env.stop.is_null()) {
        return make(tr_or_english(tr, TR_NOOP("No stop reported")), "quiet_unknown", false);
    }
    return make(tr_or_english(tr, TR_NOOP("No stop active")), "quiet", false);
}

} // namespace helix::rosetta
