// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later

#include "nozzle_status_widget.h"

#include "ui_subject_registry.h"

#include "ams_backend.h"
#include "ams_state.h"
#include "app_globals.h"
#include "display_numbering.h"
#include "helix/xml/indexed_subject_pool.h"
#include "helix_psram_attr.h"
#include "observer_factory.h"
#include "panel_widget_registry.h"
#include "printer_state.h"
#include "tool_state.h"
#include "widget_subjects.h"

#include <spdlog/spdlog.h>

namespace {

using helix::xml::IndexedSubjectPool;

// The per-head cells panel_widget_nozzle_status.xml repeats over. Module-level,
// not members: they belong to the widget KIND, and registration rides
// SubjectInitializer's panel-subject phase so they exist before any XML that
// binds them is parsed.
HELIX_PSRAM_BSS lv_subject_t s_heads_subject{};
// Always 1: every nozzle_icon here shows its digit, whatever the tool count.
HELIX_PSRAM_BSS lv_subject_t s_badge_subject{};
// The pools and the subject manager are objects of a few hundred bytes in all:
// internal .bss is the scarce one, so they sit in PSRAM with the subjects.
HELIX_PSRAM_BSS helix::WidgetSubjects s_subjects{"NozzleStatusWidgetSubjects"};

HELIX_PSRAM_BSS IndexedSubjectPool s_number{"nozzle_status", IndexedSubjectPool::Type::String, 8,
                                            "_number"};
HELIX_PSRAM_BSS IndexedSubjectPool s_active{"nozzle_status", IndexedSubjectPool::Type::Int, 0,
                                            "_active"};
HELIX_PSRAM_BSS IndexedSubjectPool s_has_lane{"nozzle_status", IndexedSubjectPool::Type::Int, 0,
                                              "_has_lane"};
HELIX_PSRAM_BSS IndexedSubjectPool s_lane{"nozzle_status", IndexedSubjectPool::Type::String, 48,
                                          "_lane"};
HELIX_PSRAM_BSS IndexedSubjectPool s_has_color{"nozzle_status", IndexedSubjectPool::Type::Int, 0,
                                               "_has_color"};
HELIX_PSRAM_BSS IndexedSubjectPool s_color{"nozzle_status", IndexedSubjectPool::Type::Color, 0,
                                           "_color"};

IndexedSubjectPool* const s_pools[] = {&s_number, &s_active,    &s_has_lane,
                                       &s_lane,   &s_has_color, &s_color};

void nozzle_status_widget_init_subjects() {
    s_subjects.ensure_init(
        [] {
            lv_subject_init_int(&s_heads_subject, 0);
            s_subjects.publish("nozzle_status_heads", &s_heads_subject);
            lv_subject_init_int(&s_badge_subject, 1);
            s_subjects.publish("nozzle_status_badge", &s_badge_subject);
            // Every cell a row can bind exists before any XML is parsed;
            // publish() grows the pools past this before it publishes a head
            // count that needs more.
            for (IndexedSubjectPool* pool : s_pools) {
                pool->ensure_size(helix::NozzleStatusWidget::kMaxHeads);
            }
        },
        [] {
            for (IndexedSubjectPool* pool : s_pools) {
                pool->reclaim();
            }
        });
}

void set_int_if_changed(lv_subject_t* subject, int value) {
    if (lv_subject_get_int(subject) != value) {
        lv_subject_set_int(subject, value);
    }
}

/// What the tool's own slot holds. An empty slot keeps reporting the colour of
/// whatever was in it, and the default grey is no colour at all, so neither
/// counts as known.
std::optional<helix::NozzleStatusLane> lane_of_tool(int tool) {
    const auto& tools = helix::ToolState::instance().tools();
    if (tool < 0 || tool >= static_cast<int>(tools.size())) {
        return std::nullopt;
    }
    const helix::ToolInfo& info = tools[static_cast<size_t>(tool)];
    if (info.backend_index < 0 || info.backend_slot < 0) {
        return std::nullopt;
    }
    const helix::AmsBackend* backend = helix::AmsState::instance().get_backend(info.backend_index);
    if (!backend) {
        return std::nullopt;
    }
    const helix::SlotInfo slot = backend->get_slot_info(info.backend_slot);
    helix::NozzleStatusLane lane;
    lane.global_slot = slot.global_index >= 0 ? slot.global_index : info.backend_slot;
    if (slot.status != helix::SlotStatus::EMPTY) {
        lane.material = slot.material;
        lane.has_color = slot.color_rgb != helix::kAmsDefaultSlotColor;
        lane.color_rgb = slot.color_rgb;
    }
    return lane;
}

} // namespace

