// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The own names of the switched-on mods for things of the game (#2490, #2503, docs/design/mods.md; Remake only): laid
// over the names of the open data, where the windows ask for them (ui::Assets::shown_tech_names, own_text, own_race).
// They count at once, also in a running game, and are in no save and no recording. Classic looks into no folder.
// The same look gives the data the pictures of these mods (#2945, ui::Assets::set_own_pictures); then
// Session::pictures_changed says that there are others than before.
#include <chrono>

#include "openmoo2/app/options.hpp"
#include "openmoo2/core/read_file.hpp"

namespace openmoo2::app {

struct Session;

// Looks at the mods now and gives the data of the session their names and pictures, or takes them away again. True = a
// file that may have some is held by another program: look again later. `patience`: how long held files are waited for.
bool use_own_names(const Options& options, Session& session, std::chrono::milliseconds patience = kPatience);

}  // namespace openmoo2::app
