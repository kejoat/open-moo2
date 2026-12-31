// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own names of a mod in the texts of the game and for peoples (#2503): what is shown has them, what is stored has those
// of the data, a typed name stays, and each text is read once. Made-up data and names.
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/campaign_boxes.hpp"
#include "../../src/app/src/shown_names.hpp"
#include "../campaign/campaign_support.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/summary_messages.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/council_screen.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "own_names_data.hpp"

using namespace openmoo2;
using namespace openmoo2::test::own_names;

TEST_CASE("own names: the texts and help pages of the game have them, the ones for a save do not (#2503)",
          "[app][mods][names]") {
    Data d;
    ui::Assets& a = *d.session.assets;
    const auto plain = a.e_strings();
    CHECK(plain->get() == a.data_e_strings()->get());  // without a mod the very same table
    a.set_own_names({.things = {{kBuilding7, "Yard"}, {kTechnology40, "Gear"}}, .races = {{5, "Blues"}}});
    CHECK(d.e(10) == "%s has no Yard for the Blues");
    CHECK(d.h(11) == "a Lamp or a Yard");
    CHECK(d.e(kRaceName + 5) == "Blues");
    CHECK(std::string{*(*a.data_e_strings())->at(10)} == "%s has no Mill for the Reds");
    CHECK(std::string{*(*a.data_h_strings())->at(11)} == "a Lamp or a Mill");
    // The page of a technology has its name, however the data spell the title.
    const auto page = a.help_record(40);
    REQUIRE(page);
    CHECK(page->title == "Gear");
    CHECK(page->data_title == "Whele");
    CHECK(page->text == "The Gear drives a Yard.");
    CHECK(a.help_record(240)->title == "Yard");
    CHECK(a.help_record(240)->text == "A Yard needs a Lamp.");
    CHECK(a.own_text("The mill and the Mill.") == "The mill and the Yard.");
    a.set_own_names({.things = {}, .races = {{7, "Blues"}}});
    const auto people = a.help_record(637);
    REQUIRE(people);
    CHECK(people->title == "Blues");
    CHECK(people->text == "Blues, Blues and Blues.");
    CHECK(a.names_something("Folk7en"));  // protect a star or ruler with that name
    const std::vector<std::string> keep{"Folk7en"};
    CHECK(a.own_text("Folk7en", keep) == "Folk7en");
    for (const bool utf8 : {false, true}) {
        CHECK(a.own_text("Folk7s, Folk7en, Folk7sExtra, OldFolk7s, folk7s", {}, utf8) ==
              "Blues, Blues, Folk7sExtra, OldFolk7s, folk7s");
    }
    // The last technologies are called by plain words of the data, which stay in every text.
    a.set_own_names({.things = {{83 + 204, "Gear"}}, .races = {}});
    CHECK(a.own_text("n287 types") == "n287 types");
    CHECK((**a.shown_tech_names())[83 + 204] == "Gear");
    // Taken away again: the data's.
    a.set_own_names({});
    CHECK(d.e(10) == "%s has no Mill for the Reds");
    CHECK(a.e_strings()->get() == plain->get());
    // Classic takes none.
    ui::Assets classic(*d.session.files, true);
    classic.set_own_names({.things = {{kBuilding7, "Yard"}}, .races = {{5, "Blues"}, {7, "Golds"}}});
    CHECK(classic.own_names().empty());
    CHECK(classic.help_record(240)->title == "Mill");
    CHECK(classic.help_record(637)->title == "Folk7en");
    CHECK(classic.help_record(637)->text == "Folk7, Folk7s and Folk7en.");
}

TEST_CASE("own names: two things swap their names, and a text of the log is read once (#2503)", "[app][mods][names]") {
    Data d;
    d.session.assets->set_own_names({.things = {{kBuilding7, "Lamp"}, {kBuilding8, "Mill"}}, .races = {}});
    CHECK(d.h(11) == "a Mill or a Lamp");
    CHECK(app::shown_text(d.session, "The Mill burns, the Lamp shines.") == "The Lamp burns, the Mill shines.");
    CHECK(app::with_own_names(d.session, "The Mill burns.", false) == "The Lamp burns.");
    // What may wait in a save is only changed when it is shown.
    CHECK(app::waiting_text(d.session, "The Mill burns.") == "The Mill burns.");
}

