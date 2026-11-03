// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The print-time navigation lock. Opening a panel for the first time builds its
// widget tree on the UI thread, which on a slow board stalls the print screen and
// its touch for seconds. While a print holds the machine and the lock is on, the
// navbar opens only Home (the print screen sits over it); any other panel asks
// first (NavigationManager::request_panel).

#include "ui_nav.h"

#include "platform_capabilities.h"

namespace helix {

/// Whether the lock keeps `target` from opening without a confirm.
inline bool print_nav_lock_blocks(PanelId target, bool lock_enabled, bool job_holds_machine) {
    return lock_enabled && job_holds_machine && target != PanelId::Home;
}

/// The lock's setting where the user has not chosen one: on where panel builds
/// are slow.
inline bool print_nav_lock_default(PlatformTier tier) {
    return tier == PlatformTier::EMBEDDED;
}

} // namespace helix
