// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pages of mods in a running game (#2804) without the player's data. The main proof: two games that differ only in
// what the player may not know give the same page, for a script that asks everything there is, and it costs the same
// work. Besides: looking changes nothing, when no page opens, one filling for each change, a fault, the end by hand.
#include "../../src/app/src/mod_windows.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <format>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../save/wide_game.hpp"
#include "../work_time.hpp"
#include "mod_script_game.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/menus.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/player_copy.hpp"
#include "openmoo2/scripting/campaign_api.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/star_system_popup.hpp"
#include "secrets.hpp"

using namespace openmoo2;
using namespace mod_script_game;

namespace {

constexpr std::string_view kQuiet = "on('turn_end', function() end)";

test::ModFiles with_window(const std::string& main, const std::string& window, const std::string& id = "test.page") {
    test::ModFiles files =
        test::mod_files(id, "",
                        std::string{R"("variables": [{"id": "count", "type": "counter", "max": 1000}])"} +
                            (window.empty() ? "" : R"(, "shown": ["sum"])"));
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    for (auto& [name, text] : files) {
        if (name.starts_with("text/")) {
            text = std::format(R"({{"title": "Title of {}", "a": "A {{1}}")", id);
            for (const std::string_view word : scripting::info(scripting::Function::relation).result.choices) {
                text += std::format(R"(, "r_{}": "is {}")", word, word);
            }
            text += "}";
        }
    }
    files.emplace_back("script/main.lua", main);
    if (!window.empty()) {
        files.emplace_back("script/window.lua", window);
    }
    return files;
}

// A window that asks every question there is with every choice, for more than there can be, and writes down each
// answer; made from the list of functions, so that a new question is in it from its first day. A kind of argument this
// does not know fails the test: then somebody has to say here how it is asked.
std::string asks_everything(int numbers, int turns) {
    std::string calls;
    for (const scripting::FunctionInfo& row : scripting::functions()) {
        if (row.command || !row.is_for(scripting::Owner::window)) {
            continue;
        }
        std::vector<std::string> all{std::format("game.{}(", row.name)};
        for (std::size_t p = 0; p < row.params.size(); ++p) {
            const scripting::Param& param = row.params[p];
            std::vector<std::string> values;
            if (param.kind == scripting::Kind::choice) {
                for (const std::string_view choice : param.choices) {
                    values.push_back(std::format("'{}'", choice));
                }
            } else if (param.kind == scripting::Kind::integer) {
                for (int n = 1; n <= (param.name == "turn" ? turns : numbers); ++n) {
                    values.push_back(std::format("{}", n));
                }
            } else if (param.kind == scripting::Kind::id) {
                values.emplace_back("'sum'");
            } else {
                FAIL("a question with an argument this test does not know: game." << row.name);
            }
            std::vector<std::string> next;
            for (const std::string& begun : all) {
                for (const std::string& value : values) {
                    next.push_back(begun + (p == 0 ? "" : ", ") + value);
                }
            }
            all = std::move(next);
        }
        for (const std::string& call : all) {
            calls += "put(" + call + "))\n";
        }
    }
    return "on('page', function() page.table() page.column('a')\n"
           "local function put(v) page.row() if type(v) == 'string' then page.word('r_' .. v) else page.number(v) end "
           "end\n" +
           calls +
           "for i = 0, game.met_empires() do page.row() page.empire_name(i) end\n"
           "for i = 1, game.own('colonies') do page.row() page.colony_name(i) end end)";
}

// A game of five empires in which two people play, played by the rules of the Remake.
save::SaveFile two_people() {
    constexpr std::array<sim::HumanSetup, 2> kHumans{{{5, 0}, {2, 3}}};
    sim::NewGameSettings settings;
    settings.players = 5;
    settings.galaxy_size = 1;
    settings.tech_level = 1;
    auto made = save::build_new_game_save(test::make_input(settings, 0x0515'6700, test::plain_picks(), kHumans), "new");
    REQUIRE(made.has_value());
    return std::move(*made);
}

// The page of a mod about this game, for the first of them.
mods::FilledWindow page_about(const save::SaveFile& game, const std::vector<std::string>& journal,
                              const std::string& window) {
    app::Session session;
    session.rules = std::make_shared<const content::GameRules>(test::shipped_rules());
    session.game_mode = session.program_mode.emplace(save::SidecarMode::modern);
    session.sidecar = save::Sidecar{.mode = save::SidecarMode::modern,
                                    .options = sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake,
                                                                   sim::RulePreset::recommended)};
    session.save = std::make_shared<const save::SaveFile>(game);
    session.journal = journal;
    const auto facts = app::window_facts(session);
    INFO((facts ? std::string{} : facts.error()));
    REQUIRE(facts.has_value());
    const mods::ReadMod read = test::read_mod(with_window(std::string{kQuiet}, window));
    REQUIRE(read.mod);
    mods::FilledWindow out = mods::fill_window(*read.mod, {}, *facts, "en");
    INFO(out.detail);
    REQUIRE(out.fault == scripting::Fault::none);
    return out;
}

std::string cells_of(const mods::FilledWindow& page) {
    std::string out;
    for (const mods::WindowPart& part : page.parts) {
        for (const auto& row : part.rows) {
            out += (row.empty() ? std::string{} : row.front().text) + "|";
        }
    }
    return out;
}

// Whoever opens a page: nothing of the game is another one afterwards.
struct Looked {
    save::Bytes bytes{};
    std::shared_ptr<const save::SaveFile> save{};
    std::vector<std::string> journal{};
    std::size_t reports = 0;
    explicit Looked(const Game& g)
        : bytes(g.bytes()),
          save(g.session.save),
          journal(g.session.journal),
          reports(g.session.pending_reports.size()) {}
    friend bool operator==(const Looked&, const Looked&) = default;
};

constexpr std::string_view kCounts = "on('page', function() page.text('a') page.number(game.own('treasury')) end)";

}  // namespace

// ---- what it can learn ----

TEST_CASE("mod page: what the player may not know changes nothing in it", "[app][mods][script][window][security]") {
    save::SaveFile game = two_people();
    secrets::prepare(game);
    const std::string window = asks_everything(6, 2);
    const mods::FilledWindow plain = page_about(game, {}, window);
    CAPTURE(cells_of(plain));
    REQUIRE(plain.parts.at(0).rows.size() > 50);

    // More that the list of secrets does not have: the other person, whom he has met, and the strangers.
    std::vector<secrets::Secret> all =
        secrets::of_the_others(std::make_shared<const content::GameRules>(test::shipped_rules()));
    const auto add = [&all](std::string name, std::function<void(save::SaveFile&)> change) {
        all.push_back({.name = std::move(name), .change = std::move(change)});
    };
    const auto put16 = [](save::Player& p, std::size_t at, std::uint16_t value) {
        p.raw[at] = static_cast<std::uint8_t>(value & 0xFFU);
        p.raw[at + 1] = static_cast<std::uint8_t>(value >> 8U);
    };
    for (const std::size_t who : {std::size_t{1}, std::size_t{2}, secrets::kStranger}) {
        add(std::format("the money of empire {}", who),
            [who](save::SaveFile& g) { g.players[who].treasury_bc += 777; });
        // Income, research, food, industry, population and command points, as the record of the game has them.
        for (const std::size_t at : {0xB2U, 0xACU, 0xB0U, 0xAAU, 0xA6U, 0x3AU, 0x3CU}) {
            add(std::format("number {:#x} of empire {}", at, who),
                [who, at, put16](save::SaveFile& g) { put16(g.players[who], at, 321); });
        }
        add(std::format("the production of a colony of empire {}", who), [who](save::SaveFile& g) {
            const auto colonies = secrets::colonies_of(g, who);
            REQUIRE_FALSE(colonies.empty());
            g.colonies[colonies.front()].raw[0xDD] ^= 3;
        });
    }
    add("how many colonies the strangers have", [](save::SaveFile& g) {
        const auto colonies = secrets::colonies_of(g, secrets::kStranger);
        g.colonies[colonies.front()].owner = save::kColonyFreeOwner;
        g.planets[g.colonies[colonies.front()].planet].colony = 0xFFFF;
    });
    for (const secrets::Secret& secret : all) {
        INFO("secret: " << secret.name);
        save::SaveFile other = game;
        secret.change(other);
        const mods::FilledWindow page = page_about(other, secrets::journal_of(secret, game), window);
        CHECK(cells_of(page) == cells_of(plain));
        CHECK(page.instructions == plain.instructions);  // nor by what it costs
    }
    // And it would be seen: what he does know changes the page.
    save::SaveFile own = game;
    own.players[0].treasury_bc += 777;
    CHECK(cells_of(page_about(own, {}, window)) != cells_of(plain));
}

TEST_CASE("mod page: an empire he sees but has not met has no numbers, not even 0",
          "[app][mods][script][window][security]") {
    save::SaveFile game = two_people();
    secrets::prepare(game);
    game.players[0].raw[secrets::kSeesAll] = 1;  // his list of races has everybody
    const std::string each =
        "on('page', function() page.table() page.column('a') for i = 1, game.met_empires() do page.row() "
        "page.word(game.relation(i) and 'r_war' or 'r_none') page.row() page.number(game.dealings(i, 'trade')) "
        "page.row() page.number(game.dealings(i, 'spies')) end end)";
    const mods::FilledWindow page = page_about(game, {}, each);
    const auto& rows = page.parts.at(0).rows;
    std::size_t unknown = 0, known = 0;
    for (std::size_t i = 0; i + 2 < rows.size(); i += 3) {
        const bool met = rows[i].front().text == "is war";
        (met ? known : unknown) += 1;
        CHECK((rows[i + 1].front().text == "-") == !met);
        CHECK((rows[i + 2].front().text == "-") == !met);
    }
    CHECK(known >= 1);
    CHECK(unknown >= 1);
}

// Everybody knows who is gone, so he is in the list, as on the screen of the races, also when they never met. Whom he
// has lost the contact with is not.
TEST_CASE("mod page: who is gone is in the list, who was lost is not", "[app][mods][script][window]") {
    constexpr std::size_t kEliminated = 0x24;
    save::SaveFile game = two_people();
    secrets::prepare(game);
    const std::string each =
        "on('page', function() page.table() page.column('a') for i = 1, game.met_empires() do page.row() "
        "page.word('r_' .. (game.relation(i) or 'none')) page.row() page.number(game.dealings(i, 'spies')) end end)";
    const auto count = [&each](const save::SaveFile& g, std::string_view word) {
        const mods::FilledWindow page = page_about(g, {}, each);
        return std::ranges::count_if(page.parts.at(0).rows,
                                     [word](const auto& row) { return row.front().text == word; });
    };
    REQUIRE(count(game, "is gone") == 0);
    save::SaveFile gone = game;
    gone.players[secrets::kStranger].raw[kEliminated] = 1;
    CHECK(count(gone, "is gone") == 1);
    const mods::FilledWindow with = page_about(gone, {}, each), before = page_about(game, {}, each);
    CHECK(with.parts.at(0).rows.size() == before.parts.at(0).rows.size() + 2);
    CHECK(with.parts.at(0).rows.back().front().text == "-");  // gone: no dealings
    save::SaveFile lost = game;
    lost.players[0].raw[secrets::kMet + 1] = lost.players[1].raw[secrets::kMet] = 0;
    CHECK(page_about(lost, {}, each).parts.at(0).rows.size() == before.parts.at(0).rows.size() - 2);
}

// ---- in a game ----

TEST_CASE("mod page: looking at it changes nothing", "[app][mods][script][window]") {
    Game g("openmoo2-mod-page-look");
    g.add(with_window("on('turn_start', function(e) act.show(1, 'sum', e.turn) act.add('count', 1) end)",
                      asks_everything(3, 3)),
          "test.page");
    (void)g.begin();
    g.turn();
    const Looked before(g);
    const auto scripts = g.session.mod_scripts;
    REQUIRE(app::has_mod_page(g.session, 0));
    const ui::ModPage page = app::mod_page(g.session, 0);
    CHECK(page.instead.empty());
    CHECK(page.whose == "Mod \"Title of test.page\"");
    CHECK(page.when == "Turn 2");
    REQUIRE(page.parts.size() == 1);
    CHECK(page.parts[0].rows.size() > 30);
    CHECK(Looked(g) == before);
    CHECK(g.session.mod_scripts == scripts);
    // The same game with the page open at every turn and never: the same bytes, the same saves of its scripts.
    const auto play = [](const std::string& name, bool looks) {
        Game one(name);
        one.add(with_window("on('turn_end', function(e) act.show(1, 'sum', e.turn) act.give_money(1, 7) end)",
                            asks_everything(3, 3)),
                "test.page");
        (void)one.begin();
        for (int n = 0; n < 4; ++n) {
            if (looks) {
                CHECK(app::mod_page(one.session, 0).parts.size() == 1);
            }
            one.turn();
        }
        return std::pair{one.bytes(), mods::script_lines(*one.session.mod_scripts)};
    };
    CHECK(play("openmoo2-mod-page-with", true) == play("openmoo2-mod-page-never", false));
}

TEST_CASE("mod page: it is filled once for each change of the game", "[app][mods][script][window]") {
    Game g("openmoo2-mod-page-once");
    g.add(with_window("on('turn_end', function(e) act.show(1, 'sum', e.turn) end)",
                      "on('page', function() page.text('a') page.number(game.shown('sum')) end)"),
          "test.page");
    (void)g.begin();
    const auto text = [&g] { return app::mod_page(g.session, 0).parts.at(0).text; };
    CHECK(text() == "A -");
    CHECK(text() == "A -");
    CHECK(g.session.mod_pages->runs == 1);
    g.turn();
    CHECK(text() == "A 1");
    CHECK(text() == "A 1");
    CHECK(g.session.mod_pages->runs == 2);
    // An order is taken back: the game is the one of before, and so is the page.
    const auto now = g.session.save;
    save::SaveFile richer = *now;
    richer.players[0].treasury_bc += 1;
    g.session.save = std::make_shared<const save::SaveFile>(std::move(richer));
    (void)text();
    CHECK(g.session.mod_pages->runs == 3);
    g.session.save = now;
    (void)text();
    CHECK(g.session.mod_pages->runs == 4);
    // The language of the windows is another one.
    g.session.language = Language::german;
    CHECK(app::mod_page(g.session, 0).when == "Spielzug 2");
    CHECK(g.session.mod_pages->runs == 5);
}

// The list looks at its scripts sixty times a second, and each of them can have half a megabyte.
TEST_CASE("mod page: the list of scripts stays quick with the largest mods", "[app][mods][script][window]") {
    test::ModFiles files = with_window(std::string{kQuiet}, std::string{kCounts});
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text.pop_back();
            for (int i = 0; i < 120; ++i) {
                text += std::format(", \"w{}\": \"{}\"", i, std::string(3900, 'w'));
            }
            text += "}";
        }
    }
    const mods::ReadMod read = test::read_mod(files);
    REQUIRE(read.mod);
    REQUIRE(read.mod->carried.size() > 450'000);
    CHECK(mods::script_mark(*read.mod) == sha256_hex(std::span<const std::uint8_t>{read.mod->carried}));
    Game g("openmoo2-mod-page-large");
    g.session.mod_scripts = std::make_shared<const mods::GameScripts>(mods::scripts_of(std::vector(8, read.mod)));
    app::allow_script_mark(g.session, mods::script_mark(*read.mod), false);
    REQUIRE(app::game_script_rows(g.session).size() == 8);
    CHECK(app::game_script_rows(g.session).front().page);
    const double seconds = test::worked_seconds_of([&g] {
        for (int n = 0; n < 60; ++n) {
            (void)app::game_script_rows(g.session);
        }
    });
    INFO(seconds << " s for a second of the list");
    CHECK(seconds < 0.2);
}

