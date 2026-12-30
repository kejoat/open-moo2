// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The records of the people's empires in whole games (#2416): every turn end adds to them, everybody has only his own,
// also at another computer, the save keeps them, Classic notes nothing, and the turns are the same with and without.
// Made-up data.
#include "openmoo2/app/empire_records.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/player_copy.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/sim/empire_record.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "running_game.hpp"
#include "two_tables.hpp"

using two_tables::TwoTables;

namespace {

// The section of the records in a file: its tag and its size stand in front of the lines.
bool has_records(const std::vector<std::uint8_t>& bytes, const std::vector<std::string>& lines) {
    std::size_t size = 0;
    for (const std::string& line : lines) {
        size += line.size() + 1;
    }
    std::string head{"stat"};
    for (unsigned shift = 0; shift < 32; shift += 8) {
        head += static_cast<char>(static_cast<unsigned char>(size >> shift));
    }
    return std::ranges::search(bytes, head, {}, [](std::uint8_t b) { return static_cast<char>(b); }).size() ==
           head.size();
}

// A program with a new game of two people and three computer players, in either mode.
std::unique_ptr<app::Session> game_in(save::SidecarMode mode, const std::string& name) {
    auto s = two_tables::program(test::make_galaxy_data(name), two_tables::game_of(2));
    s->game_mode = mode;
    s->program_mode = mode;
    s->sidecar->mode = mode;
    if (mode == save::SidecarMode::classic) {
        s->sidecar->options.clear();
    }
    s->viewer = 0;
    return s;
}

}  // namespace

TEST_CASE("empire records: two people, one of them elsewhere, each with his own (#2416)",
          "[app][record][hotseat][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-records");
    TwoTables t(data, 2, {1});
    CHECK_FALSE(t.host->records);
    constexpr int kTurns = 6;
    int played = 0;
    for (; played < kTurns && !t.over(); ++played) {
        t.turn(played);
    }
    REQUIRE(played > 2);
    REQUIRE(t.host->records);
    REQUIRE(t.one->records);
    CHECK(*t.host->records == *t.one->records);  // it does not matter where they sit
    const sim::EmpireRecords& all = *t.host->records;
    for (std::size_t e = 0; e < all.size(); ++e) {
        CAPTURE(e);
        CHECK(all[e].empty() == (e >= 2));  // of the computer players nothing is noted
    }
    REQUIRE(all[1].turns.size() == static_cast<std::size_t>(played) + 1);  // the beginning and every turn
    CHECK(all[1].since == all[1].turns.front().turn);
    CHECK(all[1].turns.back() == sim::turn_numbers(two_tables::state_of(*t.host->save), 1));

    // At the other computer: his own record without the planets' numbers, and nothing of the other person.
    if (!t.over()) {
        t.sit(0);
        t.end_seat(0);
        t.sit(1);
        const app::Session& guest = *t.guests.at(1);
        REQUIRE(guest.records);
        CHECK(guest.records->at(0).empty());
        sim::EmpireRecord mine = all[1];
        CHECK_FALSE(mine.planets.empty());
        mine.planets.clear();
        mine.has_planets = false;
        CHECK(guest.records->at(1) == mine);
        // Both pages show him the same as at one computer, but for the save, which lies elsewhere.
        const auto far = app::own_info_pages(guest, two_tables::state_of(*guest.save));
        REQUIRE(far);
        CHECK(far->turns.size() == mine.turns.size());
        CHECK(far->turns.back() == sim::turn_numbers(two_tables::state_of(*guest.save), 1));
    }
    const auto his = save::copy_sidecar_for(app::make_sidecar(*t.host), *t.host->save, 1).statistics;
    CHECK_FALSE(his.empty());
    CHECK(std::ranges::count_if(his, [](const std::string& line) { return line.starts_with('@'); }) == 1);
    CHECK(std::ranges::none_of(his, sim::is_planets_line));

    // The save.
    const save::Sidecar beside = app::make_sidecar(*t.host);
    const auto bytes = app::copy_to_bytes(*t.host->save, beside);
    REQUIRE(bytes.has_value());
    CHECK(has_records(*bytes, beside.statistics));
    const auto read = app::copy_from_bytes(*bytes);
    REQUIRE(read.has_value());
    app::Session loaded;
    loaded.sidecar = read->beside;
    app::restore_empire_records(loaded);
    REQUIRE(loaded.records);
    CHECK(*loaded.records == all);
    t.host->forget_game();
    CHECK_FALSE(t.host->records);
}