TEST_CASE("own names: the log of a save has the names of the data, the window of the turn the own ones (#2503)",
          "[app][mods][names]") {
    using Kind = sim::SummaryValue::Kind;
    Data d;
    ui::Assets& a = *d.session.assets;
    const std::vector<sim::SummaryMessage> built{
        {.parts = {{kBuiltText, {{.kind = Kind::name, .name = "Sol"}, {.kind = Kind::building, .value = 7}}}}}};
    // Two buildings swap their names: a line that had the own one would be turned back when it is shown.
    a.set_own_names({.things = {{kBuilding7, "Lamp"}, {kBuilding8, "Mill"}}, .races = {}});
    const auto window = ui::summary_texts(a, built);
    const auto log = ui::summary_texts(a, built, true);
    REQUIRE(window);
    REQUIRE(log);
    CHECK(window->front() == "Sol: a Lamp is built.");
    CHECK(log->front() == "Sol: a Mill is built.");
    CHECK(app::shown_text(d.session, log->front()) == window->front());
    a.set_own_names({});
    CHECK(app::shown_text(d.session, log->front()) == "Sol: a Mill is built.");
}

TEST_CASE("own names: a ship that is called like a thing keeps its name in the log, also when it is gone (#2503)",
          "[app][mods][names]") {
    Data d;
    app::Session& s = d.session;
    s.assets->set_own_names({.things = {{kBuilding7, "Yard"}, {kBuilding8, "Torch"}}, .races = {}});
    // The line of a program from now on: the ship "Lamp 5" is in no save any more.
    MessageLog log;
    log.add({.kind = EventKind::fleet, .turn = 1, .text = "Lamp 5 brings a Lamp to the Mill.", .typed = {"Lamp 5"}});
    const MessageLog read = MessageLog::from_lines(log.to_lines(), kLogLimitDefault);
    const app::ShownTexts shown(s);
    CHECK(shown.text(read.events()[0].text, read.events()[0].typed) == "Lamp 5 brings a Torch to the Yard.");
    // One of before does not say what is a name: it shows as it did.
    CHECK(shown.text(read.events()[0].text) == "Torch 5 brings a Torch to the Yard.");
    // Only names that a thing or a people has, too, are worth a line.
    CHECK(s.assets->names_something("Lamp 5"));
    CHECK(s.assets->names_something("Old Reds"));
    CHECK_FALSE(s.assets->names_something("Lampoon"));
    CHECK_FALSE(s.assets->names_something("Hope"));
}

TEST_CASE("own names: a thing and a field of research with one name but for a blank are called alike (#2503)",
          "[app][mods][names]") {
    // Nobody can name the field, so it does not keep the texts from calling the building as the mod does.
    Data d;
    ui::Assets& a = *d.session.assets;
    a.set_own_names({.things = {{kBuilding9, "Keg"}, {kBuilding10, "Tub"}}, .races = {}});
    CHECK(a.own_text("a Drum burns") == "a Keg burns");
    CHECK(a.own_text("a Vat burns") == "a Tub burns");
}

TEST_CASE("own names: the summary of a turn calls a people as the mod does, the log as the data do (#2503)",
          "[app][mods][names]") {
    using Kind = sim::SummaryValue::Kind;
    Data d;
    app::Session& s = d.session;
    const std::vector<sim::SummaryMessage> told{
        {.parts = {{kTreatyText, {{.kind = Kind::race, .name = "Reds"}, {.kind = Kind::race, .name = "Folk7"}}}}},
        {.parts = {{kTreatyText, {{.kind = Kind::name, .name = "Reds"}, {.kind = Kind::race, .name = "Greens"}}}}}};
    const auto texts = [&](const std::vector<sim::SummaryMessage>& messages, bool stored) {
        const auto out = ui::summary_texts(*s.assets, messages, stored);
        REQUIRE(out);
        return *out;
    };
    const std::vector<std::string> plain{"Reds and Folk7 are at peace.", "Reds and Greens are at peace."};
    auto window = told;
    app::show_own_races(s, window);
    CHECK(texts(window, false) == plain);  // without a mod nothing changes
    s.assets->set_own_names({.things = {}, .races = {{5, "Blues"}}});
    app::show_own_races(s, window);
    CHECK(texts(window, false) ==
          std::vector<std::string>{"Blues and Folk7 are at peace.", "Reds and Greens are at peace."});  // a ruler stays
    CHECK(texts(told, true) == plain);
    sim::InfoView view;
    view.messages = told;
    app::show_names(s, view);
    CHECK(texts(view.messages, false).front() == "Blues and Folk7 are at peace.");
}

