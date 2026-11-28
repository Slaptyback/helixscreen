// Copyright (C) 2025-2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_afc_multi_tool_batch.cpp
 * @brief AFC with several extruders: the heads it reports, and loading or
 *        unloading several of them as one run, one lane at a time.
 *
 * Driven from a Snapmaker U1 capture: four extruders e0..e3, two of them fed
 * by several lanes, two standalone. lane1 is in e0, lane10 in e3, and the
 * standalone lanes e1 and e2 are in their own heads.
 */

#include "ui_update_queue.h"

#include "ams_backend_afc.h"
#include "ams_types.h"
#include "moonraker_error.h"
#include "test_helpers/afc_test_access.h"

#include <chrono>
#include <fstream>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "../catch_amalgamated.hpp"

using namespace helix;

namespace {

nlohmann::json load_u1_capture() {
    std::string src = __FILE__;
    const auto pos = src.rfind("/tests/unit/");
    const std::string path =
        (pos != std::string::npos ? src.substr(0, pos) + "/tests/fixtures/" : "tests/fixtures/") +
        "afc_u1_shared_extruders.json";
    std::ifstream f(path);
    INFO("fixture missing or unreadable: " << path);
    REQUIRE(f.is_open());
    nlohmann::json j;
    f >> j;
    return j["status"];
}

} // namespace

namespace helix {

class AfcBatchHelper : public AmsBackendAfc {
  public:
    explicit AfcBatchHelper(bool with_configfile = true) : AmsBackendAfc(nullptr, nullptr) {
        const nlohmann::json status = load_u1_capture();
        if (with_configfile) {
            std::lock_guard<std::mutex> lock(mutex_);
            AfcTestAccess::extruder_klipper_names(*this) = {
                {"e0", "extruder"}, {"e1", "extruder1"}, {"e2", "extruder2"}, {"e3", "extruder3"}};
            AfcTestAccess::configfile_answered(*this) = true;
        }
        std::vector<std::string> lanes;
        std::vector<std::string> hubs;
        for (const auto& lane : status["AFC"]["lanes"]) {
            lanes.push_back(lane.get<std::string>());
        }
        for (const auto& hub : status["AFC"]["hubs"]) {
            hubs.push_back(hub.get<std::string>());
        }
        set_discovered_lanes(lanes, hubs);
        // The first frame creates the slots; per-lane data lands on the next.
        for (int i = 0; i < 3; ++i) {
            feed(status);
        }
    }

    ~AfcBatchHelper() override {
        // Lane parsing and the error leg queue work for the main thread.
        helix::ui::UpdateQueue::instance().drain();
    }

    void feed(const nlohmann::json& status) {
        nlohmann::json notification;
        notification["params"] = nlohmann::json::array({status, 0.0});
        handle_status_update(notification);
    }

    /// One lane's delta, under the object name the capture publishes it as.
    void feed_lane(const std::string& lane, const nlohmann::json& fields) {
        const std::string prefix = (lane == "lane1" || lane == "lane2" || lane == "lane3" ||
                                    lane == "lane4" || lane == "lane9" || lane == "lane10")
                                       ? "AFC_stepper "
                                       : "AFC_lane ";
        feed({{prefix + lane, fields}});
    }

    int slot(const std::string& lane) {
        return AfcTestAccess::slots(*this).index_of(lane);
    }

    using AmsBackendAfc::do_filament_batch;

    // --- capture -----------------------------------------------------------
    std::vector<std::string> gcodes;
    std::function<void()> ack;
    std::function<void(const MoonrakerError&)> fail;

    AmsError execute_gcode(const std::string& gcode) override {
        gcodes.push_back(gcode);
        return AmsErrorHelper::success();
    }
    AmsError execute_gcode(const std::string& gcode, std::function<void()> on_complete) override {
        gcodes.push_back(gcode);
        ack = std::move(on_complete);
        return AmsErrorHelper::success();
    }
    AmsError execute_gcode(const std::string& gcode, std::function<void()> on_complete,
                           std::function<void(const MoonrakerError&)> on_error,
                           bool /*silent*/ = true) override {
        gcodes.push_back(gcode);
        ack = std::move(on_complete);
        fail = std::move(on_error);
        return AmsErrorHelper::success();
    }

