// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The names on the screen (shown_names.hpp).
#include "shown_names.hpp"

#include <algorithm>
#include <format>
#include <vector>

#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/german_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/own_words.hpp"
#include "openmoo2/save/names.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/race_words.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kFirstRaceName = 645;  // E string
constexpr std::size_t kRaceByte = 0x25;      // of a player's record: the race of its picture

// Whether a mod gives names of its own to peoples, or to anything.
bool own_races(const Session& session) noexcept {
    return session.assets && !session.assets->own_names().races.empty();
}
bool own_names_on(const Session& session) noexcept {
    return session.assets && !session.assets->own_names().empty();
}
// Whether a people may be called otherwise than in the data.
bool other_races(const Session& session) noexcept {
    return natural_names(session) || own_races(session);
}

// The name of race `race` that is stored so.
std::string race_shown(const Session& session, const std::string& stored, std::size_t race) {
    if (session.assets) {
        if (auto own = session.assets->own_race(race, stored)) {
            return std::move(*own);
        }
    }
    return natural_names(session) ? natural_name(stored, static_cast<int>(race)) : stored;
}

// A race name a view took from a record: it is the people's own unless an empire of this name has another picture.
void show(const Session& session, std::string& name) {
    if (!other_races(session) || name.empty()) {
        return;
    }
    if (session.save) {
        for (const save::Player& player : session.save->players) {
            if (player.race == name) {
                name = shown_race(session, player);
                return;
            }
        }
    }
    for (std::size_t race = 0; race < sim::kRaceCount; ++race) {
        if (auto own = session.assets->own_race(race, name)) {
            name = std::move(*own);
            return;
        }
    }
    if (natural_names(session)) {
        name = natural_name(name);
    }
}

// The own name a mod gives the people whose record holds this name; else the name as it is.
std::string own_race_name(const Session& session, const std::string& stored) {
    if (session.save) {
        for (const save::Player& player : session.save->players) {
            if (player.race == stored && player.raw.size() > kRaceByte) {
                return session.assets->own_race(player.raw[kRaceByte], stored).value_or(stored);
            }
        }
    }
    return stored;
}

// Whether the people of this record has another name than its race in the data: a player typed it. With or without a
// mod, for a line that is written now may be shown with one later.
bool race_typed(const Session& session, const save::Player& player) {
    if (player.raw.size() <= kRaceByte) {
        return true;
    }
    const std::uint8_t race = player.raw[kRaceByte];
    if (natural_name(player.race, race) != player.race) {
        return false;  // these peoples are known without the table, too (#1051)
    }
    const auto strings = session.assets->data_e_strings();
    if (!strings) {
        return true;
    }
    const auto name = (*strings)->at(kFirstRaceName + race);
    return !name || *name != player.race;
}

}  // namespace

// Ships are not among them: the game calls many after their size, so only a message that names one says that it is no
// thing (names_to_keep()).
std::vector<std::string> given_names(const Session& session, bool utf8) {
    std::vector<std::string> out;
    if (!session.save || !session.assets) {
        return out;
    }
    const auto keep = [&](const std::string& name) {
        if (session.assets->names_something(name)) {
            out.push_back(utf8 ? data_name(session, name) : name);
        }
    };
    for (const save::Player& player : session.save->players) {
        if (race_typed(session, player)) {
            keep(player.race);
        }
        keep(player.leader);
    }
    for (const save::Star& star : session.save->stars) {
        keep(star.name);
    }
    std::ranges::for_each(save::leader_names(*session.save), keep);
    return out;
}

void keep_given_names(TurnEvent& event, std::span<const std::string> given) {
    for (const std::string& name : given) {
        if (event.text.find(name_key(name)) != std::string::npos &&
            std::ranges::find(event.typed, name) == event.typed.end()) {
            event.typed.push_back(name);
        }
    }
}

std::shared_ptr<const ui::RaceSelectArt> shown_race_buttons(Session& session,
                                                            std::shared_ptr<const ui::RaceSelectArt> art) {
    if (session.program_is_classic() || !session.assets) {
        return art;
    }
    if (session.assets->language() != static_cast<unsigned>(formats::Language::german)) {
        // The words stay painted; only a people with an own name of a mod gets another one.
        ui::RaceWords words;
        for (const auto& [race, name] : session.assets->own_names().races) {
            if (race < words.buttons.size()) {
                words.buttons.at(race) = ui::race_button_name(data_name(session, name));
            }
        }
        return own_races(session) ? ui::with_race_words(std::move(art), words) : art;
    }
    const auto words = ui::german_race_words(*session.assets);
    if (!words) {
        OPENMOO2_LOG_WARN("app", "race choice: the painted English buttons stay: {}", words.error());
        return art;
    }
    OPENMOO2_LOG_DEBUG("app", "race choice: German words on the buttons");
    return ui::with_race_words(std::move(art), *words);
}