TEST_CASE("empire records: a game of the Remake begins them with the first turn, Classic never (#2416)",
          "[app][record][classic]") {
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        const bool remake = mode == save::SidecarMode::modern;
        CAPTURE(remake);
        const auto g = game_in(mode, remake ? "openmoo2-record-remake" : "openmoo2-record-classic");
        // Before the first turn the pages show this moment, and nothing is saved for it.
        CHECK_FALSE(g->records);
        const std::int32_t begin = static_cast<std::int32_t>(save::full_stardate(*g->save)) - 35000;
        const auto first = app::own_info_pages(*g, two_tables::state_of(*g->save));
        CHECK((first != nullptr) == remake);
        if (first) {
            CHECK(first->turns.size() == 1);
            CHECK(first->since == ui::shown_turn(begin));
            CHECK(first->wars.empty());
            CHECK(first->game.size() == 6);
        }
        CHECK(app::make_sidecar(*g).statistics.empty());
        for (int turn = 0; turn < 3; ++turn) {
            const std::string error = app::end_turn(*g);
            INFO(error);
            REQUIRE(error.empty());
        }
        CHECK((g->records != nullptr) == remake);
        CHECK(app::make_sidecar(*g).statistics.empty() != remake);
        if (remake) {
            const sim::EmpireRecord& r = g->records->at(0);
            CHECK(r.turns.size() == 4);
            CHECK(r.since == begin);
        }
    }
}

TEST_CASE("empire records: scrapped ships are counted once and only when the order stands (#2416)",
          "[app][record][undo]") {
    const auto g = game_in(save::SidecarMode::modern, "openmoo2-record-scrap");
    REQUIRE(app::end_turn(*g).empty());
    const auto scrapped = [&g] {
        const auto shown = app::own_info_pages(*g, two_tables::state_of(*g->save));
        REQUIRE(shown);
        return shown->counts.back().value;
    };
    CHECK(scrapped() == "0");
    const auto date = std::to_string(save::full_stardate(*g->save));
    const auto journal = g->journal.size();
    g->journal.push_back(date + " scrap 0 4 17");
    g->journal.push_back(date + " + 18 19");     // the same order goes on
    g->journal.push_back(date + " scrap 10 5");  // of another empire
    g->journal.push_back("35000 scrap 0 6");     // of an older turn
    CHECK(scrapped() == "4");
    g->journal.resize(journal);  // taken back
    CHECK(scrapped() == "0");
    g->journal.push_back(date + " scrap 0 4 17");
    REQUIRE(app::end_turn(*g).empty());
    CHECK(g->records->at(0).ships_scrapped == 2);
    CHECK(scrapped() == "2");
}

TEST_CASE("empire records: a load that fails leaves the running game its records (#2416)", "[app][record][slots]") {
    auto g = test::saves::running_game("openmoo2-record-late", save::SidecarMode::modern);
    sim::EmpireRecords some;
    some[0].since = 3;
    some[0].turns = {{.turn = 3, .income = 5}};
    g.session.records = std::make_shared<const sim::EmpireRecords>(some);
    const auto before = g.session.records;
    fs::create_directories(g.root);
    const fs::path file = g.root / "SAVE3.GAM";
    REQUIRE(save::write_original_save_file(file, test::saves::synthetic_game(21, 35040)).has_value());
    // It can be read and takes the place of the running game, but then its map cannot be drawn.
    g.session.assets.reset();
    g.session.files = std::make_unique<content::DataFiles>(g.data);
    test::rename_when_free(g.data / "BUFFER0.LBX", g.data / "away");
    const auto loaded = app::load_game(g.options, g.session, file);
    test::rename_when_free(g.data / "away", g.data / "BUFFER0.LBX");
    REQUIRE_FALSE(loaded.has_value());
    CHECK(g.session.records == before);
    CHECK_FALSE(app::make_sidecar(g.session).statistics.empty());  // the next save still has them
}

