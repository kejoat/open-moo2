// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own names of a mod on the ways the program goes itself (#2503): the end of a turn writes the log, the log is listed,
// the summary is shown, a run of turns stops, the page LOAD reads saves. Made-up data and names.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/app/src/battle_log.hpp"
#include "../../src/app/src/shown_names.hpp"
#include "../save/synthetic_save.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/load_page.hpp"
#include "openmoo2/app/run_turns.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/turn_message.hpp"
#include "openmoo2/ui/load_screen.hpp"
#include "own_names_data.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using namespace openmoo2::test::own_names;

namespace {

constexpr std::size_t kShip = 2, kRulerAt = 0x01, kRaceAt = 0x15, kNameBytes = 15;
constexpr int kPlanet = 4, kLeader = 3;
using Told = std::vector<std::pair<int, sim::Message>>;

// Writes a name into a field of a record, with zeros behind it.
void put_name(std::span<std::uint8_t> field, const std::string& name) {
    std::ranges::fill(field, std::uint8_t{0});
    std::ranges::transform(name, field.begin(), [](char c) { return static_cast<std::uint8_t>(c); });
}

// Makes empire `p` one with this ruler and this people of the data, race `picture`.
void name_empire(save::Player& p, const std::string& ruler, const std::string& race, std::uint8_t picture) {
    p.leader = ruler;
    p.race = race;
    const std::span<std::uint8_t> raw{p.raw.data(), p.raw.size()};
    put_name(raw.subspan(kRulerAt, kNameBytes), ruler);
    put_name(raw.subspan(kRaceAt, kNameBytes), race);
    p.raw[kRaceByte] = picture;
}

// Gives ship kShip of the game a name.
void name_ship(save::SaveFile& game, const std::string& name) {
    game.ships[kShip].name = name;
    put_name(std::span{game.ships[kShip].raw}.first(kNameBytes + 1), name);
}

// The game of the data as the end of a turn leaves it: empire 0 is the only human and gets these messages. `read` = no
// window waits. Leader kLeader, called `leader`, works for him and has reached a new level.
void end_turn(Data& d, const Told& told, const std::string& ship, bool read = true, const std::string& leader = {}) {
    auto game = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(game.has_value());
    game->header.header_u32_0 = save::kFormatVersion;
    game->header.stardate_x10 = 35012;
    game->header.raw[save::kStardateHighOffset] = game->header.raw[save::kStardateHighOffset + 1] = 0;
    game->header.raw[save::kDifficultyOffset] = 2;
    game->header.colony_slot_high_water = 10;
    save::set_game_mode(*game, save::GameMode::single);
    for (save::Colony& c : game->colonies) {
        c.owner = c.raw[0] = save::kColonyFreeOwner;
    }
    for (std::size_t p = 0; p < game->players.size(); ++p) {
        game->players[p].raw[save::kSeatEliminatedOffset] = p < 2 ? 0 : 1;
        game->players[p].raw[save::kSeatControlOffset] = p == 0 ? save::kHumanControl : 0;
        game->players[p].raw[0x89F] = 0;  // a government the tables know
    }
    name_empire(game->players[0], "Me", "Reds", 5);
    name_empire(game->players[1], "You", "Folk7", 7);
    name_ship(*game, ship);
    game->ships[kShip].raw[0x10] = 0;                                 // the smallest hull
    game->ships[kShip].raw[0x5E] = game->ships[kShip].raw[0x5F] = 0;  // that cost nothing
    game->tail[save::kReportsDoneOffset - save::kTailOffset] = read ? 0xFF : 0;
    game->tail[save::kSpyReportCountOffset - save::kTailOffset] = 0;
    game->tail[save::kSpyReportCountOffset - save::kTailOffset + 1] = 0;
    if (!leader.empty()) {
        constexpr std::size_t kRecord = 0x3B, kKind = 0x23, kPlace = 0x35, kLevel = 0x38, kStatus = 0x39, kFor = 0x3A;
        const auto record =
            std::span{game->star_gap}.subspan(save::kLeaderOffset - save::kStarGapOffset + kLeader * kRecord, kRecord);
        std::ranges::fill(record, std::uint8_t{0});
        put_name(record.first(kNameBytes), leader);
        record[kKind] = 0;
        record[kPlace] = record[kPlace + 1] = 0xFF;
        record[kLevel] = 1;
        record[kStatus] = 0;  // on duty
        record[kFor] = 0;
    }
    save::share_message_queue(*game, *game);
    save::write_queued_messages(*game, told);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    app::Session& s = d.session;
    s.rules = std::make_shared<content::GameRules>(std::move(*rules));
    s.save = std::make_shared<save::SaveFile>(std::move(*game));
    s.comforts = ComfortFeatures{};
    app::use_natural_names(s);  // only with German data
    s.viewer = 0;
}

// The messages: a building or the ship is finished, the ship is given up on its way, two empires have made peace.
sim::Message built(int building) {
    return sim::colony_message(sim::ColonyNote::produced, kPlanet).w(4, building).w(6, -1);
}
sim::Message ship_built() {
    return sim::colony_message(sim::ColonyNote::produced, kPlanet).w(4, -100 - static_cast<int>(kShip)).w(6, -1);
}
sim::Message ship_gone() {
    constexpr int kNoStar = 500;
    return sim::make_message(sim::MessageKind::ship_scrapped).w(2, kNoStar).w(6, static_cast<int>(kShip));
}
sim::Message peace() {
    sim::Message m;
    m.kind = 1;
    return m.w(2, 0).w(4, 1);
}

// The texts the window of the log lists, the oldest first.
std::vector<std::string> listed(app::Session& s) {
    std::vector<std::string> out;
    for (const TurnEvent& e : app::listed_messages(s)) {
        out.insert(out.begin(), e.text);
    }
    return out;
}

// The part of a line behind the name of the colony.
std::string behind_place(const std::string& line) {
    const std::size_t at = line.find(": ");
    return at == std::string::npos ? line : line.substr(at + 2);
}

// The only text of the log with these words in it.
std::string with_words(const std::vector<std::string>& texts, std::string_view words) {
    const auto has = [&](const std::string& t) { return t.find(words) != std::string::npos; };
    REQUIRE(std::ranges::count_if(texts, has) == 1);
    return *std::ranges::find_if(texts, has);
}

const ui::Assets::OwnNames kOwn{.things = {{kBuilding7, "Yard"}, {kBuilding8, "Torch"}},
                                .races = {{5, "Blues"}, {9, "Greens"}}};

}  // namespace