std::string stored_race(Session& session, const std::string& name, std::uint8_t picture) {
    const auto strings = session.assets->data_e_strings();
    const auto own = strings ? (*strings)->at(kFirstRaceName + picture % sim::kRaceCount)
                             : Expected<std::string_view, formats::TextError>{Unexpected{formats::TextError{}}};
    return own && race_shown(session, std::string{*own}, picture % sim::kRaceCount) == name ? std::string{*own} : name;
}

bool natural_names(const Session& session) noexcept {
    return session.assets && session.assets->natural_names();
}

void use_natural_names(Session& session) {
    if (session.assets && session.assets->set_natural_names(session.comforts.natural_names)) {
        OPENMOO2_LOG_DEBUG("app", "natural German names: {}", session.assets->natural_names());
    }
}

std::string shown_race(const Session& session, const save::Player& player) {
    return player.raw.size() > kRaceByte ? race_shown(session, player.race, player.raw[kRaceByte]) : player.race;
}

std::string waiting_race(const Session& session, const save::Player& player) {
    return natural_names(session) && player.raw.size() > kRaceByte ? natural_name(player.race, player.raw[kRaceByte])
                                                                   : player.race;
}

std::string shown_race(const Session& session, const std::string& stored, std::uint8_t race) {
    return race_shown(session, stored, race);
}

std::string shown_people(const Session& session, std::size_t race) {
    const auto strings =
        session.assets
            ? session.assets->data_e_strings()
            : Expected<std::shared_ptr<const formats::StringTable>, std::string>{Unexpected<std::string>{"no data"}};
    const auto name = strings ? (*strings)->at(kFirstRaceName + race)
                              : Expected<std::string_view, formats::TextError>{Unexpected{formats::TextError{}}};
    return name ? data_name(session, race_shown(session, std::string{*name}, race)) : std::string{};
}

std::string shown_people_of(const Session& session, const SaveSlot& slot) {
    return slot.owner.empty() ? std::string{} : race_shown(session, slot.race, slot.race_picture);
}

std::string shown_owner(const Session& session, const SaveSlot& slot) {
    return slot.owner.empty() ? std::string{}
                              : std::format("{}, {}", slot.ruler, race_shown(session, slot.race, slot.race_picture));
}

std::string shown_race(const Session& session, const save::SaveFile& game, int empire) {
    return empire >= 0 && static_cast<std::size_t>(empire) < game.players.size()
               ? shown_race(session, game.players[static_cast<std::size_t>(empire)])
               : std::string{};
}

std::string shown_text(const Session& session, std::string_view text, bool utf8) {
    return ShownTexts{session, utf8}.text(text);
}

ShownTexts::ShownTexts(const Session& session, bool utf8) : session_(&session), utf8_(utf8) {
    if (natural_names(session) || own_names_on(session)) {
        keep_ = given_names(session, utf8);
    }
}

std::vector<std::string> ShownTexts::with(const std::vector<std::string>& typed) const {
    std::vector<std::string> keep = keep_;
    keep.insert(keep.end(), typed.begin(), typed.end());
    return keep;
}

std::string ShownTexts::text(std::string_view text, const std::vector<std::string>& typed) const {
    if (!session_->assets) {
        return std::string{text};
    }
    return typed.empty() ? session_->assets->shown_text(text, keep_, utf8_)
                         : session_->assets->shown_text(text, with(typed), utf8_);
}

std::string ShownTexts::own(std::string_view text, const std::vector<std::string>& typed) const {
    if (!own_names_on(*session_)) {
        return std::string{text};
    }
    return typed.empty() ? session_->assets->own_text(text, keep_, utf8_)
                         : session_->assets->own_text(text, with(typed), utf8_);
}

std::vector<std::string> names_to_keep(const Session& session, const sim::SummaryMessage& message) {
    std::vector<std::string> out;
    for (const sim::SummaryPart& part : message.parts) {
        for (const sim::SummaryValue& value : part.values) {
            // A race is a name of the data, or it is in its record.
            if (value.kind != sim::SummaryValue::Kind::race && session.assets &&
                session.assets->names_something(value.name)) {
                out.push_back(data_name(session, value.name));
            }
        }
    }
    return out;
}

