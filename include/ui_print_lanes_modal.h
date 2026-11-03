// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ui_modal.h"

namespace helix::ui {

/// Every lane at a glance while printing (print_lanes_modal.xml): the print status
/// page's tap on its lanes, built in one pass instead of opening the AMS panel.
class PrintLanesModal : public Modal {
  public:
    const char* get_name() const override {
        return "Print Lanes";
    }
    const char* component_name() const override {
        return "print_lanes_modal";
    }

    /// Show it on the active screen and hand the instance to ModalStack, which frees it
    /// when its entry goes. False if the XML failed to create; nothing is leaked.
    static bool show_owned();

  protected:
    void on_show() override;
};

} // namespace helix::ui
