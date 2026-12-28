// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Names, dates and units of the game for the Remake's own windows (#298, #873); names are UTF-8 there.
#include <cstdint>
#include <string>
#include <string_view>

#include "openmoo2/core/data_language.hpp"

namespace openmoo2::app {

struct Session;

// The language of the open data, in whose signs every name of the running game is stored; English without data.
[[nodiscard]] DataLanguage names_language(const Session& session);
// `codes` as the map draws them (the fonts of the session's data) as UTF-8, see render::font_text_to_utf8.
[[nodiscard]] std::string data_name(const Session& session, std::string_view codes);

// The language whose units and dates our own texts use: the data's, as on the map; before data are open the program's.
[[nodiscard]] unsigned unit_language(const Session& session);

// What is added to every date that is shown of the running game: a map of a campaign may begin with another one
// (#2101). The rules and the saves know nothing of it. 0 = none, as in every other game.
[[nodiscard]] int date_shift(const Session& session) noexcept;

// A stardate (x 10) of the running game in a text of our own, as the map writes it (#873).
[[nodiscard]] std::string stardate_text(const Session& session, std::int64_t stardate_x10);
// The same for a date of another game, a saved one, with what its own map adds.
[[nodiscard]] std::string stardate_text(const Session& session, std::int64_t stardate_x10, int shift);

}  // namespace openmoo2::app