// The recommended rules grow with the versions, and an old game goes on without the new ones: nobody has changed them.
TEST_CASE("empire records: a game with other rules than today's recommended ones says different, not changed (#2416)",
          "[app][record]") {
    const auto g = game_in(save::SidecarMode::modern, "openmoo2-record-rules");
    std::vector<std::string> rules =
        sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
    std::erase_if(rules, [](const std::string& id) {
        return id == "fix.diplomacy.council_memory" || id == "fix.combat.keep_target";
    });
    sim::EmpireRecords some;
    some[0].since = 0;
    g->records = std::make_shared<const sim::EmpireRecords>(some);
    const auto shown = [&](const std::vector<std::string>& options, Language language) {
        g->sidecar->options = options;
        g->language = language;
        g->assets.reset();  // else the pages speak the language of the data
        const auto pages = app::own_info_pages(*g, two_tables::state_of(*g->save));
        REQUIRE(pages);
        const auto line =
            std::ranges::find(pages->game, language == Language::german ? "Regeln" : "Rules", &ui::OwnFact::label);
        REQUIRE(line != pages->game.end());
        return line->value;
    };
    CHECK(shown(rules, Language::english) == "Recommended, 2 different");
    CHECK(shown(rules, Language::german) == "Empfohlen, 2 anders");
    rules.insert(rules.end(), {"fix.diplomacy.council_memory", "fix.combat.keep_target"});
    CHECK(shown(rules, Language::english) == "Recommended");
    // A new game's save also has the mark of the original's ways, which is no rule (#2540).
    rules.emplace_back(sim::kOriginalWays);
    rules.emplace_back("-opt.of.a.newer.program");
    CHECK(shown(rules, Language::english) == "Recommended");
}

TEST_CASE("empire records: a colony founded by order in the first turn of a record counts (#2541)", "[app][record]") {
    const auto g = game_in(save::SidecarMode::modern, "openmoo2-record-first");
    const sim::TurnState now = two_tables::state_of(*g->save);
    int planet = -1;  // one the first person holds: as if it had just been settled
    for (int c = 0; c < now.num_colonies && planet < 0; ++c) {
        planet = now.colonies.i8(c, 0) == 0 ? now.colonies.i16(c, 2) : -1;
    }
    REQUIRE(planet >= 0);
    const auto founded = [&] {
        const auto shown = app::own_info_pages(*g, two_tables::state_of(*g->save));
        REQUIRE(shown);
        return shown->counts.front().value;
    };
    CHECK(founded() == "0");
    const auto date = std::to_string(save::full_stardate(*g->save));
    g->journal.push_back(date + " found 1 7 " + std::to_string(planet));  // another empire's order
    g->journal.push_back("35000 found 0 7 " + std::to_string(planet));    // of an older turn
    CHECK(founded() == "0");
    g->journal.push_back(date + " found 0 7 " + std::to_string(planet));
    CHECK(founded() == "1");
    REQUIRE(app::end_turn(*g).empty());
    CHECK(g->records->at(0).founded == 1);
    CHECK(founded() == "1");
}

TEST_CASE("empire records: the pages know whether the encyclopedia is on (#2415)", "[app][record]") {
    const auto g = game_in(save::SidecarMode::modern, "openmoo2-record-book");
    for (const bool book : {true, false}) {
        CAPTURE(book);
        g->comforts.encyclopedia = book;
        const auto shown = app::own_info_pages(*g, two_tables::state_of(*g->save));
        REQUIRE(shown);
        CHECK(shown->book == book);
    }
}

TEST_CASE("empire records: an opponent has the name of the other pages, in the letters of the fonts (#2416)",
          "[app][record]") {
    const auto g = game_in(save::SidecarMode::modern, "openmoo2-record-name");
    const std::string race{'K', '\x84', 'f', 'e', 'r'};  // a race of one's own with an umlaut, as a save holds it
    auto game = std::make_shared<save::SaveFile>(*g->save);
    game->players[1].race = race;
    g->save = game;
    sim::EmpireRecords some;
    some[0].since = 0;
    some[0].wars = {{.foe = 1, .won = 2}};
    g->records = std::make_shared<const sim::EmpireRecords>(some);
    const auto shown = app::own_info_pages(*g, two_tables::state_of(*g->save));
    REQUIRE(shown);
    REQUIRE(shown->wars.size() == 1);
    CHECK(shown->wars[0].name == race);
}