TEST_CASE("mod page: none opens without a yes, in Classic, in a turn, for several people",
          "[app][mods][script][window][security][classic]") {
    Game g("openmoo2-mod-page-closed");
    g.add(with_window(std::string{kQuiet}, std::string{kCounts}), "test.page");
    (void)g.begin();
    int opened = 0;  // the window Mods
    g.session.open_mods = [&opened] {
        ++opened;
        return ui::Transition::stay();
    };
    const auto closed = [&g] {
        const std::uint32_t runs = g.session.mod_pages ? g.session.mod_pages->runs : 0U;
        const bool none = !app::has_mod_windows(g.session) && !app::has_mod_page(g.session, 0);
        const ui::ModPage page = app::mod_page(g.session, 0);  // whoever calls it all the same
        const bool same = runs == (g.session.mod_pages ? g.session.mod_pages->runs : 0U);
        return none && same && page.parts.empty() && !page.instead.empty() &&
               app::open_mod_windows(g.session).kind == ui::Transition::Kind::stay;
    };
    REQUIRE(app::has_mod_page(g.session, 0));
    CHECK_FALSE(app::has_mod_page(g.session, 1));
    SECTION("the question is not answered") {
        g.session.scripts_allowed.clear();
        CHECK(closed());
    }
    SECTION("Classic") {
        g.session.program_mode = save::SidecarMode::classic;
        CHECK(closed());
    }
    SECTION("a turn in the middle") {
        g.session.turn = std::make_shared<app::TurnRecord>();
        CHECK(closed());
    }
    SECTION("a campaign") {
        g.session.campaign = std::make_shared<app::CampaignGame>();
        CHECK(closed());
    }
    SECTION("the game was left for the main menu") {
        g.session.in_game = false;
        CHECK(closed());
        app::end_mod_script(g.session, 0);  // what nobody would save
        CHECK((*g.session.mod_scripts)[0].runs());
        (void)app::open_menu_page(g.session, ui::MenuWord::mods, true);
        CHECK(opened == 1);  // MODS there is the window Mods
    }
    SECTION("the game menu lies over a question or another screen") {
        REQUIRE(app::has_mod_windows(g.session));
        (void)app::open_menu_page(g.session, ui::MenuWord::mods, false);
        CHECK(opened == 1);
        (void)app::open_menu_page(g.session, ui::MenuWord::mods, true);
        CHECK(opened == 1);  // over the map: the scripts of this game
    }
    SECTION("its script has ended") {
        app::end_mod_script(g.session, 0);
        CHECK_FALSE(app::has_mod_page(g.session, 0));
        CHECK(app::mod_page(g.session, 0).parts.empty());
    }
    SECTION("no scripts in the game") {
        g.session.mod_scripts.reset();
        CHECK(closed());
    }
}