  protected:
    [[nodiscard]] bool toolhead_homed() const override {
        return true;
    }
};

} // namespace helix

TEST_CASE("AFC heads: one per extruder the lanes name", "[ams][afc][multi_tool]") {
    AfcBatchHelper afc;

    REQUIRE(afc.slot("lane2") >= 0);
    CHECK(afc.filament_head_count() == 4);
    CHECK(afc.max_heads_per_filament_op() == 4);
    CHECK(afc.load_names_head_source());

    CHECK(afc.head_for_slot(afc.slot("lane2")) == 0);
    CHECK(afc.head_for_slot(afc.slot("lane14")) == 0);
    CHECK(afc.head_for_slot(afc.slot("e1")) == 1);
    CHECK(afc.head_for_slot(afc.slot("e2")) == 2);
    CHECK(afc.head_for_slot(afc.slot("lane5")) == 3);
    CHECK(afc.head_for_slot(-1) == std::nullopt);
    CHECK(afc.head_for_slot(999) == std::nullopt);

    // lane1 is in e0, lane10 in e3, e1 and e2 hold their own.
    for (int head = 0; head < 4; ++head) {
        INFO("head " << head);
        CHECK(afc.head_has_filament(head) == true);
    }
    afc.feed_lane("lane10", {{"tool_loaded", false}});
    CHECK(afc.head_has_filament(3) == false);
    CHECK(afc.head_has_filament(0) == true);
}

TEST_CASE("AFC heads: unresolved extruder names keep the one-head answers",
          "[ams][afc][multi_tool]") {
    // Section names e0..e3 are not Klipper extruder names; until configfile
    // maps them there is no tool number to call a head.
    AfcBatchHelper afc(/*with_configfile=*/false);
    CHECK(afc.filament_head_count() == 1);
    CHECK(afc.max_heads_per_filament_op() == 1);
    CHECK_FALSE(afc.load_names_head_source());
    CHECK(afc.head_for_slot(afc.slot("lane5")) == 0);
}

TEST_CASE("AFC multi-tool load: lanes run one at a time, each confirmed before the next",
          "[ams][afc][multi_tool]") {
    AfcBatchHelper afc;
    afc.feed_lane("lane5", {{"prep", true}, {"load", true}});

    REQUIRE(afc.do_filament_batch({afc.slot("lane2"), afc.slot("lane5")}, /*load=*/true));
    REQUIRE(afc.gcodes == std::vector<std::string>{"CHANGE_TOOL LANE=lane2"});
    REQUIRE(AfcTestAccess::batch_active(afc));

    // Lane state arriving before the gcode finishes sends nothing.
    afc.feed_lane("lane1", {{"tool_loaded", false}});
    CHECK(afc.gcodes.size() == 1);

    // The ack alone is not proof: lane2 does not read loaded yet.
    REQUIRE(afc.ack);
    afc.ack();
    CHECK(afc.gcodes.size() == 1);

    afc.feed_lane("lane2", {{"tool_loaded", true}});
    REQUIRE(afc.gcodes ==
            std::vector<std::string>{"CHANGE_TOOL LANE=lane2", "CHANGE_TOOL LANE=lane5"});
    CHECK(AfcTestAccess::batch_active(afc));

    // State already in when the ack lands: the run ends on the ack.
    afc.feed_lane("lane10", {{"tool_loaded", false}});
    afc.feed_lane("lane5", {{"tool_loaded", true}});
    afc.ack();
    CHECK(afc.gcodes.size() == 2);
    CHECK_FALSE(AfcTestAccess::batch_active(afc));
}

