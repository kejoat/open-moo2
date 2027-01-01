// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The records of the people's empires in the running game, and the values of the two own pages of the information
// screen (#2416).
#include "openmoo2/app/empire_records.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <filesystem>
#include <format>
#include <iterator>
#include <string_view>
#include <utility>

#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/own_files.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/rules_screen.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace {

constexpr int kPlayerColour = 0x26;

// How many ships the empire has scrapped by order at this date, as the journal tells: "<date> scrap <empire> <ship>
// ...", a long order goes on in lines "<date> + ...". An order that is taken back is not in it any more.
int scrapped_by_order(const Session& session, std::int64_t stardate, int empire) {
    const std::string date = std::format("{} ", stardate);
    const std::string order = std::format("scrap {} ", empire);
    const auto words = [](std::string_view text) {
        int n = 0;
        bool in_word = false;
        for (const char c : text) {
            n += c != ' ' && !in_word ? 1 : 0;
            in_word = c != ' ';
        }
        return n;
    };
    int ships = 0;
    bool goes_on = false;
    for (const std::string& line : session.journal) {
        std::string_view text{line};
        if (!text.starts_with(date)) {
            goes_on = false;
            continue;
        }
        text.remove_prefix(date.size());
        if (text.starts_with("+ ")) {
            ships += goes_on ? words(text.substr(2)) : 0;
            continue;
        }
        goes_on = text.starts_with(order);
        ships += goes_on ? words(text.substr(order.size())) : 0;
    }
    return ships;
}

// The planets the empire has settled by order at this date, as the journal tells: "<date> found <empire> <ship>
// <planet>". A record that begins now must not take them for planets it had before (#2541).
std::vector<std::uint16_t> settled_by_order(const Session& session, std::int64_t stardate, int empire) {
    const std::string head = std::format("{} found {} ", stardate, empire);
    std::vector<std::uint16_t> out;
    for (const std::string& line : session.journal) {
        if (!line.starts_with(head)) {
            continue;
        }
        const std::string_view rest = std::string_view{line}.substr(head.size());
        const std::size_t space = rest.find(' ');  // behind the ship
        std::uint16_t planet = 0;
        if (space != std::string_view::npos &&
            std::from_chars(rest.data() + space + 1, rest.data() + rest.size(), planet).ec == std::errc{}) {
            out.push_back(planet);
        }
    }
    return out;
}

// ---- the page about the game ----

// A text of the program in that language and the codes of the game's fonts.
std::string words(const Session& session, std::string_view en, std::string_view de) {
    return render::utf8_to_font_text(std::string{list_language(session) == Language::german ? de : en});
}

// A word of the player's data, else ours.
std::string data_word(const Session& session, std::size_t number, std::string_view en, std::string_view de) {
    if (session.assets) {
        if (const auto strings = session.assets->e_strings()) {
            if (const auto word = (*strings)->at(number); word && !word->empty()) {
                return std::string{*word};
            }
        }
    }
    return words(session, en, de);
}

std::string difficulty_word(const Session& session, int difficulty) {
    constexpr std::array<std::size_t, 5> kWords{545, 280, 190, 318, 328};  // as on the page of a new game
    const auto k = static_cast<std::size_t>(std::clamp(difficulty, 0, 4));
    return data_word(session, kWords.at(k), std::format("{}", k + 1), std::format("{}", k + 1));
}

}  // namespace

std::string new_game_words(const Session& session, const sim::NewGameSettings& settings) {
    using Words = std::array<std::string_view, 2>;
    constexpr std::array<Words, 4> kSizes{{{"small galaxy", "kleine Galaxie"},
                                           {"medium galaxy", "mittlere Galaxie"},
                                           {"large galaxy", "große Galaxie"},
                                           {"huge galaxy", "riesige Galaxie"}}};
    constexpr std::array<Words, 3> kAges{
        {{"rich in ore", "reich an Erz"}, {"average age", "mittleres Alter"}, {"rich in life", "reich an Leben"}}};
    constexpr std::array<Words, 3> kTechs{{{"early technology", "frühe Technologie"},
                                           {"average technology", "mittlere Technologie"},
                                           {"late technology", "späte Technologie"}}};
    std::string out = difficulty_word(session, settings.difficulty);
    const auto add = [&](const Words& word) { out += ", " + words(session, word[0], word[1]); };
    add(kSizes.at(std::min<std::size_t>(settings.galaxy_size, kSizes.size() - 1)));
    add(kAges.at(std::min<std::size_t>(settings.galaxy_age, kAges.size() - 1)));
    add(kTechs.at(std::min<std::size_t>(settings.tech_level, kTechs.size() - 1)));
    add(settings.random_events ? Words{"with events", "mit Ereignissen"} : Words{"no events", "ohne Ereignisse"});
    add(settings.antarans ? Words{"with invaders", "mit Angreifern"} : Words{"no invaders", "ohne Angreifer"});
    return out;
}

