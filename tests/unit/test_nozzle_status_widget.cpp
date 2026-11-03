// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later

#include "../../src/ui/panel_widgets/nozzle_status_widget.h"
#include "panel_widget_registry.h"
#include "tool_state.h"

#include "../catch_amalgamated.hpp"

using helix::NozzleStatusCell;
using helix::NozzleStatusLane;
using helix::PhysicalHead;

namespace {

/// Four heads fed by ten lanes, the way a hub-fed U1 publishes its tools:
/// head 0 prints tools 0-2, head 1 tools 3-5, head 2 tools 6-7, head 3 tools 8-9.
std::vector<PhysicalHead> four_heads() {
    return {
        {std::string("extruder"), {0, 1, 2}, -1},
        {std::string("extruder1"), {3, 4, 5}, -1},
        {std::string("extruder2"), {6, 7}, -1},
        {std::string("extruder3"), {8, 9}, -1},
    };
}

std::optional<NozzleStatusLane> no_lane(int) {
    return std::nullopt;
}

} // namespace

TEST_CASE("nozzle_status: every head gets a cell numbered from one", "[nozzle_status]") {
    const auto cells = helix::nozzle_status_cells(four_heads(), "extruder", no_lane);
    REQUIRE(cells.size() == 4);
    CHECK(cells[0].number == "1");
    CHECK(cells[3].number == "4");
}

TEST_CASE("nozzle_status: only the head heating the active extruder is active", "[nozzle_status]") {
    const auto cells = helix::nozzle_status_cells(four_heads(), "extruder2", no_lane);
    REQUIRE(cells.size() == 4);
    CHECK_FALSE(cells[0].active);
    CHECK_FALSE(cells[1].active);
    CHECK(cells[2].active);
    CHECK_FALSE(cells[3].active);
}

TEST_CASE("nozzle_status: an extruder no head names marks no head active", "[nozzle_status]") {
    for (const auto& cell : helix::nozzle_status_cells(four_heads(), "extruder9", no_lane)) {
        CHECK_FALSE(cell.active);
    }
}

TEST_CASE("nozzle_status: a head shows the lane seated in it", "[nozzle_status]") {
    auto heads = four_heads();
    heads[1].seated_tool = 4;
    heads[3].seated_tool = 9;
    int asked = -1;
    const auto lane_of = [&](int tool) -> std::optional<NozzleStatusLane> {
        asked = tool;
        if (tool == 4)
            return NozzleStatusLane{6, "PLA", true, 0xFF0000};
        return std::nullopt; // tool 9: the filament system cannot say
    };
    const auto cells = helix::nozzle_status_cells(heads, "extruder", lane_of);
    REQUIRE(cells.size() == 4);

    SECTION("the seated lane's number, material and colour") {
        CHECK(cells[1].has_lane);
        CHECK(cells[1].lane == "7 PLA");
        CHECK(cells[1].has_color);
        CHECK(cells[1].color_rgb == 0xFF0000);
    }
    SECTION("nothing seated, or nothing known about it, shows no lane") {
        CHECK_FALSE(cells[0].has_lane);
        CHECK_FALSE(cells[2].has_lane);
        CHECK_FALSE(cells[3].has_lane);
        CHECK(asked == 9);
    }
}

TEST_CASE("nozzle_status: a seated lane with no material shows its number alone",
          "[nozzle_status]") {
    auto heads = four_heads();
    heads[0].seated_tool = 1;
    const auto cells = helix::nozzle_status_cells(heads, "extruder", [](int) {
        return std::optional<NozzleStatusLane>(NozzleStatusLane{1, "", false, 0});
    });
    CHECK(cells[0].has_lane);
    CHECK(cells[0].lane == "2");
    CHECK_FALSE(cells[0].has_color);
}

TEST_CASE("nozzle_status: registered off by default, a band up to 8x4 tracks",
          "[nozzle_status][panel_widget]") {
    const auto* def = helix::find_widget_def("nozzle_status");
    REQUIRE(def != nullptr);
    CHECK_FALSE(def->default_enabled);
    CHECK(def->hardware_gate_subject == nullptr);
    CHECK(def->effective_max_colspan() == 8);
    CHECK(def->effective_max_rowspan() == 4);
}