TEST_CASE("own names: a ship keeps the name its player gave it in the log of a turn, whatever it is (#2503)",
          "[app][mods][names][log]") {
    const std::string single = kNatural9.substr(0, 6), plural = single + "s";
    for (const bool german : {false, true}) {
        for (const std::string& name :
             {std::string{"Lamp"}, std::string{"*Lamp*"}, std::string{"(Lamp)"}, std::string{"Lamp 5"},
              std::string{"The Reds"}, std::string{"Hope"}, plural, "*" + plural + "*", single, kNatural9}) {
            INFO(name << (german ? ", German data" : ""));
            Data d(german);
            app::Session& s = d.session;
            end_turn(d, {{0, ship_built()}, {0, ship_gone()}}, name);
            s.assets->set_own_names(kOwn);
            app::record_turn_events(s);
            // The save has the names of the data.
            CHECK(std::ranges::any_of(s.log.events(), [&](const TurnEvent& e) {
                return behind_place(e.text) == name + " is ready beside a Lamp.";
            }));
            // The ship is gone, the game was saved and loaded.
            auto later = std::make_shared<save::SaveFile>(*s.save);
            name_ship(*later, "");
            later->ships[kShip].mode = save::kShipFreeMode;
            s.save = std::move(later);
            s.log = MessageLog::from_lines(s.log.to_lines(), kLogLimitDefault);
            // The line keeps the name of its ship wherever it stands, also where it means the thing.
            const std::string thing = name == "Lamp" ? "Lamp" : "Torch";
            CHECK(behind_place(with_words(listed(s), "is ready")) == name + " is ready beside a " + thing + ".");
            CHECK(with_words(listed(s), "burns") == "n542 " + name + ", 0 BC, burns like a " + thing + ".");
            s.assets->set_own_names({});
            CHECK(behind_place(with_words(listed(s), "is ready")) == name + " is ready beside a Lamp.");
        }
    }
}

TEST_CASE("message log: a long word of the data that may be parted has no gap, one of an older log is closed (#2643)",
          "[app][log][names]") {
    Data d(true);
    app::Session& s = d.session;
    end_turn(d, {{0, built(12)}}, "Hope");
    app::record_turn_events(s);
    CHECK(behind_place(with_words(listed(s), "is built")) == "a Windmill is built.");
    s.log = MessageLog::from_lines(s.log.to_lines(), kLogLimitDefault);
    CHECK(behind_place(with_words(listed(s), "is built")) == "a Windmill is built.");
    // As a program of before has saved it. Only the whole name is closed, and not what is a name itself.
    s.log.clear();
    s.log.add({.kind = EventKind::colony, .turn = 1, .text = "A Wind mill, no Wind  mill, Wind mills or Water wheel."});
    CHECK(listed(s) == std::vector<std::string>{"A Windmill, no Wind  mill, Wind mills or Water wheel."});
    s.assets->set_own_names({.things = {{kBuilding12, "Sail"}}, .races = {}});
    CHECK(listed(s) == std::vector<std::string>{"A Sail, no Wind  mill, Wind mills or Water wheel."});
}

