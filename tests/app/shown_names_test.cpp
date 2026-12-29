// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Where the German names of three peoples stand on the screen, and that nothing stored changes (#1051). The first test
// needs no game data; the second starts games with the player's own (MOO2_LBX_DIR, German).
#include "../../src/app/src/shown_names.hpp"

#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "../../src/app/src/campaign_boxes.hpp"
#include "../campaign/campaign_support.hpp"
#include "../test_tmp.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/german_names.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/assets.hpp"

using namespace openmoo2;

namespace {

constexpr std::size_t kRaceByte = 0x25;
const std::string kNine = "Psilonier";                // our form of race 9
const std::string kData9 = kNine.substr(0, 6) + "s";  // the data's

// A session whose data folder holds only the text archive of one language.
void open_folder(app::Session& session, const char* archive, bool on) {
    const auto dir = test::unique_root(std::string{"shown-names-"} + archive + (on ? "-on" : "-off"));
    std::filesystem::create_directories(dir);
    std::ofstream(dir / archive) << "x";
    session.files = std::make_unique<content::DataFiles>(dir);
    session.comforts.natural_names = on;
    app::open_assets(session);
}

// Two empires: the people of race 9, and a race of the player's own with the picture of race 6 and that name typed.
void add_game(app::Session& session) {
    auto game = std::make_shared<save::SaveFile>();
    game->players.resize(2);
    game->players[0].race = kData9;
    game->players[0].raw[kRaceByte] = 9;
    game->players[1].race = "Alte " + kData9;
    game->players[1].raw[kRaceByte] = 6;
    session.save = std::move(game);
}

}  // namespace

TEST_CASE("shown names: German data and the option change what is shown, never what is stored (#1051)",
          "[app][names]") {
    app::Session session;
    open_folder(session, "ESTRGERM.LBX", true);
    add_game(session);
    CHECK(app::natural_names(session));
    CHECK(app::shown_race(session, *session.save, 0) == kNine);
    CHECK(app::shown_race(session, *session.save, 1) == "Alte " + kData9);
    CHECK(app::shown_race(session, *session.save, 2).empty());
    CHECK(app::shown_race(session, *session.save, -1).empty());
    CHECK(app::shown_text(session, "Flotte von " + kData9 + " trifft Alte " + kData9 + ".") ==
          "Flotte von Psiloniern trifft Alte " + kData9 + ".");
    sim::ReportView report;
    report.allies = {kData9, "Alte " + kData9};
    app::show_names(session, report);
    CHECK(report.allies == std::vector<std::string>{kNine, "Alte " + kData9});
    sim::HallOfFame hall;
    hall.entries[0].race_name = hall.entries[1].race_name = kData9;
    hall.entries[0].race = 9;
    hall.entries[1].race = 6;  // typed
    app::show_names(session, hall);
    CHECK(hall.entries[0].race_name == kNine);
    CHECK(hall.entries[1].race_name == kData9);
    CHECK(session.save->players[0].race == kData9);

    // A star or a ruler named like a people stays as typed, in both kinds of texts, also with a planet's number
    // (#1051).
    const std::string single = kNine.substr(0, 6);
    CHECK(app::shown_text(session, single + " II: " + kData9) == kNine + " II: " + kNine);
    auto named = std::make_shared<save::SaveFile>(*session.save);
    named->stars.resize(2);
    named->stars[0].name = "Sol";
    named->stars[1].name = single;
    session.save = named;
    for (const bool utf8 : {true, false}) {
        CHECK(app::shown_text(session, single + " II, Sol: " + kData9 + ".", utf8) ==
              single + " II, Sol: " + kNine + ".");
    }
    named = std::make_shared<save::SaveFile>(*session.save);
    named->stars.clear();
    named->players[1].leader = single;
    session.save = named;
    CHECK(app::shown_text(session, single + " hasst die " + kData9) == single + " hasst die " + kNine);

    // The switch works at once.
    session.comforts.natural_names = false;
    app::use_natural_names(session);
    CHECK(app::shown_race(session, *session.save, 0) == kData9);
    CHECK(app::shown_text(session, "die " + kData9) == "die " + kData9);

    // Data of another language: never.
    app::Session english;
    open_folder(english, "ESTRINGS.LBX", true);
    add_game(english);
    CHECK_FALSE(app::natural_names(english));
    CHECK(app::shown_race(english, *english.save, 0) == kData9);
}