namespace {

// "Recommended", or how many rules are others than the recommended ones of today. In a game of an older version the
// player need not have changed any of them: the list has grown since, so the page does not say "changed".
std::string rules_words(const Session& session) {
    const auto enabled = active_rule_options(session);
    std::vector<std::string> on{enabled.begin(), enabled.end()};
    // A line with a minus is no rule that is on: the mark of the original's ways, or a switch of a newer program
    // (#2540).
    std::erase_if(on, [](const std::string& id) { return id.starts_with('-'); });
    std::ranges::sort(on);
    const auto registry = sim::rule_option_registry();
    const sim::RulePreset preset = sim::detect_preset(registry, sim::RuleMode::remake, on);
    if (preset != sim::RulePreset::custom) {
        return render::utf8_to_font_text(std::string{ui::rules_preset_title(preset).in(list_language(session))});
    }
    const std::vector<std::string> usual =
        sim::preset_options(registry, sim::RuleMode::remake, sim::RulePreset::recommended);
    std::vector<std::string> other;
    std::ranges::set_symmetric_difference(on, usual, std::back_inserter(other));
    constexpr std::size_t kFew = 30;  // more than so many: it is a choice of its own
    if (other.size() > kFew) {
        return words(session, std::format("Own choice, {} on", on.size()),
                     std::format("Eigene Wahl, {} an", on.size()));
    }
    return words(session, std::format("Recommended, {} different", other.size()),
                 std::format("Empfohlen, {} anders", other.size()));
}

std::string mods_words(const Session& session) {
    if (!session.sidecar || session.sidecar->mods.empty()) {
        return words(session, "none", "keine");
    }
    const auto& mods = session.sidecar->mods;
    return mods.size() == 1 ? render::utf8_to_font_text(mods.front().id + " " + mods.front().version)
                            : std::format("{}", mods.size());
}

// The newest state of the running game in a file, as far as this program wrote or loaded it.
std::string last_save_words(const Session& session) {
    const OwnFile* newest = nullptr;
    std::filesystem::path file;
    for (const auto& [path, own] : session.own_files->files) {
        if (newest == nullptr || newest->progress < own.progress) {
            newest = &own;
            file = path;
        }
    }
    if (newest == nullptr) {
        return words(session, "not yet", "noch nicht");
    }
    constexpr std::int32_t kFirstStardate = 35000;
    const std::int32_t turn = ui::shown_turn(static_cast<std::int32_t>(newest->progress.stardate) - kFirstStardate);
    // "SAVE3" is slot 3; every other file has its name.
    const std::string name = content::to_utf8(file.stem());
    constexpr std::string_view kSlot = "SAVE";
    int slot = 0;
    const char* const last = name.data() + name.size();
    const bool numbered = is_slot_file(file) && name.starts_with(kSlot) &&
                          std::from_chars(name.data() + kSlot.size(), last, slot).ptr == last && slot > 0;
    return numbered
               ? words(session, std::format("slot {}, turn {}", slot, turn),
                       std::format("Platz {}, Spielzug {}", slot, turn))
               : words(session, std::format("{}, turn {}", name, turn), std::format("{}, Spielzug {}", name, turn));
}

// The size as on the page of a new game, and the stars, which everybody sees on the map.
std::string galaxy_words(const Session& session, const sim::TurnState& now) {
    constexpr std::array<std::size_t, sim::kGalaxySizes> kWords{480, 371, 360, 323};
    static constexpr std::array<ui::Bilingual, sim::kGalaxySizes> kSizes{
        {{"small", "klein"}, {"medium", "mittel"}, {"large", "groß"}, {"huge", "riesig"}}};
    const std::string stars =
        words(session, std::format("{} stars", now.num_stars), std::format("{} Sterne", now.num_stars));
    const auto size = static_cast<std::size_t>(now.galaxy_size);
    return size < kSizes.size()
               ? data_word(session, kWords.at(size), kSizes.at(size).en, kSizes.at(size).de) + ", " + stars
               : stars;
}

std::vector<ui::OwnFact> game_facts(const Session& session, const sim::TurnState& now) {
    constexpr std::int64_t kFirstStardate = 35000;
    const auto turn = ui::shown_turn(static_cast<std::int32_t>(now.stardate - kFirstStardate));
    const std::int64_t date = now.stardate + date_shift(session);
    const char point = session.assets && session.assets->language() != 0 ? ',' : '.';
    std::vector<ui::OwnFact> out{
        {words(session, "Turn", "Spielzug"),
         words(session, std::format("{} (stardate {}{}{})", turn, date / 10, point, date % 10),
               std::format("{} (Sternzeit {}{}{})", turn, date / 10, point, date % 10))},
    };
    if (session.campaign) {  // its maps have levels and rules of their own
        out.push_back({words(session, "Game", "Spiel"), words(session, "Campaign", "Kampagne")});
    } else {
        out.push_back({words(session, "Difficulty", "Schwierigkeit"), difficulty_word(session, now.difficulty)});
    }
    out.push_back({words(session, "Galaxy", "Galaxie"), galaxy_words(session, now)});
    out.push_back({words(session, "Rules", "Regeln"), rules_words(session)});
    out.push_back({words(session, "Mods", "Mods"), mods_words(session)});
    if (!session.door) {  // the computer that decides saves the game
        out.push_back({words(session, "Last saved", "Gespeichert"), last_save_words(session)});
    }
    return out;
}

ui::OwnWar war_of(const Session& session, const sim::TurnState& now, const sim::WarRow& row) {
    ui::OwnWar out{
        .won = row.won, .lost = row.lost, .drawn = row.drawn, .destroyed = row.destroyed, .ships_lost = row.ships_lost};
    if (row.foe == sim::kFoeMonsters) {
        out.name = words(session, "Monsters", "Monster");
    } else if (row.foe == sim::kFoeInvaders) {
        out.name = words(session, "Invaders", "Invasoren");
    } else if (const auto k = static_cast<std::size_t>(row.foe); k < session.save->players.size()) {
        out.name = shown_race(session, session.save->players[k]);  // as on the other pages, in the codes of the fonts
        out.colour = sim::empire_colour(now.players.u8(row.foe, kPlayerColour));
    } else {
        out.name = words(session, "Others", "Sonstige");
    }
    return out;
}

}  // namespace

