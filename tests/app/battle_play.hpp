// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Plays a turn with its battles on the program's screens, straight through or saved, left and loaded at every question,
// after every few orders and while the end of a battle is still shown (#439, #1118). For the tests with the player's
// data (battle_save_data_test.cpp, wide_game_data_test.cpp).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/battle_log.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::test {

namespace fs = std::filesystem;

// The scripts of campaigns the player of these games has allowed before (Session::options); empty = none.
inline std::string scripts_allowed_in_tests{};

struct Case {
    fs::path save;
    std::vector<render::Point> start{{578, 453}};
    std::vector<render::Point> clicks;
};

inline std::vector<Case> read_cases(const fs::path& file) {
    std::ifstream in(file);
    REQUIRE(in);
    std::vector<Case> out;
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::string save;
        if (!(words >> save) || save[0] == '#') {
            continue;
        }
        Case c;
        c.save = file.parent_path() / content::from_utf8(save);
        for (std::string word; words >> word;) {
            if (word == "|") {
                c.start = std::exchange(c.clicks, {});
                continue;
            }
            const std::size_t comma = word.find(',');
            REQUIRE(comma != std::string::npos);
            c.clicks.push_back({std::stoi(word.substr(0, comma)), std::stoi(word.substr(comma + 1))});
        }
        out.push_back(std::move(c));
    }
    return out;
}

// The parts of the running program; the session outlives the screens.
struct Game {
    app::Options options;
    app::Session session;
    ui::ScreenStack stack;

    void click(render::Point at) {
        ui::InputEvent e;
        e.pos = at;
        e.button = ui::MouseButton::left;
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            stack.handle(e);
        }
    }
    // Stops when the turn has ended: the windows of the new turn change the game by the clock.
    void run(int ticks) {
        for (int n = 0; n < ticks && !stack.finished() && session.save->header.stardate_x10 < until; ++n) {
            stack.tick();
        }
    }
    void key(ui::Key k, char c = 0) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = k;
        e.character = c;
        stack.handle(e);
    }
    int until = 1'000'000;  // stardate x 10
    // Ends the turn; several humans end theirs one after the other.
    void end_turn(const Case& c) {
        for (const render::Point p : c.start) {
            run(60);
            click(p);
        }
    }
    // Something for the question that is open: the clicks of the case first, then one place of the picture after the
    // other until one of them is an answer.
    void answer(const Case& c, std::size_t& next) {
        const std::size_t steps = session.turn ? session.turn->steps.size() : 0;
        if (steps != std::exchange(steps_, steps)) {
            tries_ = 0;
        }
        const int n = tries_++;
        if (next < c.clicks.size()) {
            click(c.clicks[next++]);
        } else if (n >= 21 * 17) {
            key(ui::Key::escape);
        } else {
            click({170 + n % 21 * 13, 180 + n / 21 % 17 * 11});
        }
    }
    std::size_t steps_ = 0;
    int tries_ = 0;
    [[nodiscard]] std::string shown() { return std::string{stack.top()->name()}; }
};

inline std::unique_ptr<Game> open(const fs::path& save, const std::string& data, save::SidecarMode mode,
                                  const std::shared_ptr<const content::GameRules>& rules, const fs::path& folder,
                                  DataLanguage language = DataLanguage::automatic, bool for_others = false) {
    auto g = std::make_unique<Game>();
    g->options.net_port = for_others ? 47624 : 0;  // --host: a saved network game opens without its question
    g->session.data_language = language;
    g->options.load = content::to_utf8(save);
    g->options.data_dir = data;
    g->session.rules = rules;
    g->session.game_mode = mode;
    g->session.program_mode = mode;
    g->session.comforts = mode == save::SidecarMode::classic ? ComfortFeatures::none() : ComfortFeatures{};
    g->session.comforts.turn_warning = false;
    g->session.comforts.campaign_goals = false;  // its lines after loading would take the first click
    g->session.save_dir = folder;
    g->session.options.allowed_scripts = scripts_allowed_in_tests;
    auto map = app::open_galaxy_map(g->options, g->session);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
    g->stack.push(std::move(*map));
    return g;
}

