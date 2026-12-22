// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Names from the game's data and saves for the Remake's own windows (#298): there they are UTF-8.
#include <string>
#include <string_view>

namespace openmoo2::app {

struct Session;

// `codes` as the map draws them (the fonts of the session's data) as UTF-8, see render::font_text_to_utf8.
[[nodiscard]] std::string data_name(const Session& session, std::string_view codes);

}  // namespace openmoo2::app
