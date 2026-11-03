// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_rosetta_stop.cpp
 * @brief Rosetta's STOP from the screen: the line it sends, its relay gate and the state line.
 *
 * The state line's cases are the Rosetta Lua plugin's (mmuhub tests/lua/test_words.lua,
 * "state line: ..."), whose words.state_line this ports; its dryer rule is not ported.
 */

#include "rosetta_stop.h"

#include <initializer_list>
#include <string>

#include "../catch_amalgamated.hpp"

using nlohmann::json;
namespace rosetta = helix::rosetta;

namespace {

// The Lua tests' quiet environment: linked, Klipper ready, the printer plugin reporting with
// its STOP relay, and its last stop over.
rosetta::StopEnv quiet() {
    rosetta::StopEnv env;
    env.connected = true;
    env.klippy = "ready";
    env.plugin = true;
    env.stop_relay = true;
    env.stop = json{{"state", "stopped"}, {"units", json::object()}};
    return env;
}

rosetta::UnitStop unit(const char* name, json stop) {
    return {name, std::move(stop)};
}

json st(const char* state) {
    return json{{"state", state}};
}

std::string rule(const rosetta::StopEnv& env) {
    return rosetta::state_line(env).rule;
}

std::string text(const rosetta::StopEnv& env) {
    return rosetta::state_line(env).text;
}

json lost(const char* held = nullptr) {
    return json{{"state", "lost"}, {"held", held ? held : ""}};
}

} // namespace

TEST_CASE("Rosetta STOP: the line sent, and the relay it needs", "[rosetta_stop]") {
    CHECK(std::string(rosetta::kStopLine) == "MMUHUB_STOP SOURCE=screen");

    CHECK_FALSE(rosetta::relay_known(json(), "MMUHUB_STOP").has_value());
    CHECK_FALSE(rosetta::relay_known(json{{"stop", json::object()}}, "MMUHUB_STOP").has_value());
    CHECK(rosetta::relay_known(json{{"relays", json::array({"MMUHUB_STOP", "X"})}},
                               "MMUHUB_STOP") == true);
    CHECK(rosetta::relay_known(json{{"relays", json::array({"X"})}}, "MMUHUB_STOP") == false);
    CHECK(rosetta::relay_known(json{{"relays", json::array()}}, "MMUHUB_STOP") == false);
}

TEST_CASE("Rosetta STOP state line: the link down beats everything", "[rosetta_stop]") {
    auto env = quiet();
    env.connected = false;
    env.stop = st("failed");
    CHECK(rule(env) == "link");
    CHECK(text(env) == "Printer link down: STOP cannot reach Rosetta");

    env = quiet();
    env.klippy = "shutdown";
    env.press = rosetta::StopPress{false, "x"};
    CHECK(rule(env) == "link");

    env = quiet();
    env.connected = false;
    env.klippy.reset();
    CHECK(rule(env) == "link");
}

TEST_CASE("Rosetta STOP state line: no relay is red and standing", "[rosetta_stop]") {
    for (bool listed : {false}) {
        auto env = quiet();
        env.stop_relay = listed;
        env.press = rosetta::StopPress{true, ""};
        const auto line = rosetta::state_line(env);
        CHECK(line.rule == "no_relay");
        CHECK(line.alert);
        CHECK(line.text ==
              "STOP cannot reach Rosetta from this printer: use STOP on Rosetta's page");
    }
    auto env = quiet();
    env.stop_relay = false;
    env.stop = st("sent");
    CHECK(rule(env) == "no_relay");
    env.connected = false;
    CHECK(rule(env) == "link");
    CHECK(rule(quiet()) == "quiet");
}

TEST_CASE("Rosetta STOP state line: unknown link facts are not down", "[rosetta_stop]") {
    auto env = quiet();
    env.connected.reset();
    env.klippy.reset();
    env.stop = json();
    CHECK(rule(env) == "quiet_unknown");
}

TEST_CASE("Rosetta STOP state line: a refused press comes before the stop's states",
          "[rosetta_stop]") {
    auto env = quiet();
    env.press = rosetta::StopPress{false, "Unknown command"};
    env.stop = st("sent");
    const auto line = rosetta::state_line(env);
    CHECK(line.rule == "press_failed");
    CHECK(line.text == "STOP not sent: Unknown command");
    CHECK(line.alert);
}

TEST_CASE("Rosetta STOP state line: a failed stop names its units", "[rosetta_stop]") {
    auto env = quiet();
    env.units = {unit("BMCU_1", st("failed"))};
    CHECK(rule(env) == "failed");
    CHECK(text(env) == "STOP failed: BMCU_1 takes no moves; printer held");

    env = quiet();
    env.stop = json{{"state", "failed"}, {"units", json::object()}};
    CHECK(rule(env) == "failed");
}

