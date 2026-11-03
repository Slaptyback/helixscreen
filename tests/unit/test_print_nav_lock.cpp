// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_print_nav_lock.cpp
 * @brief The print-time navigation lock: which panels a running print keeps closed.
 */

#include "print_nav_lock.h"

#include "../catch_amalgamated.hpp"

using helix::PanelId;
using helix::PlatformTier;
using helix::print_nav_lock_blocks;
using helix::print_nav_lock_default;

TEST_CASE("Print nav lock: a running print keeps every panel but Home closed", "[print_nav_lock]") {
    for (PanelId id : {PanelId::PrintSelect, PanelId::Controls, PanelId::Filament,
                       PanelId::Settings, PanelId::Advanced}) {
        INFO(static_cast<int>(id));
        CHECK(print_nav_lock_blocks(id, true, true));
    }
    CHECK_FALSE(print_nav_lock_blocks(PanelId::Home, true, true));
}

TEST_CASE("Print nav lock: nothing is closed without a print or with the lock off",
          "[print_nav_lock]") {
    for (PanelId id : {PanelId::Home, PanelId::PrintSelect, PanelId::Controls, PanelId::Filament,
                       PanelId::Settings, PanelId::Advanced}) {
        INFO(static_cast<int>(id));
        CHECK_FALSE(print_nav_lock_blocks(id, true, false));
        CHECK_FALSE(print_nav_lock_blocks(id, false, true));
        CHECK_FALSE(print_nav_lock_blocks(id, false, false));
    }
}

TEST_CASE("Print nav lock: on by default only where panel builds are slow", "[print_nav_lock]") {
    CHECK(print_nav_lock_default(PlatformTier::EMBEDDED));
    CHECK_FALSE(print_nav_lock_default(PlatformTier::BASIC));
    CHECK_FALSE(print_nav_lock_default(PlatformTier::STANDARD));
}
