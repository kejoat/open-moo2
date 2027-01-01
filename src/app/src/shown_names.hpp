// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The names on the screen: those of the peoples in records and finished texts of the running game as the option
// "natural German names" shows them (#1051), and the own names of the player's mods for peoples and things (#2503).
// What is stored (saves, recordings, the message log, waiting windows) keeps the names of the data; it goes through
// here on its way to the screen, once. Without the option and without such a mod everything stays as it is.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/sim/audience_view.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
#include "openmoo2/sim/colony_panel_view.hpp"
#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/sim/council_view.hpp"
#include "openmoo2/sim/fleet_panel_view.hpp"
#include "openmoo2/sim/fleets_view.hpp"
#include "openmoo2/sim/hall_of_fame.hpp"
#include "openmoo2/sim/info_view.hpp"
#include "openmoo2/sim/leaders_screen_view.hpp"
#include "openmoo2/sim/planets_list_view.hpp"
#include "openmoo2/sim/report_view.hpp"
#include "openmoo2/sim/summary_messages.hpp"
#include "openmoo2/ui/new_game_screens.hpp"

namespace openmoo2::app {

struct SaveSlot;

// Whether the option works now: German data, the Remake, switched on.
[[nodiscard]] bool natural_names(const Session& session) noexcept;
// Hands the player's choice to the texts of the data; after opening the data and after every change of the settings.
void use_natural_names(Session& session);

// The race name of a player's record. A name typed for a race of one's own stays.
[[nodiscard]] std::string shown_race(const Session& session, const save::Player& player);
// The same by empire number; empty when there is no such empire.
[[nodiscard]] std::string shown_race(const Session& session, const save::SaveFile& game, int empire);
// The same for a text that may wait in a save (waiting_text).
[[nodiscard]] std::string waiting_race(const Session& session, const save::Player& player);
// A stored name of race `race` that is in no record.
[[nodiscard]] std::string shown_race(const Session& session, const std::string& stored, std::uint8_t race);
// The name of a people that no game is asked about (the pointers of the races in the settings), in UTF-8; empty without
// data.
[[nodiscard]] std::string shown_people(const Session& session, std::size_t race);
// "Ruler, race" of a save in a list, in the codes of the fonts: only the race is called as a mod or the option has it.
[[nodiscard]] std::string shown_owner(const Session& session, const SaveSlot& slot);
// The race alone, the same way; of a save without a ruler empty.
[[nodiscard]] std::string shown_people_of(const Session& session, const SaveSlot& slot);
// The race choice with the peoples' German names on its buttons (#1439): German data and the Remake only, else
// unchanged.
[[nodiscard]] std::shared_ptr<const ui::RaceSelectArt> shown_race_buttons(Session& session,
                                                                          std::shared_ptr<const ui::RaceSelectArt> art);

// What is stored for the name on the custom race screen: the data's own name when it is still the one the screen offers
// for the picture, else what the player typed.
[[nodiscard]] std::string stored_race(Session& session, const std::string& name, std::uint8_t picture);
// A finished text that was stored with the names of the data. UTF-8 or the game's codes (`utf8` false).
[[nodiscard]] std::string shown_text(const Session& session, std::string_view text, bool utf8 = true);
// For a text that may wait in a save before it is shown: the natural names only. with_own_names() does the rest at the
// end.
[[nodiscard]] std::string waiting_text(const Session& session, std::string_view text, bool utf8 = true);
[[nodiscard]] std::string with_own_names(const Session& session, std::string_view text, bool utf8 = true);
// The same for many texts of one window: the names that players typed are looked up once.
class ShownTexts {
public:
    explicit ShownTexts(const Session& session, bool utf8 = true);
    // As shown_text() and with_own_names(). `typed`: more given names, those kept with this line of the log.
    [[nodiscard]] std::string text(std::string_view text, const std::vector<std::string>& typed = {}) const;
    [[nodiscard]] std::string own(std::string_view text, const std::vector<std::string>& typed = {}) const;

private:
    [[nodiscard]] std::vector<std::string> with(const std::vector<std::string>& typed) const;

    const Session* session_;
    bool utf8_;
    std::vector<std::string> keep_{};
};
// The given names of the running game that a mod or the natural names could change: rulers, stars, leaders and races of
// one's own. A text that is shown never changes them.
[[nodiscard]] std::vector<std::string> given_names(const Session& session, bool utf8 = true);
// For every line of the log when it is written: keeps those that stand in its text with it, for later the game may not
// know them any more (docs/design/message-log.md "Names in a line").
void keep_given_names(TurnEvent& event, std::span<const std::string> given);
// The same for the names in a message of the turn summary, which is the only one to name ships; in UTF-8.
[[nodiscard]] std::vector<std::string> names_to_keep(const Session& session, const sim::SummaryMessage& message);

// The names in what a screen shows.
void show_names(const Session& session, sim::FleetPanelView& view);
void show_names(const Session& session, sim::StarSystemView& view);
void show_names(const Session& session, sim::FleetsView& view);
void show_names(const Session& session, sim::AudienceView& view);
void show_names(const Session& session, sim::ReportView& view);
void show_names(const Session& session, sim::PlanetsListView& view);
void show_names(const Session& session, sim::ColoniesListView& view);
void show_names(const Session& session, sim::ColonyPanelView& view);
void show_names(const Session& session, sim::CouncilView& view);
void show_names(const Session& session, sim::InfoView& view);
// The own names of a mod for the peoples in messages of the turn summary, for a window and never for the log. Without
// such a mod these texts have the names of the data, also with the natural German names.
void show_own_races(const Session& session, std::vector<sim::SummaryMessage>& messages);
void show_names(const Session& session, sim::LeaderRow& row);
void show_names(const Session& session, sim::LeadersView& view);
void show_names(const Session& session, sim::HallOfFame& hall);

}  // namespace openmoo2::app