TEST_CASE("own names: no umlaut of a mod's name gets lost in talks and in the council (#2503)", "[app][mods][names]") {
    // Both read the text of the data sign by sign and leave out the codes from 0x80 up that they do not know. The names
    // come in behind that. 0xF6 is the letter in the codes of our fonts.
    const std::string own = "B\xF6hm";
    sim::AudienceView talk;
    talk.viewer_leader = "Me";
    talk.facts[0x89] = own + "e";
    CHECK(ui::fill_audience_text("\x80: \x81, \x82 and \x89\x9E.", talk, own, own + "s") ==
          "Me: " + own + ", " + own + "s and " + own + "e.");
    ui::CouncilArt art;
    art.race_names = std::vector<std::string>(13, "x");
    art.race_names[5] = own;
    sim::CouncilView council;
    council.candidate = {0, 1};
    council.candidate_race = {5, 5};
    council.candidate_race_name = {own + "s", ""};
    CHECK(ui::fill_council_text(art, council, "\x86 or \x87\x9E?", {.first = 0, .second = 1}) ==
          own + "s or " + own + "?");
}

// How long the log of 2000 lines takes until it is shown, in a game with many stars and ships whose names are looked
// through. By hand: it prints a time and asks for none.
TEST_CASE("own names: the time for a log of 2000 lines (#2503)", "[.names-time]") {
    Data d;
    app::Session& s = d.session;
    auto game = std::make_shared<save::SaveFile>(*s.save);
    game->stars.resize(250);
    for (std::size_t n = 0; n < game->stars.size(); ++n) {
        game->stars[n].name = n % 10 == 0 ? "Mill " + std::to_string(n) : "Star " + std::to_string(n);
    }
    s.save = std::move(game);
    s.assets->set_own_names({.things = {{kBuilding7, "Yard"}, {kBuilding8, "Torch"}}, .races = {{5, "Blues"}}});
    std::vector<TurnEvent> events(2000);
    for (std::size_t n = 0; n < events.size(); ++n) {
        events[n].text = "Star " + std::to_string(n % 250) + ": the Mill of the Reds is ready, now a Lamp is built.";
        events[n].typed = n % 4 == 0 ? std::vector<std::string>{"Lamp 5"} : std::vector<std::string>{};
    }
    const auto timed = [](const auto& work) {
        const auto start = std::chrono::steady_clock::now();
        work();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    };
    std::size_t bytes = 0;
    const double once = timed([&] {
        const app::ShownTexts shown(s);
        for (const TurnEvent& e : events) {
            bytes += shown.text(e.text, e.typed).size();
        }
    });
    const double each = timed([&] {
        for (const TurnEvent& e : events) {
            bytes += app::shown_text(s, e.text).size();
        }
    });
    s.assets->set_own_names({});
    const double without = timed([&] {
        const app::ShownTexts shown(s);
        for (const TurnEvent& e : events) {
            bytes += shown.text(e.text, e.typed).size();
        }
    });
    WARN("2000 lines: " << once << " ms, with the names looked up for each line " << each << " ms, without a mod "
                        << without << " ms (" << bytes << " bytes)");
}

TEST_CASE("own names: a list of saves changes the race and never the ruler (#2503)", "[app][mods][names]") {
    Data d;
    app::Session& s = d.session;
    app::SaveSlot slot;
    slot.ruler = "Mill of the Reds";
    slot.race = "Reds";
    slot.race_picture = 5;
    slot.owner = "Mill of the Reds, Reds";
    CHECK(app::shown_owner(s, slot) == slot.owner);
    s.assets->set_own_names({.things = {{kBuilding7, "Yard"}}, .races = {{5, "Blues"}}});
    CHECK(app::shown_owner(s, slot) == "Mill of the Reds, Blues");
    slot.race_picture = 6;  // typed for a people of one's own
    CHECK(app::shown_owner(s, slot) == slot.owner);
    CHECK(app::shown_owner(s, app::SaveSlot{}).empty());
}