TEST_CASE("mod page: a fault puts the page out and leaves the script alone", "[app][mods][script][window]") {
    Game g("openmoo2-mod-page-fault");
    g.add(with_window("on('turn_end', function() act.add('count', 1) end)",
                      "on('page', function() page.text('a') error('now\\nRead me: a message of the program') end)"),
          "test.page");
    g.add(with_window(std::string{kQuiet}, std::string{kCounts}, "test.other"), "test.other");
    (void)g.begin();
    REQUIRE(app::has_mod_page(g.session, 0));
    const ui::ModPage page = app::mod_page(g.session, 0);
    CHECK(page.parts.empty());
    CHECK(page.instead.find("a mistake in the page") != std::string::npos);
    CHECK(page.instead.find("Read me") == std::string::npos);  // never the words of the script
    CHECK_FALSE(app::has_mod_page(g.session, 0));
    CHECK(app::has_mod_page(g.session, 1));
    CHECK(g.session.mod_pages->runs == 1);
    (void)app::mod_page(g.session, 0);
    CHECK(g.session.mod_pages->runs == 1);  // it does not run again
    g.session.language = Language::german;  // the open page is asked for again and still says why it is empty
    CHECK(app::mod_page(g.session, 0).instead.find("ist ein Fehler") != std::string::npos);
    CHECK(g.session.mod_pages->runs == 1);
    g.session.language = Language::english;
    const auto rows = app::game_script_rows(g.session);
    REQUIRE(rows.size() == 2);
    CHECK_FALSE(rows[0].page);
    CHECK(rows[0].runs);
    CHECK(rows[0].about.find("mistake") != std::string::npos);
    CHECK(rows[1].page);
    g.turn();
    CHECK(g.count() == 1);  // main.lua runs on
    CHECK_FALSE(app::has_mod_page(g.session, 0));
    g.session.forget_game();
    CHECK_FALSE(g.session.mod_pages);  // a loaded game tries it again
}