TEST_CASE("own names: a run of turns that stops for a ship calls it by its name (#2503)", "[app][mods][names][log]") {
    Data d;
    app::Session& s = d.session;
    end_turn(d, {{0, ship_gone()}}, "Lamp 5");
    s.assets->set_own_names(kOwn);
    s.comforts.run_turns = true;
    s.run.active = true;
    s.run.limit = 10;
    s.run.done = 1;
    app::record_turn_events(s);
    CHECK_FALSE(app::run_after_turn(s, true));
    CHECK(s.run.note_english == "Run stopped after 1 turn: n542 Lamp 5, 0 BC, burns like a Torch.");
}

TEST_CASE("own names: a star that gets another name keeps the old one in the lines of before (#2503)",
          "[app][mods][names][log]") {
    Data d;
    app::Session& s = d.session;
    end_turn(d, {}, "Hope");
    constexpr std::size_t kStar = 6;
    const auto call_star = [&s](const std::string& name) {
        auto next = std::make_shared<save::SaveFile>(*s.save);
        next->stars[kStar].name = name;
        s.save = std::move(next);
    };
    call_star("Lamp");
    // Without a mod: it may come later. A battle writes its line itself.
    s.news_events = {{.kind = EventKind::event, .text = "A comet hits Lamp."}};
    app::record_turn_events(s);
    auto tables = save::to_economy_state(*s.save, "s.gam");
    REQUIRE(tables.has_value());
    app::BattleQuestion q;
    q.kind = app::BattleQuestion::Kind::attacked;
    q.tables = &*tables;
    q.star = static_cast<int>(kStar);
    q.attacker = 1;
    q.defender = 0;
    app::log_battle(s, q, *s.save, "Lamp");
    s.log = MessageLog::from_lines(s.log.to_lines(), kLogLimitDefault);
    call_star("Home");
    s.assets->set_own_names(kOwn);
    CHECK(with_words(listed(s), "comet") == "A comet hits Lamp.");
    CHECK(with_words(listed(s), "attacked") == "You are attacked at Lamp by Folk7.");
    // A line of a program before has no names with it: it shows as it did.
    s.log.clear();
    s.log.add({.kind = EventKind::event, .turn = 1, .text = "A comet hits Lamp."});
    CHECK(listed(s) == std::vector<std::string>{"A comet hits Torch."});
}

TEST_CASE("own names: two buildings swap their names, and window and log of a turn say the same (#2503)",
          "[app][mods][names][log]") {
    Data d;
    app::Session& s = d.session;
    end_turn(d, {{0, built(7)}}, "Hope");
    s.assets->set_own_names({.things = {{kBuilding7, "Lamp"}, {kBuilding8, "Mill"}}, .races = {}});
    app::record_turn_events(s);
    CHECK(behind_place(with_words(listed(s), "is built")) == "a Lamp is built.");
    const auto state = save::to_turn_state(*s.save, "s.gam");
    REQUIRE(state.has_value());
    const auto rows = app::summary_rows(s, *state);
    REQUIRE(rows.has_value());
    REQUIRE(rows->size() == 1);
    CHECK(behind_place(rows->front().text) == "a Lamp is built.");
    s.assets->set_own_names({});
    CHECK(behind_place(with_words(listed(s), "is built")) == "a Mill is built.");
}

TEST_CASE("own names: the summary of a turn and its log call a people as the mod does (#2503)",
          "[app][mods][names][log]") {
    Data d;
    app::Session& s = d.session;
    end_turn(d, {{0, peace()}}, "Hope");
    const auto told = [&s] {
        const auto state = save::to_turn_state(*s.save, "s.gam");
        REQUIRE(state.has_value());
        const auto rows = app::summary_rows(s, *state);
        REQUIRE(rows.has_value());
        REQUIRE(rows->size() == 1);
        return rows->front().text;
    };
    CHECK(told() == "Reds and Folk7 are at peace.");
    s.assets->set_own_names(kOwn);
    CHECK(told() == "Blues and Folk7 are at peace.");
    app::record_turn_events(s);
    REQUIRE(s.log.size() == 1);
    CHECK(s.log.events().front().text == "Reds and Folk7 are at peace.");
    CHECK(listed(s) == std::vector<std::string>{"Blues and Folk7 are at peace."});
    // Written without the mod: the name of the data is no given one.
    s.log.clear();
    s.assets->set_own_names({});
    app::record_turn_events(s);
    REQUIRE(s.log.size() == 1);
    CHECK(s.log.events().front().typed.empty());
    s.assets->set_own_names(kOwn);
    CHECK(listed(s) == std::vector<std::string>{"Blues and Folk7 are at peace."});
}