TEST_CASE("own names: German grammar stops at a mod name in help, news and the saved log", "[app][mods][names]") {
    Data d(true);
    auto& s = d.session;
    auto& a = *s.assets;
    const auto original = std::string{*(*a.data_e_strings())->at(kRaceName + 9)};
    const std::string technology = "Rad mit " + kNatural9;
    const std::string story = "Folk7: Wheel, mit " + original + ".";
    MessageLog log;
    log.add({.kind = EventKind::fleet, .turn = 1, .text = story});
    const auto lines = log.to_lines();
    const auto saved = MessageLog::from_lines(lines, kLogLimitDefault);
    REQUIRE(saved.events().size() == 1);
    for (const bool natural : {true, false}) {
        (void)a.set_natural_names(natural);
        for (const bool mod : {true, false}) {
            CAPTURE(natural, mod);
            ui::Assets::OwnNames names;
            if (mod) {
                names.races = {{7, original}, {9, "Folk7"}};
                names.things = {{kTechnology40, technology}};
            }
            a.set_own_names(std::move(names));
            const std::string first = mod ? original : "Folk7";
            const std::string last = mod ? "Folk7" : natural ? kNatural9 + "n" : original;
            const std::string wheel = mod ? technology : "Wheel";
            CHECK(app::shown_people(s, 7) == first);
            CHECK(d.e(kRaceName + 7) == first);
            CHECK(d.e(kRaceName + 9) == (mod ? "Folk7" : natural ? kNatural9 : original));
            CHECK((**a.shown_tech_names())[kTechnology40] == wheel);
            const auto page = a.help_record(40);
            REQUIRE(page);
            CHECK(page->title == (mod ? technology : "Whele"));
            CHECK(page->text == "The " + wheel + " drives a Mill.");
            const auto expected = first + ": " + wheel + ", mit " + last + ".";
            CHECK(app::shown_text(s, story, false) == expected);  // news in the game's codes
            const app::ShownTexts shown(s);
            CHECK(shown.text(saved.events().front().text) == expected);
            CHECK(shown.text(story, {"Folk7"}) == "Folk7: " + wheel + ", mit " + last + ".");
            CHECK(saved.to_lines() == lines);
        }
    }
    (void)a.set_natural_names(true);
    a.set_own_names({.things = {{kTechnology40, technology}}, .races = {{7, kNatural9}}});
    CHECK(app::data_names_of(s).race_dative(7) == kNatural9);
    CHECK(app::shown_text(s, "Wheel, mit " + kNatural9) == technology + ", mit " + kNatural9 + "n");
    a.set_own_names({.things = {}, .races = {{9, kNatural9}}});
    CHECK(app::shown_text(s, "mit " + kNatural9) == "mit " + kNatural9);
    CHECK(app::shown_text(s, "mit " + original) == "mit " + kNatural9);
    ui::Assets classic(*s.files, true);
    classic.set_own_names(a.own_names());
    CHECK(classic.shown_text(story) == story);
}

TEST_CASE("own names: a campaign's box that waited names the people of the mod, also in the German dative (#2503)",
          "[app][mods][names][campaign]") {
    Data d(true);
    app::Session& s = d.session;
    s.comforts.natural_names = true;
    app::use_natural_names(s);
    REQUIRE(app::natural_names(s));
    campaign::PackageFiles files{{{"campaign.json", test::small_campaign()},
                                  {"text/en.json", test::with(test::small_texts(), "{ \"title\"",
                                                              R"({ "news": "Go to the {race_dat:9}.", "title")")}}};
    const auto package = campaign::open_package(std::move(files), campaign::FilesFrom::author);
    if (!package) {
        FAIL(campaign::sentences_of(package.error()));
    }
    app::CampaignGame game{.package = *package, .run = campaign::start_run(**package, campaign::Level::normal, 5)};
    game.run.station = "first";
    const auto told = [&] {
        const auto reports = app::news_reports(s, game, {{.kind = sim::MissionNews::Kind::message, .text = "news"}});
        REQUIRE(reports.size() == 1);
        return reports.front();
    };
    const std::string waits = told();
    const std::string title = "Kampagne \"Small\": ";  // nobody speaks in this message (#2534)
    CHECK(waits == title + "Go to the " + kNatural9 + "n.");
    CHECK(app::with_own_names(s, waits, false) == waits);
    s.assets->set_own_names({.things = {}, .races = {{9, "Blues"}}});
    CHECK(told() == waits);  // it may stand in a save
    CHECK(app::with_own_names(s, waits, false) == title + "Go to the Blues.");
}

