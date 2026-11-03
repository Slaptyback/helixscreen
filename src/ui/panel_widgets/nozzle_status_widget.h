// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ui_observer_guard.h"

#include "async_lifetime_guard.h"
#include "panel_widget.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace helix {

class PrinterState;
struct PhysicalHead;

/// The lane seated in a head, as the filament system describes it.
struct NozzleStatusLane {
    int global_slot = -1; ///< 0-based index across every unit
    std::string material;
    bool has_color = false;
    uint32_t color_rgb = 0;
};

/// One head's cell: its number, whether it is the active head, and the lane
/// seated in it.
struct NozzleStatusCell {
    std::string number; ///< 1-based head number, the nozzle icon's digit
    bool active = false;
    bool has_lane = false;
    std::string lane; ///< "7 PLA": the lane's number, then its material
    bool has_color = false;
    uint32_t color_rgb = 0;
};

/// One cell per head of @p heads. The active head is the one heating
/// @p active_extruder, the extruder Klipper's toolhead reports: on a hub-fed
/// rig the tool list counts lanes, so the active tool does not name a head.
/// @p lane_of answers what the tool seated in a head holds, or nullopt when
/// the filament system cannot say.
[[nodiscard]] std::vector<NozzleStatusCell>
nozzle_status_cells(const std::vector<PhysicalHead>& heads, const std::string& active_extruder,
                    const std::function<std::optional<NozzleStatusLane>(int tool)>& lane_of);

/// Read-only home widget: every head as a nozzle icon with its number, the
/// active head in the success colour, and the lane seated in each head.
class NozzleStatusWidget : public PanelWidget {
  public:
    /// Cells the subject pools hold before any head count is published.
    static constexpr int kMaxHeads = 8;

    explicit NozzleStatusWidget(PrinterState& printer_state);
    ~NozzleStatusWidget() override;

    void attach(lv_obj_t* widget_obj, lv_obj_t* parent_screen) override;
    void detach() override;
    const char* id() const override {
        return "nozzle_status";
    }

    /// Publish the current heads to the widget's subjects.
    void publish();

  private:
    void on_hooked_root_deleted() override;

    PrinterState& printer_state_;
    lv_obj_t* widget_obj_ = nullptr;
    /// The active extruder last published, so a temperature tick that names
    /// the same extruder publishes nothing.
    std::string published_extruder_;

    ObserverGuard active_extruder_observer_;
    ObserverGuard tools_observer_;
    ObserverGuard slots_observer_;
    helix::AsyncLifetimeGuard lifetime_;
};

} // namespace helix