TEST_CASE(
    "own names: a leader called like a thing keeps the name in the log and in the boxes, a ship stops no box "
    "(#2503)",
    "[app][mods][names][log]") {
    Data d;
    app::Session& s = d.session;
    end_turn(d, {}, "Mill", false, "Lamp");
    auto flying = std::make_shared<save::SaveFile>(*s.save);
    save::Ship& ship = flying->ships[kShip];  // in orbit, so the game has a ship "Mill"
    ship.owner = 0;
    ship.mode = 0;
    ship.star_or_trip = 0;
    ship.x = flying->stars[0].x;
    ship.y = flying->stars[0].y;
    s.save = std::move(flying);
    // A mod that is on already while the turn ends: nothing of it gets into the log. Two names are swapped.
    s.assets->set_own_names(
        {.things = {{kBuilding7, "Drum"}, {kBuilding9, "Mill"}, {kBuilding8, "Torch"}}, .races = {}});
    s.pending_reports = {"The colony is lost. Your leader Lamp died there.", "A Mill is on its way."};
    app::record_turn_events(s);
    std::vector<std::string> stored;
    for (const TurnEvent& e : s.log.events()) {
        stored.push_back(e.text);
    }
    const std::string line = with_words(stored, "now has a");
    REQUIRE(line.size() > 4);
    CHECK(line.substr(4) == " Lamp now has a Mill");  // the rank stands before the name
    CHECK(with_words(listed(s), "now has a") == line.substr(0, line.size() - 4) + "Drum");
    CHECK(with_words(listed(s), "died there") == s.pending_reports[0]);
    CHECK(with_words(listed(s), "on its way") == "A Drum is on its way.");
    CHECK(app::with_own_names(s, s.pending_reports[0], false) == s.pending_reports[0]);
    CHECK(app::with_own_names(s, s.pending_reports[1], false) == "A Drum is on its way.");
}

TEST_CASE("own names: the page LOAD calls the people as the mod does and never the ruler (#2503)",
          "[app][mods][names][load-page]") {
    Data d;  // outlives the game that reads it
    test::saves::Game g = test::saves::running_game("openmoo2-own-load", save::SidecarMode::modern);
    g.options.headless = true;
    fs::create_directories(g.root);
    save::SaveFile game = test::saves::synthetic_game(7, 35001);
    for (std::size_t p = 0; p < game.players.size(); ++p) {
        game.players[p].raw[save::kSeatEliminatedOffset] = p < 2 ? 0 : 1;
        game.players[p].raw[save::kSeatControlOffset] = p == 0 ? save::kHumanControl : 0;
    }
    name_empire(game.players[0], "Mill", "Reds", 5);
    name_empire(game.players[1], "You", "Folk7", 7);
    REQUIRE(save::write_original_save_file(g.root / "SAVE1.GAM", game).has_value());
    REQUIRE(save::write_original_save_file(g.root / "KEPT1.GAM", game).has_value());
    g.session.assets = std::move(d.session.assets);
    g.session.files = std::move(d.session.files);
    const auto names = [&g] {
        const auto host = app::make_load_host(g.options, g.session, false, true);
        std::vector<std::string> out;
        for (const ui::LoadGame& played : host->games().games) {
            const std::string& people = played.lines.at(1);  // "Reds, no empire met yet"
            out.push_back(played.title + ": " + people.substr(0, people.find(',')));
        }
        const auto places = host->places();
        const auto kept = std::ranges::find(places, "Backups", &ui::LoadPlace::title);
        REQUIRE(kept != places.end());
        (void)host->take_place(static_cast<std::size_t>(kept - places.begin()));
        for (const ui::LoadLine& line : host->saves().lines) {
            out.push_back(line.row.name);
        }
        return out;
    };
    CHECK(names() == std::vector<std::string>{"Mill: Reds", "Mill, Reds"});
    g.session.assets->set_own_names(kOwn);
    CHECK(names() == std::vector<std::string>{"Mill: Blues", "Mill, Blues"});
    g.session.assets.reset();
    g.session.files.reset();
}