TEST_CASE("mod page: the player ends a script, and the save keeps that", "[app][mods][script][window][saves]") {
    Game g("openmoo2-mod-page-end");
    g.add(with_window("on('turn_end', function() act.add('count', 1) end)", std::string{kCounts}), "test.page");
    g.add(with_window("on('turn_end', function() act.add('count', 1) end)", "", "test.other"), "test.other");
    (void)g.begin();
    g.turn();
    const save::Bytes before = g.bytes();
    app::end_mod_script(g.session, 0);
    CHECK(g.bytes() == before);  // nothing in the game itself
    CHECK((*g.session.mod_scripts)[0].end == mods::ScriptEnd::declined);
    CHECK((*g.session.mod_scripts)[1].runs());
    CHECK(app::has_mod_windows(g.session));
    g.turn();
    CHECK(g.count(0) == 1);
    CHECK(g.count(1) == 2);
    const auto rows = app::game_script_rows(g.session);
    REQUIRE(rows.size() == 2);
    CHECK_FALSE(rows[0].runs);
    CHECK_FALSE(rows[0].page);
    CHECK(rows[1].runs);
    CHECK_FALSE(rows[1].page);  // it brings none
    const fs::path file = g.root / "ENDED.omsave";
    REQUIRE(app::write_game_save(g.session, *g.session.save, file).empty());
    auto map = app::load_into_session(g.options, g.session, file);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    CHECK((*g.session.mod_scripts)[0].end == mods::ScriptEnd::declined);
    CHECK((*g.session.mod_scripts)[1].runs());
    // Ended and nothing else done is something the player did: closing the program must not lose it.
    CHECK(app::nothing_played(g.session));
    app::end_mod_script(g.session, 1);
    CHECK_FALSE(app::nothing_played(g.session));
}