TEST_CASE("Rosetta STOP state line: a unit's own cleared or stopped beats the record's failed",
          "[rosetta_stop]") {
    const json record = {{"state", "failed"},
                         {"units", {{"BMCU_1", "failed"}, {"ACE_1", "stopped"}}}};
    auto own = [](json bmcu, json ace) {
        return std::vector<rosetta::UnitStop>{unit("BMCU_1", std::move(bmcu)),
                                              unit("ACE_1", std::move(ace))};
    };
    auto with_units = [&](const json& stop, std::vector<rosetta::UnitStop> units) {
        auto env = quiet();
        env.stop = stop;
        env.units = std::move(units);
        return env;
    };

    for (const char* state : {"cleared", "stopped"}) {
        INFO(state);
        const auto env = with_units(record, own(st(state), st("stopped")));
        CHECK(rule(env) == "quiet");
        CHECK(text(env) == "No stop active");
    }
    CHECK(text(with_units(record, own(st("failed"), st("stopped")))) ==
          "STOP failed: BMCU_1 takes no moves; printer held");
    CHECK(text(with_units(record, own(st("cleared"), st("failed")))) ==
          "STOP failed: ACE_1 takes no moves; printer held");
    CHECK(rule(with_units(record, own(json(), st("stopped")))) == "failed");
    CHECK(rule(with_units(record, {})) == "failed");
    CHECK(rule(with_units(record, own(st("cleared"), json()))) == "failed");
    CHECK(rule(with_units(record, {unit("BMCU_1", st("cleared"))})) == "quiet");
    CHECK(rule(with_units(record, {unit("ACE_1", st("stopped"))})) == "failed");

    const json bare = {{"state", "failed"}, {"units", json::object()}};
    CHECK(rule(with_units(bare, own(st("cleared"), st("stopped")))) == "quiet");
    CHECK(rule(with_units(bare, own(st("cleared"), json()))) == "failed");
    CHECK(rule(with_units(record, own(st("stopping"), st("stopped")))) == "stopping");
}

TEST_CASE("Rosetta STOP state line: failed before stopping before sent before unanswered",
          "[rosetta_stop]") {
    auto env = quiet();
    env.units = {unit("A", st("failed")), unit("B", st("stopping"))};
    CHECK(rule(env) == "failed");

    env = quiet();
    env.units = {unit("B", st("stopping"))};
    CHECK(text(env) == "Stopping B…");

    env = quiet();
    env.stop = json{{"state", "stopping"}, {"units", {{"C", "stopping"}}}};
    CHECK(rule(env) == "stopping");
    CHECK(text(env) == "Stopping C…");

    env = quiet();
    env.stop = st("sent");
    CHECK(text(env) == "STOP sent: waiting for Rosetta");
    CHECK_FALSE(rosetta::state_line(env).alert);

    env.stop = st("unanswered");
    CHECK(text(env) == "Rosetta did not answer the STOP: printer held");
    CHECK(rosetta::state_line(env).alert);
}

TEST_CASE("Rosetta STOP state line: Rosetta lost says held or not held", "[rosetta_stop]") {
    auto env = quiet();
    env.rosetta = lost("print paused");
    CHECK(rule(env) == "rosetta_held");
    CHECK(text(env) == "Rosetta link down: printer held");
    CHECK(rosetta::state_line(env).alert);

    env.rosetta = lost();
    CHECK(rule(env) == "rosetta_down");
    CHECK(text(env) == "Rosetta link down, nothing moving: not held");
    CHECK_FALSE(rosetta::state_line(env).alert);

    env.rosetta = json{{"state", "lost"}};
    CHECK(rule(env) == "rosetta_down");
    for (const char* state : {"linked", "unknown"}) {
        env.rosetta = json{{"state", state}, {"held", "print paused"}};
        CHECK(rule(env) == "quiet");
    }
    env.rosetta = json();
    CHECK(rule(env) == "quiet");
}

TEST_CASE("Rosetta STOP state line: the STOP's own states come before Rosetta lost",
          "[rosetta_stop]") {
    auto env = quiet();
    env.rosetta = lost("print paused");
    env.stop = st("unanswered");
    CHECK(rule(env) == "unanswered");

    env = quiet();
    env.rosetta = lost("print paused");
    env.stop = json();
    env.press = rosetta::StopPress{true, ""};
    CHECK(rule(env) == "rosetta_held");

    env = quiet();
    env.rosetta = lost();
    env.recent_stopped = true;
    CHECK(rule(env) == "rosetta_down");
}

TEST_CASE("Rosetta STOP state line: a press that went out, then Stopped, then quiet",
          "[rosetta_stop]") {
    auto env = quiet();
    env.press = rosetta::StopPress{true, ""};
    env.stop = json();
    CHECK(text(env) == "STOP sent to the printer plugin");

    env.stop = json{{"state", "stopped"}, {"units", json::object()}};
    CHECK(rule(env) == "quiet");

    env = quiet();
    env.recent_stopped = true;
    CHECK(text(env) == "Stopped");
    CHECK(text(quiet()) == "No stop active");
}

TEST_CASE("Rosetta STOP state line: without a stop object it does not say no stop active",
          "[rosetta_stop]") {
    auto env = quiet();
    env.stop = json();
    CHECK(text(env) == "No stop reported");
    env.plugin = false;
    CHECK(text(env) == "Rosetta's printer plugin is not reporting");
}
