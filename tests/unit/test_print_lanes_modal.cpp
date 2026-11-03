// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_print_lanes_modal.cpp
 * @brief The print status page's lane list: one row per lane, built in one pass.
 */

#include "ui_modal.h"
#include "ui_print_lanes_modal.h"
#include "ui_update_queue.h"

#include "../lvgl_ui_test_fixture.h"
#include "ams_state.h"
#include "helix-xml/src/xml/lv_xml.h"

#include "../catch_amalgamated.hpp"

namespace {

lv_obj_t* find_anywhere(const char* name) {
    if (lv_obj_t* o = lv_obj_find_by_name(lv_screen_active(), name)) {
        return o;
    }
    return lv_obj_find_by_name(lv_layer_top(), name);
}

} // namespace

TEST_CASE_METHOD(LVGLUITestFixture, "Print lanes list shows one row per lane", "[print_lanes]") {
    helix::AmsState::instance().init_subjects(true);
    lv_subject_t* count = lv_xml_get_subject(nullptr, "ams_slot_count");
    REQUIRE(count != nullptr);
    lv_subject_set_int(count, 3);

    REQUIRE(helix::ui::PrintLanesModal::show_owned());
    lv_obj_t* list = find_anywhere("print_lanes_list");
    REQUIRE(list != nullptr);
    CHECK(lv_obj_get_child_count(list) == 3);
    CHECK(find_anywhere("btn_ok") != nullptr);

    ModalStack::instance().clear();
    lv_subject_set_int(count, 0);
    helix::ui::UpdateQueue::instance().drain();
}