TEST_CASE("mod page: the words of the program in both languages", "[app][mods][script][window]") {
    Game g("openmoo2-mod-page-words");
    g.add(with_window(std::string{kQuiet}, "on('page', function() end)"), "test.page");
    (void)g.begin();
    for (const Language language : {Language::english, Language::german}) {
        g.session.language = language;
        const bool de = language == Language::german;
        const std::string title = de ? "\"Title of test.page\"" : "\"Title of test.page\"";
        const std::string question = app::end_script_question(g.session, g.session.mod_scripts->front());
        CHECK(question.find(title) != std::string::npos);
        CHECK(question.find(de ? "älterer Spielstand" : "older save") != std::string::npos);
        CHECK(app::mod_page(g.session, 0).instead.find(de ? "zeigt im Moment nichts" : "nothing at the moment") !=
              std::string::npos);
        // The yes names the pages, and only of a mod that has some.
        const std::string_view pages = de ? "Seiten" : "pages";
        CHECK(app::mod_script_question(g.session, "A", true).find(pages) != std::string::npos);
        CHECK(app::mod_script_question(g.session, "A", false).find(pages) == std::string::npos);
        g.session.scripts_allowed.clear();
        CHECK(app::mod_load_question(g.session, *g.session.mod_scripts).find(pages) != std::string::npos);
        app::allow_script_mark(g.session, mods::script_mark(*g.session.mod_scripts->front().mod), false);
    }
}

