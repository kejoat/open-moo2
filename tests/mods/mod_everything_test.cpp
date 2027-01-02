// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Scripts of mods that ask, hear what happens and have windows, all in one (#2802, #2804, #2845, #2846): the order of
// the moments, the trial of the tool on such a mod and on the samples of the page for authors, and a measure.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "everything_mod.hpp"
#include "openmoo2/mods/window.hpp"
#include "openmoo2/sim/map_counts.hpp"
#include "script_play.hpp"

using namespace openmoo2;
using namespace script_play;

namespace {

constexpr int kTechnology = 0x117, kKnown = 3;

std::shared_ptr<const mods::Mod> everything(const std::string& id = "test.all") {
    const mods::ReadMod read = test::read_mod(test::everything_mod(id));
    INFO((read.problems.empty() ? std::string{} : read.problems.front().sentence(Language::english)));
    REQUIRE(read.mod);
    return read.mod;
}

// What the player answers to the question that waits.
void answer(mods::GameScript& script, std::uint8_t given) {
    REQUIRE(script.asked);
    script.asked->given = given;
}

void learn(sim::TurnState& game, int who, int after) {
    for (int n = after; n < 200; ++n) {
        if (game.players.u8(who, kTechnology + n) != kKnown) {
            game.players.w8(who, kTechnology + n, kKnown);
            return;
        }
    }
    FAIL("everything is known");
}

// A battle of the turn, as its report says it.
void fight(sim::TurnState& game, int star) {
    game.effects.push_back({25, "battles", {1, 0, 1, star, -1, 0}});
    game.effects.push_back({25, sim::kMapCountEffect, {0, 0, 1, star, -1, 0}});
}

std::string first_problem(const mods::ScriptReport& report) {
    return report.problems.empty() ? std::string{} : report.problems.front().sentence(Language::english);
}

}  // namespace

// The answer comes before what has happened, and what a script gives for it is nothing that happens: not in this turn
// and not in the next one.
TEST_CASE("mod everything: the answer first, then what happened, then the end of the turn", "[mods][script][ask]") {
    const auto gives = mod_of(
        "on('turn_start', function() act.ask(1, 'hello', { 'loan', closed = 'loan' }) end)\n"
        "on('answered', function(e) for n = 20, 60 do act.give_technology(e.who, n) end end)",
        "test.gives");
    Played p(std::vector{everything(), gives});
    (void)p.begin();
    (void)p.turn();
    CHECK(p.value("last") == 65);  // asked in the first turn, and nothing happened in it
    CHECK(p.value("known") == 0);
    answer(p.scripts[0], 0);
    learn(p.game, 1, 70);
    fight(p.game, 3);
    (void)p.turn();
    REQUIRE_FALSE(p.stopped());
    REQUIRE_FALSE(p.stopped(1));
    CHECK(p.value("last") == 6345);
    CHECK(p.value("known") == 1);  // his, and none of the forty that the other script has given for an answer
    CHECK(p.value("taken") == 1);
    p.game.effects.clear();
    (void)p.turn();
    CHECK(p.value("last") == 65);
    CHECK(p.value("known") == 1);
    CHECK(p.value("left") == 2);
}

// A turn full of things that happen takes nothing from the answer, which comes before them, nor from the end.
TEST_CASE("mod everything: a full turn leaves the answer and the end of the turn alone", "[mods][script][ask]") {
    Played p(std::vector{everything(), everything("test.second")});
    (void)p.begin();
    for (int turn = 0; turn < 3; ++turn) {
        p.game.effects.clear();
        for (int n = 0; n < 40; ++n) {
            fight(p.game, n % p.game.num_stars);
        }
        for (mods::GameScript& one : p.scripts) {
            answer(one, 0);
        }
        (void)p.turn();
        for (std::size_t s = 0; s < 2; ++s) {
            INFO("turn " << turn << ", script " << s);
            REQUIRE_FALSE(p.stopped(s));
            CHECK(p.value("taken", s) == turn + 1);
            CHECK(p.value("battles", s) == 16 * (turn + 1));
            CHECK(p.value("untold", s) == 24 * (turn + 1));
            CHECK(p.scripts[s].asked.has_value());  // and it has asked the next one
        }
    }
}

