// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_rosetta_stop_live.cpp
 * @brief Rosetta's STOP on the screen: what it subscribes to, what a status frame shows
 *        and what a press sends.
 */

#include "../lvgl_ui_test_fixture.h"
#include "../test_helpers/update_queue_test_access.h"
#include "ams_backend.h"
#include "app_globals.h"
#include "connection_state.h"
#include "helix-xml/src/xml/lv_xml.h"
#include "moonraker_api_mock.h"
#include "moonraker_client_mock.h"
#include "printer_discovery.h"
#include "printer_state.h"
#include "rosetta_stop.h"

#include <algorithm>
#include <memory>
#include <string>

#include "../catch_amalgamated.hpp"

using nlohmann::json;
namespace rosetta = helix::rosetta;

namespace {

class RosettaStopFixture : public LVGLUITestFixture {
  public:
    RosettaStopFixture() {
        auto& net = get_printer_state().network_state();
        conn_ = net.get_printer_connection_state_subject();
        klippy_ = net.get_klippy_state_subject();
        saved_conn_ = lv_subject_get_int(conn_);
        saved_klippy_ = lv_subject_get_int(klippy_);
        lv_subject_set_int(conn_, static_cast<int>(ConnectionState::CONNECTED));
        lv_subject_set_int(klippy_, 0); // KlippyState::READY

        rosetta::init_subjects();
        client_.connect("ws://mock/websocket", []() {}, []() {});
        api_ = std::make_unique<MoonrakerAPIMock>(client_, state_);
        rosetta::attach(api_.get());
    }

    ~RosettaStopFixture() override {
        rosetta::attach(nullptr);
        drain();
        lv_subject_set_int(klippy_, saved_klippy_);
        lv_subject_set_int(conn_, saved_conn_);
    }

    static void drain() {
        helix::ui::UpdateQueueTestAccess::drain_all(helix::ui::UpdateQueue::instance());
    }

    static int absent() {
        return lv_subject_get_int(lv_xml_get_subject(nullptr, "rosetta_stop_absent"));
    }

    static int alert() {
        return lv_subject_get_int(lv_xml_get_subject(nullptr, "rosetta_stop_alert"));
    }

    static std::string line() {
        return lv_subject_get_string(lv_xml_get_subject(nullptr, "rosetta_stop_line"));
    }

    bool sent(const char* needle) const {
        const auto& history = client_.gcode_script_history();
        return std::any_of(history.begin(), history.end(), [needle](const std::string& g) {
            return g.find(needle) != std::string::npos;
        });
    }

    MoonrakerClientMock client_{MoonrakerClientMock::PrinterType::VORON_24};
    helix::PrinterState state_;
    std::unique_ptr<MoonrakerAPIMock> api_;
    lv_subject_t* conn_ = nullptr;
    lv_subject_t* klippy_ = nullptr;
    int saved_conn_ = 0;
    int saved_klippy_ = 0;
};

json plugin_frame(json relays, json stop) {
    return json{{"mmuhub_printer", {{"relays", std::move(relays)}, {"stop", std::move(stop)}}}};
}

} // namespace

TEST_CASE("Rosetta STOP subscribes to the printer plugin and each unit's stop", "[rosetta_stop]") {
    helix::PrinterDiscovery hw;
    hw.set_printer_objects({"AFC", "AFC_rosetta BMCU_1", "AFC_lane lane1", "mmuhub_printer"});
    const json objects = rosetta::required_status_objects(hw);
    REQUIRE(objects.contains("mmuhub_printer"));
    CHECK(objects["mmuhub_printer"] == json::array({"relays", "stop", "rosetta"}));
    CHECK(objects["AFC_rosetta BMCU_1"] == json::array({"stop"}));
    CHECK_FALSE(objects.contains("AFC"));
    CHECK_FALSE(objects.contains("AFC_lane lane1"));

    hw.set_printer_objects({"AFC", "AFC_rosetta BMCU_1"});
    CHECK(rosetta::required_status_objects(hw).empty());
}

TEST_CASE("Rosetta STOP's unit fields join the AFC backend's subscription", "[rosetta_stop]") {
    helix::PrinterDiscovery hw;
    hw.set_printer_objects({"AFC", "AFC_rosetta BMCU_1", "mmuhub_printer"});
    const json objects = helix::AmsBackend::required_status_objects(hw);
    REQUIRE(objects.contains("AFC_rosetta BMCU_1"));
    const json& unit = objects["AFC_rosetta BMCU_1"];
    REQUIRE(unit.is_array());
    CHECK(std::find(unit.begin(), unit.end(), json("stop")) != unit.end());
    CHECK(std::find(unit.begin(), unit.end(), json("lanes")) != unit.end());
    CHECK(objects.contains("mmuhub_printer"));
}

TEST_CASE_METHOD(RosettaStopFixture, "Rosetta STOP stays hidden until the printer plugin reports",
                 "[rosetta_stop]") {
    CHECK(absent() == 1);
    rosetta::on_status(json{{"AFC", {{"current_state", "Idle"}}}});
    CHECK(absent() == 1);

    rosetta::on_status(plugin_frame(json::array({"MMUHUB_STOP"}), {{"state", "sent"}}));
    CHECK(absent() == 0);
    CHECK(line() == "STOP sent: waiting for Rosetta");
    CHECK(alert() == 0);
}

TEST_CASE_METHOD(RosettaStopFixture, "Rosetta STOP merges deltas and reads each unit's own stop",
                 "[rosetta_stop]") {
    rosetta::on_status(plugin_frame(json::array({"MMUHUB_STOP"}),
                                    {{"state", "failed"}, {"units", {{"BMCU_1", "failed"}}}}));
    CHECK(line() == "STOP failed: BMCU_1 takes no moves; printer held");
    CHECK(alert() == 1);

    // A delta naming only the unit's own stop keeps the relays from the first frame.
    rosetta::on_status(json{{"AFC_rosetta BMCU_1", {{"stop", {{"state", "cleared"}}}}}});
    CHECK(line() == "No stop active");
    CHECK(alert() == 0);
}

TEST_CASE_METHOD(RosettaStopFixture, "Rosetta STOP sends only when the relay is listed",
                 "[rosetta_stop]") {
    rosetta::on_status(plugin_frame(json::array({"MMUHUB_CLEAR_STOP"}), json::object()));
    rosetta::press();
    drain();
    CHECK_FALSE(sent("MMUHUB_STOP"));
    CHECK(line() == "STOP cannot reach Rosetta from this printer: use STOP on Rosetta's page");
    CHECK(alert() == 1);

    rosetta::on_status(plugin_frame(json::array({"MMUHUB_STOP"}), json::object()));
    rosetta::press();
    drain();
    CHECK(sent("MMUHUB_STOP SOURCE=screen"));
}