// The box of a star or a fleet closed at X before anybody had asked whether there is a page at all.
TEST_CASE("mod page: its key leaves a box over the map alone", "[app][mods][script][window]") {
    Game g("openmoo2-mod-page-over-box");
    const auto game = g.session.save;
    const auto sidecar = g.session.sidecar;
    auto map = app::open_galaxy_map(g.options, g.session);
    REQUIRE(map.has_value());
    g.session.save = game;  // opening the map has loaded the file the game was made from
    g.session.sidecar = sidecar;
    ui::ScreenStack stack;
    stack.push(std::move(*map));
    const ComfortSettings settings;
    app::Comforts comforts(g.options, g.session, stack, settings);
    sim::FleetPanelView fleet;
    fleet.ships.resize(1);
    // X as the program hands it on in the window of this name; true = it was used up.
    const auto press_x = [&comforts](const std::string& window) {
        const auto meant = ui::apply_key_bindings(window, {.key = ui::Key::character, .character = 'x'}, KeyBindings{});
        REQUIRE(meant.has_value());
        REQUIRE(meant->of_map == ui::is_map_box(window));
        return comforts.key(*meant);
    };
    for (const bool with_script : {false, true}) {
        CAPTURE(with_script);
        if (with_script) {
            g.add(with_window(std::string{kQuiet}, "on('page', function() page.text('a', 1) end)"), "test.page");
            (void)g.begin();
        }
        REQUIRE(app::has_mod_windows(g.session) == with_script);
        for (const bool of_a_star : {true, false}) {
            CAPTURE(of_a_star);
            if (of_a_star) {
                stack.push(std::make_unique<ui::StarSystemPopup>(std::make_shared<ui::StarSystemPopupArt>(),
                                                                 render::Point{100, 100}, nullptr));
            } else {
                stack.push(std::make_unique<ui::FleetPanel>(fleet, std::make_shared<ui::FleetPanelArt>(),
                                                            render::Point{100, 100}, ui::FleetPanelHooks{}));
            }
            const std::string name{stack.top()->name()};
            REQUIRE(ui::is_map_box(name));
            CHECK_FALSE(press_x(name));
            REQUIRE(stack.size() == 2);
            CHECK(stack.top()->name() == name);
            stack.request(ui::Transition::pop());
            REQUIRE(stack.size() == 1);
        }
        CHECK(press_x("galaxy-map") == with_script);  // on the map it is taken only when there is something to open
    }
}

