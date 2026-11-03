// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Rosetta's STOP from the screen: path P2 of the Rosetta plugin spec (mmuhub
// docs/dev/helixscreen-rosetta-plugin.md section 3), ported from the Rosetta Lua plugin
// (lib/validate.lua stop_line, lib/model.lua relay_known, lib/words.lua state_line,
// lib/view.lua ALERT). Rosetta's printer plugin registers MMUHUB_STOP, latches it and
// halts every unit. Klipper answers a command nobody registered with an info line, not
// an error, so the screen sends it only when the plugin lists it among its relays.
//
// The one place Rosetta is named: AmsBackendAfc starts the live state (Rosetta's units
// are AFC objects, `AFC_rosetta <unit>`), and the print status page binds its subjects.

#include <optional>
#include <string>
#include <vector>

#include "hv/json.hpp"

namespace helix {
class IMoonrakerAPI;
class PrinterDiscovery;
} // namespace helix

namespace helix::rosetta {

/// The one G-code line a press sends: no lane, it halts every Rosetta unit.
inline constexpr const char* kStopLine = "MMUHUB_STOP SOURCE=screen";

/// Klipper's name for Rosetta's printer plugin, and the prefix of its units.
inline constexpr const char* kPrinterPluginObject = "mmuhub_printer";
inline constexpr const char* kUnitObjectPrefix = "AFC_rosetta ";

/// Whether the printer plugin lists `command` among its relays: true or false when it
/// lists them, nullopt when it does not say (no `relays` yet).
std::optional<bool> relay_known(const nlohmann::json& printer_plugin, const char* command);

/// A unit's own pushed stop (`AFC_rosetta <unit>`'s `stop`); null when it pushed none.
struct UnitStop {
    std::string name;
    nlohmann::json stop;
};

/// This screen's last press: sent, or refused with the printer's error.
struct StopPress {
    bool ok = false;
    std::string err;
};

/// What the state line is decided from (words.lua state_line's env).
struct StopEnv {
    std::optional<bool> connected;     ///< the screen's link to Moonraker; unknown: nullopt
    std::optional<std::string> klippy; ///< Klipper's state; unknown: nullopt
    nlohmann::json stop;               ///< mmuhub_printer's `stop`; null when absent
    std::vector<UnitStop> units;
    std::optional<StopPress> press;
    bool recent_stopped = false; ///< 30s after a stop confirmed while watching
    bool plugin = false;         ///< mmuhub_printer's status object is there at all
    nlohmann::json rosetta;      ///< mmuhub_printer's `rosetta`; null from an older plugin
    bool stop_relay = false;     ///< relay_known(..., "MMUHUB_STOP") == true
};

struct StopLine {
    std::string text;
    std::string rule;   ///< which rule fired, as words.lua names it
    bool alert = false; ///< shown in the danger colour (view.lua ALERT)
};

/// Translates an English string, printf placeholders kept; nullptr leaves it English.
using Translate = const char* (*)(const char*);

/// The state line, in words.lua's order of precedence. Its dryer rule is not ported.
StopLine state_line(const StopEnv& env, Translate tr = nullptr);

// ----- The live STOP (rosetta_stop.cpp). Main thread only. -----

/// The status objects it reads: mmuhub_printer's relays, stop and rosetta, and each
/// unit's stop. Empty without the printer plugin.
nlohmann::json required_status_objects(const helix::PrinterDiscovery& hw);

/// XML subjects rosetta_stop_absent (0 once the printer plugin reports), rosetta_stop_line
/// and rosetta_stop_alert, and the on_rosetta_stop callback. Before any panel XML.
void init_subjects();

/// Where a press is sent while the AFC backend runs; nullptr when it stops, which also
/// forgets everything heard.
void attach(helix::IMoonrakerAPI* api);

/// A status frame or delta, as Moonraker sends it.
void on_status(const nlohmann::json& status);

/// The page's STOP: sends kStopLine only when the printer plugin lists the relay. One
/// tap, no confirm.
void press();

} // namespace helix::rosetta