TEST_CASE("own names: a people is called by the mod unless a player has typed its name (#2503)", "[app][mods][names]") {
    Data d;
    app::Session& s = d.session;
    CHECK(app::shown_race(s, *s.save, 0) == "Reds");
    s.assets->set_own_names({.things = {}, .races = {{5, "Blues"}}});
    CHECK(app::shown_race(s, *s.save, 0) == "Blues");
    CHECK(app::shown_race(s, *s.save, 1) == "Reds");
    CHECK(app::shown_race(s, *s.save, 2) == "Folk7");
    CHECK(app::waiting_race(s, s.save->players[0]) == "Reds");
    CHECK(s.save->players[0].race == "Reds");
    // The names in the views of the windows.
    sim::ReportView report;
    report.allies = {"Folk7", "Reds"};
    app::show_names(s, report);
    CHECK(report.allies == std::vector<std::string>{"Folk7", "Blues"});
    sim::HallOfFame hall;
    hall.entries[0].race_name = hall.entries[1].race_name = "Reds";
    hall.entries[0].race = 5;
    hall.entries[1].race = 6;
    app::show_names(s, hall);
    CHECK(hall.entries[0].race_name == "Blues");
    CHECK(hall.entries[1].race_name == "Reds");
    // The name on the page of an own race: unchanged it is stored as the data have it.
    CHECK(app::stored_race(s, "Blues", 5) == "Reds");
    CHECK(app::stored_race(s, "Greens", 5) == "Greens");
    CHECK(app::stored_race(s, "Blues", 6) == "Blues");
}

TEST_CASE("own names: the pointers of the races are called in the settings as the mod calls the peoples (#2426, #2503)",
          "[app][mods][names][pointer]") {
    Data data;
    CHECK(app::shown_people(data.session, 5) == "Reds");
    CHECK(app::shown_people(data.session, 7) == "Folk7");
    data.session.assets->set_own_names({.things = {}, .races = {{5, "Blues"}}});
    CHECK(app::shown_people(data.session, 5) == "Blues");
    CHECK(app::shown_people(data.session, 7) == "Folk7");
    // Our own form of a German name, and the mod's before it.
    Data german(true);
    german.session.comforts.natural_names = false;
    app::use_natural_names(german.session);
    CHECK(app::shown_people(german.session, 9) != kNatural9);
    german.session.comforts.natural_names = true;
    app::use_natural_names(german.session);
    CHECK(app::shown_people(german.session, 9) == kNatural9);
    german.session.assets->set_own_names({.things = {}, .races = {{9, "Blues"}}});
    CHECK(app::shown_people(german.session, 9) == "Blues");
    CHECK(app::shown_people(app::Session{}, 5).empty());
}

TEST_CASE("own names: a star or a ruler named like a thing stays in every text (#2503)", "[app][mods][names]") {
    Data d;
    app::Session& s = d.session;
    s.assets->set_own_names({.things = {{kBuilding7, "Yard"}, {kBuilding8, "Torch"}}, .races = {}});
    CHECK(app::shown_text(s, "Mill II: a Lamp") == "Yard II: a Torch");
    auto game = std::make_shared<save::SaveFile>(*s.save);
    game->stars.resize(1);
    game->stars[0].name = "Mill";
    s.save = std::move(game);
    CHECK(app::shown_text(s, "Mill II: a Lamp") == "Mill II: a Torch");
}
