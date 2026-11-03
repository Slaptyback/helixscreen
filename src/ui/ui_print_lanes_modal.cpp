// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui_print_lanes_modal.h"

#include <lvgl.h>
#include <memory>

namespace helix::ui {

bool PrintLanesModal::show_owned() {
    auto modal = std::make_unique<PrintLanesModal>();
    if (!modal->show(lv_screen_active())) {
        return false;
    }
    lv_obj_t* backdrop = modal->backdrop();
    ModalStack::instance().assume_ownership(backdrop, std::move(modal));
    return true;
}

void PrintLanesModal::on_show() {
    wire_ok_button("btn_ok");
}

} // namespace helix::ui
