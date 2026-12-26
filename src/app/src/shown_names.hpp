// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The peoples' names on the screen (#1051): the names of records and finished texts of the running game as the option
// "natural German names" shows them. What is stored (saves, recordings, the message log, waiting windows) keeps the
// names of the data; it goes through here on its way to the screen. Without the option everything stays as it is.
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "openmoo2/app/app.hpp"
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
#include "openmoo2/ui/new_game_screens.hpp"

namespace openmoo2::app {

// Whether the option works now: German data, the Remake, switched on.
[[nodiscard]] bool natural_names(const Session& session) noexcept;
// Hands the player's choice to the texts of the data; after opening the data and after every change of the settings.
void use_natural_names(Session& session);

// The race name of a player's record. A name typed for a race of one's own stays.
[[nodiscard]] std::string shown_race(const Session& session, const save::Player& player);
// The same by empire number; empty when there is no such empire.
[[nodiscard]] std::string shown_race(const Session& session, const save::SaveFile& game, int empire);
// The race choice with the peoples' German names on its buttons (#1439): German data and the Remake only, else
// unchanged.
[[nodiscard]] std::shared_ptr<const ui::RaceSelectArt> shown_race_buttons(Session& session,
                                                                          std::shared_ptr<const ui::RaceSelectArt> art);

// What is stored for the name on the custom race screen: the data's own name when it is still the one the screen offers
// for the picture, else what the player typed.
[[nodiscard]] std::string stored_race(Session& session, const std::string& name, std::uint8_t picture);
// A finished text that was stored with the names of the data. UTF-8 or the game's codes (`utf8` false).
[[nodiscard]] std::string shown_text(const Session& session, std::string_view text, bool utf8 = true);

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
void show_names(const Session& session, sim::LeaderRow& row);
void show_names(const Session& session, sim::LeadersView& view);
void show_names(const Session& session, sim::HallOfFame& hall);

}  // namespace openmoo2::app