TEST_CASE("shown names: the story before the first map of a campaign has the natural name of an own race (#2466)",
          "[app][names][campaign]") {
    std::string json = test::with(test::small_campaign(), "\"start\": \"first\"", "\"start\": \"tale\"");
    json = test::with(std::move(json), "\"race\": 3", "\"race\": 9");
    json = test::with(std::move(json), "\"nodes\": [", R"("nodes": [
{ "id": "tale", "kind": "sequence", "title": "title", "steps": [{ "show": "text", "text": "tale.one" }], "links": [{ "to": "first" }] },)");
    campaign::PackageFiles files{{{"campaign.json", std::move(json)},
                                  {"text/en.json", test::with(test::small_texts(), "{ \"title\"",
                                                              R"({ "tale.one": "Go, {player_race}!", "title")")}}};
    const auto package = campaign::open_package(std::move(files), campaign::FilesFrom::author);
    if (!package) {
        FAIL(campaign::sentences_of(package.error()));
    }
    const campaign::Run run = campaign::start_run(**package, campaign::Level::normal, 5);
    const auto told = [&](const app::Session& session, const std::string& name) {
        const auto part = app::sequence_story(session, **package, run, {.ruler = "R", .race_name = name});
        REQUIRE(part.items.size() == 1);
        REQUIRE(part.items.front().lines.size() == 1);
        return part.items.front().lines.front().text;
    };
    for (const bool on : {true, false}) {
        CAPTURE(on);
        app::Session session;
        open_folder(session, "ESTRGERM.LBX", on);
        CHECK(told(session, kData9) == "Go, " + (on ? kNine : kData9) + "!");
        CHECK(told(session, "Alte " + kData9) == "Go, Alte " + kData9 + "!");  // typed
    }
    app::Session english;
    open_folder(english, "ESTRINGS.LBX", true);
    CHECK(told(english, kData9) == "Go, " + kData9 + "!");
}

TEST_CASE("shown names: a new game writes the same bytes with and without the German names (needs MOO2_LBX_DIR)",
          "[app][names][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    std::vector<std::vector<std::uint8_t>> files;
    for (const bool on : {false, true}) {
        new_game_walk::Menu game(dir, save::SidecarMode::modern);
        game.session.comforts.natural_names = on;
        app::use_natural_names(game.session);
        const bool german = game.session.assets->language() == 1;
        CHECK(app::natural_names(game.session) == (on && german));
        const auto shown = game.session.assets->e_strings();
        const auto stored = game.session.assets->data_e_strings();
        REQUIRE(shown.has_value());
        REQUIRE(stored.has_value());
        int changed = 0;
        for (std::size_t race = 0; race < 13; ++race) {
            const auto a = (*shown)->at(645 + race), b = (*stored)->at(645 + race);
            REQUIRE(a.has_value());
            REQUIRE(b.has_value());
            changed += *a != *b ? 1 : 0;
        }
        CHECK(changed == (on && german ? 3 : 0));
        // An own race with the picture of race 9, its name as the screen offers it.
        new_game_walk::press(game.stack, ui::Key::character, 'n');
        new_game_walk::click(game.stack, {480, 403});
        new_game_walk::press(game.stack, ui::Key::enter);
        new_game_walk::choose_custom_race(game.stack, {530, 206}, nullptr, {140, 180});
        REQUIRE(game.session.save != nullptr);
        CHECK(game.session.save->players[0].raw[kRaceByte] == 9);
        const auto bytes = save::serialize_save(*game.session.save);
        REQUIRE(bytes.has_value());
        files.emplace_back(bytes->begin(), bytes->end());
        CHECK(game.session.save->players[0].race == *(*stored)->at(645 + 9));
    }
    CHECK(files[0] == files[1]);
}
