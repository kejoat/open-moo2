// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Names, dates and units of the game for the Remake's own windows (#298, #873); names are UTF-8 there.
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/data_language.hpp"
#include "openmoo2/core/scouts.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/sidecar.hpp"

namespace openmoo2::campaign {
struct Bag;
struct Run;
}  // namespace openmoo2::campaign

namespace openmoo2::app {

struct SeatNews;
struct Session;

// The language of the open data, in whose signs every name of the running game is stored; English without data.
[[nodiscard]] DataLanguage names_language(const Session& session);
// The language of our own lines between texts of the open data: German with German data, else English, whatever the
// program speaks, so that one list has one language (#2487, #2494); the program's before data are open.
[[nodiscard]] Language list_language(const Session& session);
// The name that the open data have for the people of a race picture, in the codes of its fonts; "" without data.
[[nodiscard]] std::string people_name(const Session& session, std::uint8_t picture);
// `codes` as the map draws them (the fonts of the session's data) as UTF-8, see render::font_text_to_utf8.
[[nodiscard]] std::string data_name(const Session& session, std::string_view codes);

// ---- a game that goes on with data of another language (#2149, docs/design/data-language.md "Names in a game") ----

// The language a save of this game says its names are in; nothing for a Classic game, before data are open and when
// nobody knows it (Session::names_unknown).
[[nodiscard]] std::optional<DataLanguage> names_written(const Session& session);
// The language in whose signs the names of a loaded game are: what the save says, else the language of its recording
// when that proves it: the game began in the Remake (`origin`), the recording begins with it, and all of it was made
// with one language. `run`: of its campaign, null = none; a map that is not the first one a run begins with has its
// ruler and race from before, of which its recording knows nothing. Nothing = nobody knows, and then nothing is turned
// over.
[[nodiscard]] std::optional<DataLanguage> names_in_save(const save::Sidecar& beside, std::string_view origin,
                                                        const campaign::Run* run = nullptr);
// Every name of the game from the signs of `from` into those of `to`; no letter is lost (render::turned_name).
void turn_names(save::SaveFile& game, DataLanguage from, DataLanguage to);
void turn_fleet_names(campaign::Bag& bag, DataLanguage from, DataLanguage to);
// The marks of the exploring ships hold a number made of the ship's name. `game`: before its names are turned over.
void turn_scouts(std::span<Scout> scouts, const save::SaveFile& game, DataLanguage from, DataLanguage to);
// A box that waits (WaitingWindows::reports), also the line of numbers and names of a lost planet.
[[nodiscard]] std::string turned_report(const std::string& report, DataLanguage from, DataLanguage to);
// What waits for a person at another computer, with its names in the signs of `to` instead of `from`.
void turn_news(SeatNews& news, DataLanguage from, DataLanguage to);
// The same for all such news that a save has brought (restore_saved_seats). `from`: the language of the save's names;
// nothing = nobody knows, and then they stay. Like turn_loaded_game() never in Classic.
void turn_saved_news(Session& session, std::optional<DataLanguage> from);
// The loaded `game` of the session, whose names are in the signs of Session::names_in, and what the session holds of it
// beside: into the signs of the open data. Names are never touched in Classic; names_in then stays.
void turn_loaded_game(Session& session, save::SaveFile& game);
// A name out of a save that is only looked at, for a list or a question. `shown`: names_shown(), the language of the
// open data; nothing in Classic and before data are open, and then the name stays as it is.
[[nodiscard]] std::string shown_name(std::string name, const std::optional<save::Sidecar>& beside,
                                     std::optional<DataLanguage> shown);
[[nodiscard]] std::optional<DataLanguage> names_shown(const Session& session);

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