// An order for the waiting ship, chosen by the state alone.
inline sim::TacticalOrder order_for(const sim::TacticalState& s, std::mt19937& random) {
    using Kind = sim::TacticalOrder::Kind;
    const auto ship = static_cast<int>(random() % static_cast<unsigned>(s.combat.count));
    switch (random() % 6) {
        case 0:
        case 1:
            for (int tries = 0; tries < 400; ++tries) {
                const int x = static_cast<int>(random() % sim::kTacticalGridW);
                const int y = static_cast<int>(random() % sim::kTacticalGridH);
                if (s.grid[static_cast<std::size_t>(x * sim::kTacticalGridH + y)] == sim::kGridLegal) {
                    return {Kind::move, x, y};
                }
            }
            return {Kind::done};
        case 2:
        case 3:
            return {Kind::fire_ship, ship};
        case 4:
            return {Kind::weapon_state, static_cast<int>(random() % 8)};
        default:
            return {Kind::done};
    }
}

struct Played {
    app::ReplayBytes game{};
    std::vector<std::string> log{};
    int battles = 0;
    int loads = 0;
    int ends = 0;                 // of them while the end of a battle was shown
    std::int64_t slowest_ms = 0;  // loading
};

// Ends the turn; `leave`: saves, leaves and loads again at every place the player is asked something.
inline Played play(const Case& c, const std::string& data, const std::shared_ptr<const content::GameRules>& rules,
                   const fs::path& folder, bool leave) {
    Played out;
    auto g = open(c.save, data, save::SidecarMode::modern, rules, folder);
    const auto before = g->session.save;
    std::shared_ptr<const app::TurnRecord> fights;
    g->until = before->header.stardate_x10 + 1;
    g->end_turn(c);
    std::mt19937 random(439);
    std::size_t next = 0;
    int given = 0;
    std::size_t left_at = 1'000'000;
    bool fresh = false;  // just loaded: do something first
    bool end_left = false;
    std::string last;
    const auto reload = [&](bool over = false) {  // `over`: the battle has ended, what comes next may open
        const fs::path file = folder / "QUICKSAVE.omsave";
        const std::string error = app::write_quick_save(g->session, file);
        INFO(error);
        REQUIRE(error.empty());
        const std::string where = g->shown();
        const auto [steps, tries] = std::pair{g->steps_, g->tries_};
        g.reset();
        const auto from = std::chrono::steady_clock::now();
        g = open(file, data, save::SidecarMode::modern, rules, folder);
        CHECK(g->shown() == "turn-battles");
        g->until = before->header.stardate_x10 + 1;
        g->run(1);
        out.slowest_ms = std::max<std::int64_t>(
            out.slowest_ms,
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - from).count());
        if (g->shown() == "hand-over") {  // nobody knows who sits at the computer now
            g->run(ui::kCallDeafTicks);   // it takes no click at once
            g->click({320, 300});
            g->run(1);
        }
        g->run(1);
        for (int n = 0; n < 60 && g->shown() == "turn-battles"; ++n) {
            g->run(1);  // a ground battle fades in
        }
        CHECK((over || g->shown() == where));
        g->steps_ = steps;
        g->tries_ = tries;
        ++out.loads;
        fresh = true;
    };
    for (int n = 0; n < 60000; ++n) {
        const std::string shown = g->shown();
        if (shown == "galaxy-map" || g->session.save->header.stardate_x10 != before->header.stardate_x10) {
            break;
        }
        if (shown == "tactical") {
            if (!leave && !app::hotseat_game(g->session)) {
                fights = g->session.turn;
            }
            auto& screen = dynamic_cast<ui::TacticalScreen&>(*g->stack.top());
            if (last != shown) {
                ++out.battles;
                given = 0;
                end_left = false;
            }
            last = shown;
            if (leave && screen.ended() && !std::exchange(end_left, true)) {
                ++out.ends;
                reload(true);
                continue;
            }
            if (!screen.waiting()) {
                if (screen.box_waiting()) {
                    g->click({320, 300});
                }
                g->run(1);
                continue;
            }
            if (leave && !fresh && given % 4 == 0) {
                const std::string battle = sim::format_tactical_state(screen.run()->state);
                reload();
                g->run(2);
                const auto& again = dynamic_cast<const ui::TacticalScreen&>(*g->stack.top());
                REQUIRE(again.waiting());
                CHECK(sim::format_tactical_state(again.run()->state) == battle);
                continue;
            }
            fresh = false;
            if (++given > 24) {
                g->run(ui::kMarkRestTicks + 1);   // the key rests when a ship has just got its turn (#2052)
                g->key(ui::Key::character, 'z');  // AUTO without pictures to the end
                continue;
            }
            g->stack.request(screen.order(order_for(screen.run()->state, random)));
            continue;
        }
        if (shown == "turn-battles" || shown == "hand-over") {
            if (shown == "hand-over") {
                g->run(ui::kCallDeafTicks);
                g->click({320, 300});
            }
            g->run(1);
            continue;
        }
        if (shown == "notice-box" || shown == "warning-box" || shown == "confirm-box") {
            g->key(ui::Key::character, 'y');  // a refused order or answer, a treaty that would be broken
            g->run(30);
            continue;
        }
        const auto steps = [&g] { return g->session.turn ? g->session.turn->steps.size() : 0; };
        if (leave && g->session.turn && g->session.turn->waits && std::exchange(left_at, steps()) != steps()) {
            reload();  // once at every question, and between two bombs
            continue;
        }
        if (shown == "colony-popup") {  // bombs fall by the clock: all of them, then the answer
            const std::size_t before_ticks = steps();
            if (dynamic_cast<const ui::ColonyPopup&>(*g->stack.top()).bombing() == sim::BombingState::halted) {
                g->run(60);  // loaded: none falls before the player says so (#2188)
                CHECK(steps() == before_ticks);
                const render::Rect on = g->stack.top()->held_buttons().at(1).field;
                g->click({on.x + on.w / 2, on.y + on.h / 2});
            }
            g->run(60);
            if (steps() != before_ticks) {
                continue;
            }
        }
        g->run(10);
        fresh = false;
        last = shown;
        if (shown == "ground-combat" || shown == "science") {
            g->click({320, 240});
        } else {
            g->answer(c, next);
        }
        g->run(1);
    }
    INFO("shown: " << g->shown() << ", notice: " << g->session.data_notice);
    CHECK(g->session.save->header.stardate_x10 == before->header.stardate_x10 + 1);
    CHECK_FALSE(g->session.turn);
    // The uninterrupted game must have one report per fight (one that is given up is worked out at once and has it from
    // there). The reload test compares the whole log.
    if (fights) {
        const auto played = std::ranges::count_if(
            fights->steps, [](const app::TurnStep& step) { return step.kind == app::TurnStep::Kind::battle; });
        constexpr int kFirstStardate = 35000;
        const int turn = static_cast<int>(save::full_stardate(*before)) + 1 - kFirstStardate;
        const std::string start = app::battle_report_start(g->session);  // in the language of the data (#2797)
        const auto reports = std::ranges::count_if(g->session.log.events(), [turn, &start](const TurnEvent& e) {
            return e.turn == turn && e.kind == EventKind::fleet && e.text.starts_with(start);
        });
        CHECK(reports == played);
    }
    out.game = app::replay_image(*g->session.save);
    // The name, the slot and the switches of the battle are the file's, not the game's.
    std::fill_n(out.game.begin() + 0x04, 0x25, std::uint8_t{0});
    out.game[0x43] = 0;
    std::fill_n(out.game.begin() + save::kBattleSwitchOffset, 5, std::uint8_t{0});
    out.log = g->session.log.to_lines();
    return out;
}

}  // namespace openmoo2::test