TEST_CASE("empire records: the page counts no colonies of turns an older program played (#2485)", "[app][record]") {
    const auto g = game_in(save::SidecarMode::modern, "openmoo2-record-gap");
    REQUIRE(app::end_turn(*g).empty());
    const auto whole = g->records;
    REQUIRE_FALSE(whole->at(0).planets.empty());
    // The page with a record noted so many turns ago, when the empire had none of its planets of now.
    const auto founded = [&](int ago) {
        auto some = std::make_shared<sim::EmpireRecords>(*whole);
        some->at(0).planets.clear();
        some->at(0).turns = {whole->at(0).turns.back()};
        some->at(0).turns[0].turn -= ago;
        g->records = some;
        const auto shown = app::own_info_pages(*g, two_tables::state_of(*g->save));
        REQUIRE(shown);
        return shown->counts.front().value;
    };
    CHECK(founded(0) == std::to_string(whole->at(0).planets.size()));  // got in the turn that goes on
    CHECK(founded(1) == "0");
}

TEST_CASE("empire records: This Game speaks the language of the game data, not that of the program (#2487)",
          "[app][record]") {
    const auto g = game_in(save::SidecarMode::modern, "openmoo2-record-language");
    REQUIRE(g->assets);
    REQUIRE(g->assets->language() == 0);  // English data
    g->language = Language::german;
    const auto shown = app::own_info_pages(*g, two_tables::state_of(*g->save));
    REQUIRE(shown);
    CHECK(shown->game.front().label == "Turn");
    CHECK(shown->counts.front().label == "Colonies founded");
    const auto rules = std::ranges::find(shown->game, "Rules", &ui::OwnFact::label);
    REQUIRE(rules != shown->game.end());
    CHECK(rules->value == "Recommended");
}

// The real screen over the player's data, English and German, with the program set to the other language.
TEST_CASE(
    "information screen: one language and a menu that follows the encyclopedia's switch (#2487, needs MOO2_LBX_DIR)",
    "[app][record][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto g = two_tables::program(content::from_utf8(data), two_tables::game_of(2));
    g->viewer = 0;
    const bool german = g->assets->language() == 1;
    sim::EmpireRecords some;
    some[0].since = 0;
    some[0].wars = {{.foe = sim::kFoeInvaders, .won = 2}, {.foe = sim::kFoeUnknown, .lost = 1}};
    g->records = std::make_shared<const sim::EmpireRecords>(some);
    for (const Language program :
         {german ? Language::english : Language::german, german ? Language::german : Language::english}) {
        CAPTURE(german, program == Language::german);
        g->language = program;
        g->comforts.encyclopedia = true;
        auto opened = app::open_info_screen(*g, static_cast<int>(ui::InfoPage::game_wars));
        INFO((opened ? std::string{} : opened.error()));
        REQUIRE(opened);
        const auto& screen = dynamic_cast<const ui::InfoScreen&>(**opened);
        const auto own = screen.state().own;
        REQUIRE(own);
        CHECK(own->game.front().label == (german ? "Spielzug" : "Turn"));
        CHECK(own->game.back().label == (german ? "Gespeichert" : "Last saved"));
        CHECK(own->counts.back().label == (german ? "Schiffe verschrottet" : "Ships scrapped"));
        REQUIRE(own->wars.size() == 2);
        CHECK(own->wars[0].name == (german ? "Invasoren" : "Invaders"));
        CHECK(own->wars[1].name == (german ? "Sonstige" : "Others"));
        // The settings over the open screen: the menu follows with the next move of the pointer, both ways.
        ui::InputEvent move;
        move.type = ui::InputEvent::Type::mouse_move;
        move.pos = {400, 300};
        ui::InputEvent click = move;
        click.type = ui::InputEvent::Type::mouse_down;
        click.button = ui::MouseButton::left;
        click.pos = {100, 90};  // the second button
        (void)(*opened)->handle(click);
        CHECK(screen.state().page == ui::InfoPage::over_time);
        g->comforts.encyclopedia = false;
        (void)(*opened)->handle(move);
        (void)(*opened)->handle(click);
        CHECK(screen.state().page == ui::InfoPage::technology);
        g->comforts.encyclopedia = true;
        (void)(*opened)->handle(move);
        CHECK(screen.state().page == ui::InfoPage::over_time);
    }
}