RecordedTurn::RecordedTurn(const Session& session, sim::TurnState& before) {
    if (session.game_is_classic() || !session.save) {
        return;
    }
    records_ = session.records ? std::make_shared<sim::EmpireRecords>(*session.records)
                               : std::make_shared<sim::EmpireRecords>();
    for (const save::Seat& seat : save::living_seats(*session.save)) {
        if (seat.empire >= records_->size() || seat.empire >= before.players.count()) {
            continue;
        }
        sim::begin_record(records_->at(seat.empire), before, seat.empire,
                          settled_by_order(session, before.stardate, seat.empire));
        people_.push_back(
            {.empire = seat.empire, .scrapped = scrapped_by_order(session, before.stardate, seat.empire)});
    }
    before.counts_for_campaign = true;  // the reports the wars are counted from; they change nothing in the turn
}

void RecordedTurn::done(Session& session, const sim::TurnState& after) {
    if (!records_) {
        return;
    }
    for (const Person& person : people_) {
        sim::note_turn(records_->at(static_cast<std::size_t>(person.empire)), after, person.empire, person.scrapped);
    }
    OPENMOO2_LOG_DEBUG("app", "records of {} empires noted at stardate {}", people_.size(), after.stardate);
    session.records = std::move(records_);
    records_.reset();
}

std::vector<std::string> empire_record_lines(const Session& session) {
    return session.records ? sim::record_lines(*session.records) : std::vector<std::string>{};
}

void restore_empire_records(Session& session) {
    session.records.reset();
    if (!session.sidecar || session.sidecar->statistics.empty()) {
        return;
    }
    std::size_t odd = 0;
    session.records =
        std::make_shared<const sim::EmpireRecords>(sim::records_from_lines(session.sidecar->statistics, &odd));
    if (odd > 0) {
        OPENMOO2_LOG_WARN("app", "records of the empires: {} of {} lines are left out", odd,
                          session.sidecar->statistics.size());
    }
}

std::shared_ptr<const ui::OwnPages> own_info_pages(const Session& session, const sim::TurnState& now) {
    if (session.program_is_classic() || !session.save || session.viewer >= now.players.count()) {
        return nullptr;
    }
    sim::EmpireRecord record;
    if (session.records && session.viewer < session.records->size()) {
        record = session.records->at(session.viewer);
    }
    // The page shows this moment: the numbers as they are now, colonies founded and ships scrapped since the turn
    // began.
    const int viewer = session.viewer;
    sim::begin_record(record, now, viewer, settled_by_order(session, now.stardate, viewer));
    sim::note_turn(record, now, viewer, scrapped_by_order(session, now.stardate, viewer));

    auto out = std::make_shared<ui::OwnPages>();
    out->book = session.comforts.encyclopedia;
    out->turns = record.turns;
    out->since = ui::shown_turn(record.since.value_or(0));
    out->game = game_facts(session, now);
    const auto count = [&](std::string_view en, std::string_view de, std::int32_t n) {
        out->counts.push_back({words(session, en, de), std::format("{}", n)});
    };
    count("Colonies founded", "Kolonien gegründet", record.founded);
    count("Colonies conquered", "Kolonien erobert", record.conquered);
    count("Colonies lost", "Kolonien verloren", record.colonies_lost);
    count("Ships built", "Schiffe gebaut", record.ships_built);
    count("Ships scrapped", "Schiffe verschrottet", record.ships_scrapped);
    for (const sim::WarRow& row : record.wars) {
        out->wars.push_back(war_of(session, now, row));
    }
    return out;
}

}  // namespace openmoo2::app