namespace helix {

std::vector<NozzleStatusCell>
nozzle_status_cells(const std::vector<PhysicalHead>& heads, const std::string& active_extruder,
                    const std::function<std::optional<NozzleStatusLane>(int tool)>& lane_of) {
    std::vector<NozzleStatusCell> cells;
    cells.reserve(heads.size());
    for (size_t i = 0; i < heads.size(); ++i) {
        NozzleStatusCell cell;
        cell.number = ui::lane_number_text(static_cast<int>(i));
        cell.active = heads[i].extruder_name && *heads[i].extruder_name == active_extruder;
        if (heads[i].seated_tool >= 0) {
            if (const auto lane = lane_of(heads[i].seated_tool)) {
                cell.has_lane = true;
                cell.lane = ui::lane_number_text(lane->global_slot);
                if (!lane->material.empty()) {
                    cell.lane += cell.lane.empty() ? lane->material : " " + lane->material;
                }
                cell.has_color = lane->has_color;
                cell.color_rgb = lane->color_rgb;
            }
        }
        cells.push_back(std::move(cell));
    }
    return cells;
}

void register_nozzle_status_widget() {
    register_widget_factory("nozzle_status", [](const std::string&) {
        return std::make_unique<NozzleStatusWidget>(get_printer_state());
    });
    register_widget_subjects("nozzle_status", nozzle_status_widget_init_subjects);
}

NozzleStatusWidget::NozzleStatusWidget(PrinterState& printer_state)
    : printer_state_(printer_state) {}

NozzleStatusWidget::~NozzleStatusWidget() {
    detach();
}

void NozzleStatusWidget::attach(lv_obj_t* widget_obj, lv_obj_t* /*parent_screen*/) {
    widget_obj_ = widget_obj;
    install_delete_hook(widget_obj);

    auto& tool_state = ToolState::instance();
    auto token = lifetime_.token();
    const auto republish = [token](NozzleStatusWidget* self, int /*value*/) {
        if (token.expired())
            return;
        self->publish();
    };
    // A head change notifies the active extruder's temperature even when the
    // reading is unchanged; every other notification is a temperature tick.
    auto& temps = printer_state_.temperature_state();
    active_extruder_observer_ = helix::ui::observe<int>(
        temps.get_active_extruder_temp_subject(), this,
        [token](NozzleStatusWidget* self, int /*deci*/) {
            if (token.expired())
                return;
            if (self->printer_state_.temperature_state().active_extruder_name() !=
                self->published_extruder_) {
                self->publish();
            }
        },
        temps.get_subjects_lifetime());
    tools_observer_ = helix::ui::observe<int>(tool_state.get_tools_version_subject(), this,
                                              republish, tool_state.get_subjects_lifetime());
    // Which lane a head holds moves with every load and unload without the
    // tool list changing shape, and arrives with the slots.
    slots_observer_ =
        helix::ui::observe<int>(AmsState::instance().get_slots_version_subject(), this, republish,
                                AmsState::instance().get_subjects_lifetime());
    publish();
}

void NozzleStatusWidget::detach() {
    lifetime_.invalidate();
    active_extruder_observer_.reset();
    tools_observer_.reset();
    slots_observer_.reset();
    uninstall_delete_hook();
    widget_obj_ = nullptr;
}

void NozzleStatusWidget::on_hooked_root_deleted() {
    // Runs inside LVGL's delete event: the observers stay registered on their
    // live subjects until detach(); every callback checks its token first.
    lifetime_.invalidate();
    widget_obj_ = nullptr;
}

void NozzleStatusWidget::publish() {
    if (!s_subjects.initialized())
        return;
    published_extruder_ = printer_state_.temperature_state().active_extruder_name();
    const std::vector<NozzleStatusCell> cells = nozzle_status_cells(
        ToolState::instance().physical_heads(), published_extruder_, lane_of_tool);
    // Every cell gets its slots before a count that reaches them is published.
    for (IndexedSubjectPool* pool : s_pools) {
        pool->ensure_size(cells.size());
    }
    for (size_t i = 0; i < cells.size(); ++i) {
        const NozzleStatusCell& cell = cells[i];
        ui::copy_string_if_changed(s_number.at(i), cell.number.c_str());
        set_int_if_changed(s_active.at(i), cell.active ? 1 : 0);
        set_int_if_changed(s_has_lane.at(i), cell.has_lane ? 1 : 0);
        ui::copy_string_if_changed(s_lane.at(i), cell.has_lane ? cell.lane.c_str() : "-");
        set_int_if_changed(s_has_color.at(i), cell.has_color ? 1 : 0);
        if (cell.has_color) {
            s_color.set_color(i, cell.color_rgb);
        }
    }
    set_int_if_changed(&s_heads_subject, static_cast<int>(cells.size()));
    spdlog::trace("[NozzleStatus] {} heads published", cells.size());
}

} // namespace helix