// Read again before every step, with a question that is open or answered: nothing of it is lost.
TEST_CASE("mod everything: saved and loaded between all of it", "[mods][script][ask][saves]") {
    const auto play = [](bool pieces) {
        Played p(std::vector{everything(), everything("test.second"), mod_of(on_end("act.add('count', 1)"))});
        const auto reload = [&p, pieces] {
            if (pieces) {
                const auto before = mods::script_lines(p.scripts);
                mods::ReadScripts read = again(p.scripts);
                REQUIRE(read.lost == 0);
                p.scripts = std::move(read.scripts);
                REQUIRE(mods::script_lines(p.scripts) == before);
            }
        };
        (void)p.begin();
        for (int turn = 0; turn < 12; ++turn) {
            reload();
            for (std::size_t s = 0; s < 2; ++s) {
                if ((turn + static_cast<int>(s)) % 3 != 2) {  // and sometimes he closes the box
                    answer(p.scripts[s], static_cast<std::uint8_t>((turn + static_cast<int>(s)) % 3));
                }
            }
            reload();
            p.game.effects.clear();
            if (turn % 2 == 0) {
                fight(p.game, turn);
            }
            learn(p.game, turn % 3, 70);
            (void)p.turn();
        }
        for (std::size_t s = 0; s < 3; ++s) {
            REQUIRE(p.scripts[s].runs());
        }
        CHECK(p.value("known") == 12);
        return std::pair{mods::script_lines(p.scripts), std::move(p.game)};
    };
    const auto whole = play(false), pieces = play(true);
    CHECK(whole.first == pieces.first);
    CHECK(same_game(whole.second, pieces.second));
}

// ---- the trial of the tool ----

TEST_CASE("mod everything: an ordinary script is tried to its end", "[mods][script]") {
    const mods::ScriptReport all = mods::try_script(*everything());
    INFO(first_problem(all));
    CHECK(all.problems.empty());
    CHECK_FALSE(all.cut_short);
    CHECK(all.events == std::vector<std::string>{"turn_start", "turn_end", "colony_founded", "colony_lost",
                                                 "technology_known", "battle_fought", "answered"});
    CHECK(all.runs == 1 + 6 * 200 + 2 * 2);  // its text, each moment in every turn, each answer to the one question
    CHECK(all.window_instructions > 0);

    // One that calculates a lot in every moment: a tenth of what it may.
    std::string busy = "local function work() for i = 1, 45000 do end end\n";
    for (const std::string_view event :
         {"turn_start", "turn_end", "colony_founded", "colony_lost", "technology_known", "battle_fought"}) {
        busy += std::format("on('{}', work)\n", event);
    }
    const mods::ScriptReport much = mods::try_script(*mod_of(busy));
    INFO(first_problem(much));
    CHECK(much.problems.empty());
    CHECK(much.instructions > 45'000);
    CHECK_FALSE(much.cut_short);
}

// Each moment alone is inside of its limit, and together they are more than a turn may have: the game would stop the
// script in its first turn, so its author has to hear it.
TEST_CASE("mod everything: the trial adds up what comes together in one turn", "[mods][script][ask]") {
    const auto works = [](std::string_view event, int much, std::string_view more = {}) {
        return std::format("on('{}', function() {} for i = 1, {} do end end)\n", event, more, much);
    };
    const auto warned = [](const std::string& script) {
        const mods::ScriptReport report = mods::try_script(*mod_of(script));
        INFO(first_problem(report));
        CHECK(report.problems.size() <= 1);
        CHECK(std::ranges::all_of(report.problems, &package::Problem::warning));
        return report.problems.empty() ? std::string{} : report.problems.front().text.en;
    };
    // Whether a game stops it in its first two turns.
    const auto stops = [](const std::string& script) {
        Played p(script);
        (void)p.begin();
        for (int turn = 0; turn < 2 && !p.stopped(); ++turn) {
            if (p.scripts[0].asked) {
                answer(p.scripts[0], 0);
            }
            (void)p.turn();
        }
        return p.stopped();
    };
    const std::string asks = "act.ask(1, 'hello', { 'loan', closed = 'loan' })";
    const std::string both = works("turn_start", 340'000) + works("turn_end", 340'000);
    const std::string more = works("turn_start", 400'000) + works("turn_end", 400'000);
    const std::string hears = works("colony_founded", 1);
    const std::string three =
        works("turn_start", 400'000, asks) + works("turn_end", 400'000) + works("answered", 400'000);
    const std::string_view less = "The game allows 750000, because it also listens to what happens, and stops";
    for (const std::string& good : {both, more, both + hears}) {
        CHECK(warned(good) == "");
        CHECK_FALSE(stops(good));
    }
    CHECK(warned(more + hears).find(less) != std::string::npos);
    CHECK(stops(more + hears));
    CHECK(warned(three).find("The game allows 1250000 and stops") != std::string::npos);
    CHECK(stops(three));
}

// Every script of the page for authors: what an author copies from there has to be right and is tried to its end.
TEST_CASE("mod everything: the samples of the page for authors pass the trial", "[mods][script]") {
    std::ifstream in(OPENMOO2_SOURCE_DIR "/docs/modding/package.md", std::ios::binary);
    REQUIRE(in);
    const std::string page{std::istreambuf_iterator<char>(in), {}};
    int mains = 0, windows = 0, orders = 0;
    constexpr std::string_view kBegins = "```lua", kEnds = "```";
    for (std::size_t at = page.find(kBegins); at != std::string::npos; at = page.find(kBegins, at + 1)) {
        const std::size_t from = at + kBegins.size(), to = page.find(kEnds, from);
        REQUIRE(to != std::string::npos);
        const std::string text = page.substr(from, to - from);
        INFO(text);
        // At the beginning of a line: a comment can name a moment, too.
        const auto listens = [&text](std::string_view moment) {
            return text.find(std::format("\non(\"{}\"", moment)) != std::string::npos;
        };
        const bool panel = listens("panel"), window = panel || listens("page");
        test::ModFiles files = test::mod_files(
            "test.sample", "",
            std::format(R"("variables": [{{"id": "debt", "type": "counter", "max": 50, "each_empire": true}}]{}{})",
                        !window ? ""
                        : panel ? R"(, "shown": ["debt"], "panels": ["map", "colony", "colonies", "fleets"])"
                                : R"(, "shown": ["debt"])",
                        listens("press") ? R"(, "orders": ["press", "my_turn"])" : ""));
        std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
        for (auto& [name, words] : files) {
            if (name.starts_with("text/")) {
                words = R"({"title": "Sample", "loan": "L", "settlers": "S", "loan.ask": "A", "loan.take": "T",
"loan.leave": "N", "debt.head": "H", "debt.text": "{1}", "debt.bar": "B", "turn": "T", "income": "I", "debt": "D {1}",
"here": "{1}", "people": "P", "idle.build": "G"})";
            }
        }
        files.emplace_back("script/main.lua", window ? "on(\"turn_end\", function() end)" : text);
        if (window) {
            files.emplace_back("script/window.lua", text);
        }
        const mods::ReadMod read = test::read_mod(files);
        INFO((read.problems.empty() ? std::string{} : read.problems.front().sentence(Language::english)));
        REQUIRE(read.mod);
        const mods::ScriptReport report = mods::try_script(*read.mod);
        INFO(first_problem(report));
        CHECK(report.problems.empty());
        CHECK_FALSE(report.cut_short);
        ++(window ? windows : mains);
        orders += read.mod->wants_orders() ? 1 : 0;
    }
    CHECK(mains >= 3);
    CHECK(windows >= 1);
    CHECK(orders >= 1);
}