std::string waiting_text(const Session& session, std::string_view text, bool utf8) {
    return natural_names(session) ? natural_text(text, given_names(session, utf8)) : std::string{text};
}

std::string with_own_names(const Session& session, std::string_view text, bool utf8) {
    return ShownTexts{session, utf8}.own(text);
}

void show_names(const Session& session, sim::FleetPanelView& view) {
    show(session, view.race_name);
}

void show_names(const Session& session, sim::StarSystemView& view) {
    for (std::string& race : view.races) {
        show(session, race);
    }
    for (sim::SystemSlot& slot : view.slots) {
        show(session, slot.owner_race);
    }
}

void show_names(const Session& session, sim::FleetsView& view) {
    for (std::string& race : view.race_names) {
        show(session, race);
    }
    if (!other_races(session)) {
        return;
    }
    for (std::vector<sim::FleetsShip>& fleet : view.ships) {
        for (sim::FleetsShip& ship : fleet) {
            if (ship.details) {
                ship.details->officer_title = session.assets->shown_text(ship.details->officer_title);
            }
        }
    }
}

void show_names(const Session& session, sim::AudienceView& view) {
    show(session, view.race_name);
    show(session, view.viewer_race_name);
}

void show_names(const Session& session, sim::ReportView& view) {
    for (std::vector<std::string>* list : {&view.allies, &view.wars}) {
        for (std::string& race : *list) {
            show(session, race);
        }
    }
}

void show_names(const Session& session, sim::PlanetsListView& view) {
    for (sim::PlanetsListPlanet& planet : view.planets) {
        if (!planet.guarded) {
            show(session, planet.colony_label);
        }
    }
}

void show_names(const Session& session, sim::ColoniesListView& view) {
    show(session, view.race_name);
    for (std::string& race : view.races) {
        show(session, race);
    }
    // A star the empire does not know: the data's word for it, as in the other lists (#1475).
    constexpr std::size_t kHUnexplored = 0x94;
    std::string unexplored;
    if (session.assets) {
        if (const auto h = session.assets->h_strings()) {
            if (const auto word = (*h)->at(kHUnexplored)) {
                unexplored = std::string{*word};
            }
        }
    }
    for (sim::ListMapStar& star : view.stars) {
        if (!star.known) {
            star.name = unexplored;
        }
    }
}

void show_names(const Session& session, sim::ColonyPanelView& view) {
    for (std::string& race : view.races) {
        show(session, race);
    }
    for (sim::PanelPlanet& planet : view.planets) {
        show(session, planet.owner_race);
    }
}

void show_names(const Session& session, sim::CouncilView& view) {
    for (std::string& race : view.candidate_race_name) {
        show(session, race);
    }
    for (sim::CouncilVoterView& voter : view.voters) {
        show(session, voter.race_name);
    }
    show(session, view.human_race_name);
}

void show_own_races(const Session& session, std::vector<sim::SummaryMessage>& messages) {
    if (!own_races(session)) {
        return;
    }
    for (sim::SummaryMessage& message : messages) {
        for (sim::SummaryPart& part : message.parts) {
            for (sim::SummaryValue& value : part.values) {
                if (value.kind == sim::SummaryValue::Kind::race) {
                    value.name = own_race_name(session, value.name);
                }
            }
        }
    }
}

void show_names(const Session& session, sim::InfoView& view) {
    show_own_races(session, view.messages);
    for (std::vector<sim::InfoEmpire>* list : {&view.graph_empires, &view.stat_empires}) {
        for (sim::InfoEmpire& empire : *list) {
            show(session, empire.race);
        }
    }
}

// The title of two leaders names their people.
void show_names(const Session& session, sim::LeaderRow& row) {
    if (other_races(session)) {
        row.title = session.assets->shown_text(row.title);
    }
}

void show_names(const Session& session, sim::LeadersView& view) {
    for (std::vector<sim::LeaderRow>& rows : view.rows) {
        for (sim::LeaderRow& row : rows) {
            show_names(session, row);
        }
    }
    for (sim::StarSystemView& system : view.systems) {
        show_names(session, system);
    }
    show_names(session, view.fleets);
}

// The table outlives its games, so an entry is judged by its own race number.
void show_names(const Session& session, sim::HallOfFame& hall) {
    if (other_races(session)) {
        for (sim::HallEntry& entry : hall.entries) {
            entry.race_name = entry.race >= 0
                                  ? race_shown(session, entry.race_name, static_cast<std::size_t>(entry.race))
                                  : entry.race_name;
        }
    }
}

}  // namespace openmoo2::app