TEST_CASE("AFC multi-tool load: a lane that never loads stops the run", "[ams][afc][multi_tool]") {
    AfcBatchHelper afc;
    afc.feed_lane("lane5", {{"prep", true}, {"load", true}});
    AfcTestAccess::batch_confirm_wait(afc) = std::chrono::milliseconds(0);

    REQUIRE(afc.do_filament_batch({afc.slot("lane2"), afc.slot("lane5")}, /*load=*/true));
    REQUIRE(afc.ack);
    afc.ack();

    CHECK(afc.gcodes == std::vector<std::string>{"CHANGE_TOOL LANE=lane2"});
    CHECK_FALSE(AfcTestAccess::batch_active(afc));

    // A late frame restarts nothing.
    afc.feed_lane("lane2", {{"tool_loaded", true}});
    CHECK(afc.gcodes.size() == 1);
}

TEST_CASE("AFC multi-tool load: a step still inside its confirm window waits",
          "[ams][afc][multi_tool]") {
    AfcBatchHelper afc;
    afc.feed_lane("lane5", {{"prep", true}, {"load", true}});
    AfcTestAccess::batch_confirm_wait(afc) = std::chrono::hours(1);

    REQUIRE(afc.do_filament_batch({afc.slot("lane2"), afc.slot("lane5")}, /*load=*/true));
    afc.ack();
    afc.feed_lane("lane3", {{"prep", true}}); // a frame that says nothing about lane2
    CHECK(afc.gcodes.size() == 1);
    CHECK(AfcTestAccess::batch_active(afc));
}

TEST_CASE("AFC multi-tool load: a gcode failure stops the run", "[ams][afc][multi_tool]") {
    AfcBatchHelper afc;
    afc.feed_lane("lane5", {{"prep", true}, {"load", true}});

    REQUIRE(afc.do_filament_batch({afc.slot("lane2"), afc.slot("lane5")}, /*load=*/true));
    REQUIRE(afc.fail);
    MoonrakerError err;
    err.type = MoonrakerErrorType::UNKNOWN;
    err.message = "Extruder not hot enough";
    afc.fail(err);
    helix::ui::UpdateQueue::instance().drain(); // the error leg hops to the main thread

    CHECK(afc.gcodes.size() == 1);
    CHECK_FALSE(AfcTestAccess::batch_active(afc));
    CHECK(afc.get_system_info().action == AmsAction::IDLE);
}

TEST_CASE("AFC multi-tool unload: each loaded lane leaves its head in turn",
          "[ams][afc][multi_tool]") {
    AfcBatchHelper afc;

    REQUIRE(afc.do_filament_batch({afc.slot("lane1"), afc.slot("lane10")}, /*load=*/false));
    REQUIRE(afc.gcodes == std::vector<std::string>{"TOOL_UNLOAD LANE=lane1"});

    afc.ack();
    CHECK(afc.gcodes.size() == 1); // lane1 still reads loaded

    afc.feed_lane("lane1", {{"tool_loaded", false}});
    REQUIRE(afc.gcodes ==
            std::vector<std::string>{"TOOL_UNLOAD LANE=lane1", "TOOL_UNLOAD LANE=lane10"});

    afc.feed_lane("lane10", {{"tool_loaded", false}});
    afc.ack();
    CHECK_FALSE(AfcTestAccess::batch_active(afc));
    CHECK(afc.gcodes.size() == 2);
}

TEST_CASE("AFC multi-tool run: two lanes of one head are refused before anything is sent",
          "[ams][afc][multi_tool]") {
    AfcBatchHelper afc;
    CHECK_FALSE(afc.do_filament_batch({afc.slot("lane2"), afc.slot("lane3")}, /*load=*/true));
    CHECK_FALSE(afc.do_filament_batch({}, /*load=*/true));
    CHECK(afc.gcodes.empty());
    CHECK_FALSE(AfcTestAccess::batch_active(afc));
}