// A measure, not a test: openmoo2_tests "[.everything-perf]". Thirteen empires, eight mods that use everything, each
// with its answer, in a turn with more battles than are told; and their windows after it.
TEST_CASE("mod everything: how long a full turn takes", "[.everything-perf]") {
    sim::NewGameSettings settings;
    settings.players = 13;
    settings.galaxy_size = 3;
    settings.tech_level = 1;
    const auto save = save::build_new_game_save(test::make_input(settings, 1207, test::plain_picks()), "large");
    REQUIRE(save.has_value());
    const auto state = save::to_turn_state(*save, "large");
    REQUIRE(state.has_value());
    std::vector<std::shared_ptr<const mods::Mod>> eight;
    for (int n = 0; n < 8; ++n) {
        eight.push_back(everything(std::format("test.m{}", n)));
    }
    const auto ms = [](auto from) {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
    };
    double turn = 1e9, windows = 1e9;
    for (int round = 0; round < 5; ++round) {  // the best of five: the PC has other work
        Played p(eight);
        p.game = *state;
        (void)p.begin();
        for (int n = 0; n < 200; ++n) {
            fight(p.game, n % p.game.num_stars);
        }
        for (int who = 0; who < 13; ++who) {
            learn(p.game, who, 70);
        }
        for (mods::GameScript& one : p.scripts) {
            answer(one, 0);
        }
        auto from = std::chrono::steady_clock::now();
        (void)p.turn();
        turn = std::min(turn, ms(from));
        const mods::WindowFacts facts{.turn = 2, .own_name = "People"};
        from = std::chrono::steady_clock::now();
        for (const mods::GameScript& one : p.scripts) {
            REQUIRE(one.runs());
            for (const std::string_view panel : {std::string_view{}, std::string_view{"map"}}) {
                REQUIRE(mods::fill_window(*one.mod, one.shown, facts, "en", panel).fault == scripting::Fault::none);
            }
        }
        windows = std::min(windows, ms(from));
    }
    WARN("eight mods with everything, 13 empires: the turn " << turn << " ms, a page and a panel of each " << windows
                                                             << " ms");
}