// How long a page takes in the largest game, by hand: openmoo2_tests "[.window-perf]".
TEST_CASE("mod page: the time it takes in the largest game", "[.window-perf]") {
    constexpr std::array<sim::HumanSetup, 1> kHuman{{{5, 0}}};
    sim::NewGameSettings settings;
    settings.players = 8;
    settings.galaxy_size = 3;
    settings.tech_level = 2;
    auto input = test::make_input(settings, 0x0515'6700, test::plain_picks(), kHuman);
    input.room_for_ships = true;
    static const sim::GalaxyInputs inputs = test::synthetic_inputs();
    auto stars = sim::new_game_galaxy_settings(settings, input.start, test::rules().leaders, 0x0515'6700);
    const std::vector<std::string> largest{"opt.galaxy.triple_stars"};
    stars.options = sim::galaxy_options_from(largest);
    const auto galaxy = sim::generate_galaxy(test::rules().galaxy, inputs, stars);
    REQUIRE(galaxy.has_value());
    input.galaxy = *galaxy;
    auto made = save::build_new_game_save(input, "new");
    REQUIRE(made.has_value());
    save::SaveFile game = test::many_empires(*made);
    const save::Ship some = *std::ranges::find_if(game.ships, [](const save::Ship& x) { return x.used(); });
    game.ships.resize(static_cast<std::size_t>(sim::kMostShipSlots));  // no game has more
    for (std::size_t i = 0; i < game.ships.size(); ++i) {
        if (i >= game.ship_count || !game.ships[i].used()) {
            game.ships[i] = some;
            game.ships[i].owner = game.ships[i].raw[0x63] = static_cast<std::uint8_t>(i % game.player_count);
        }
    }
    game.ship_count = static_cast<std::uint16_t>(game.ships.size());
    const auto milliseconds = [](const std::function<void()>& work) {
        double best = 1e9;
        for (int n = 0; n < 5; ++n) {
            const auto begin = std::chrono::steady_clock::now();
            work();
            best = std::min(
                best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
        }
        return best;
    };
    const double copy = milliseconds([&game] { REQUIRE(save::copy_for(game, 0, {}).has_value()); });
    std::cout << std::format("{} empires, {} stars, {} ships: the copy alone {:.1f} ms\n", game.player_count,
                             game.star_count, game.ship_count, copy);
    app::Session session;
    session.rules = std::make_shared<const content::GameRules>(test::shipped_rules());
    session.game_mode = session.program_mode.emplace(save::SidecarMode::modern);
    session.save = std::make_shared<const save::SaveFile>(game);
    auto records = std::make_shared<sim::EmpireRecords>();
    for (std::int32_t turn = 0; turn < static_cast<std::int32_t>(sim::kMostRecordTurns); ++turn) {
        records->at(0).turns.push_back({.turn = turn, .income = turn});
    }
    session.records = std::move(records);
    std::cout << std::format("all facts {:.1f} ms\n",
                             milliseconds([&session] { REQUIRE(app::window_facts(session).has_value()); }));
    const auto facts = app::window_facts(session);
    const auto of = [&facts](const std::string& window) {
        const mods::ReadMod read = test::read_mod(with_window(std::string{kQuiet}, window));
        REQUIRE(read.mod);
        return mods::fill_window(*read.mod, {}, *facts, "en");
    };
    for (const auto& [name, window] : std::vector<std::pair<std::string, std::string>>{
             {"a small page", std::string{kCounts}},
             {"the largest table",
              "on('page', function() page.table() for c = 1, 8 do page.column('a') end for r = 1, 500 do page.row() "
              "for c = 1, 8 do page.number(r) end end end)"},
             {"questions without end", "on('page', function() while true do game.own_at('income', 1) end end)"},
             {"fractions as text",
              "on('page', function() while true do local a = string.format('%.99f', 1 / 3) end end)"},
             {"work without end", "on('page', function() while true do end end)"}}) {
        std::uint64_t used = 0;
        const double ms = milliseconds([&] { used = of(window).instructions; });
        std::cout << std::format("{}: {:.1f} ms, {} instructions\n", name, ms, used);
    }
    // Panels (#2846): what one change of the game costs with all there can be.
    for (const auto& [name, body] : std::vector<std::pair<std::string, std::string>>{
             {"honest", "page.text('a') page.number(game.own('treasury'))"},
             {"questions without end", "while true do game.own_at('income', 1) end"},
             {"fractions as text", "while true do local a = string.format('%.99f', 1 / 3) end"}}) {
        const mods::ReadMod read =
            test::read_mod(with_window(std::string{kQuiet}, "on('panel', function() " + body + " end)"));
        REQUIRE(read.mod);
        const double ms = milliseconds([&] {
            const auto now = app::window_facts(session);
            for (int n = 0; n < 8; ++n) {
                (void)mods::fill_window(*read.mod, {}, *now, "en", "map");
            }
        });
        std::cout << std::format("facts and eight panels, {}: {:.1f} ms\n", name, ms);
    }
}

// A panel beside a colony hears which one it is only of his own, by its place in his list (#2846): of every other one
// the script gets nothing, so two games with another foreign colony on the screen are the same to it.
TEST_CASE("mod panel: the colony on the screen is told only when it is his",
          "[app][mods][script][window][panel][security]") {
    save::SaveFile game = two_people();
    secrets::prepare(game);
    app::Session session;
    session.rules = std::make_shared<const content::GameRules>(test::shipped_rules());
    session.game_mode = session.program_mode.emplace(save::SidecarMode::modern);
    session.save = std::make_shared<const save::SaveFile>(game);
    std::size_t his = 0, others = 0;
    for (std::size_t c = 0; c < game.colonies.size(); ++c) {
        const auto facts = app::window_facts(session, static_cast<std::uint16_t>(c));
        REQUIRE(facts.has_value());
        if (game.colonies[c].owner == session.viewer) {
            ++his;
            REQUIRE(facts->colony_on_screen >= 1);
            CHECK(facts->colony_on_screen <= facts->colonies.size());
        } else {
            ++others;
            CHECK(facts->colony_on_screen == 0);
        }
    }
    CHECK(his >= 1);
    CHECK(others >= 1);
    const auto none = app::window_facts(session);
    REQUIRE(none.has_value());
    CHECK(none->colony_on_screen == 0);
}
