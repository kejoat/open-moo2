// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated proof that a game saved and left in the middle of its battles goes on there (#439,
// docs/design/battle-save.md). Owner's PC only. Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_BATTLE_SAVE_CASES a local text file with one turn per line:
//
//   <save.GAM> [<x>,<y> ... |] <x>,<y> ...     (the save absolute or relative to the case file; before the bar the
//   clicks
//                                              that end the turn, else the TURN button; the clicks in the battle step)
//
// The turn is ended on the program's screens twice: played through, and saved, left and loaded at every question and
// after every few orders of every battle. Both games must be the same, byte for byte.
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

#include "../../src/app/src/game_inputs.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "save_differences.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

struct Case {
    fs::path save;
    std::vector<render::Point> start{{578, 453}};
    std::vector<render::Point> clicks;
};

std::vector<Case> read_cases(const fs::path& file) {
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

std::unique_ptr<Game> open(const fs::path& save, const std::string& data, save::SidecarMode mode,
                           const std::shared_ptr<const content::GameRules>& rules, const fs::path& folder) {
    auto g = std::make_unique<Game>();
    g->options.load = content::to_utf8(save);
    g->options.data_dir = data;
    g->session.rules = rules;
    g->session.game_mode = mode;
    g->session.program_mode = mode;
    g->session.comforts = mode == save::SidecarMode::classic ? ComfortFeatures::none() : ComfortFeatures{};
    g->session.comforts.turn_warning = false;
    g->session.save_dir = folder;
    auto map = app::open_galaxy_map(g->options, g->session);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
    g->stack.push(std::move(*map));
    return g;
}

// An order for the waiting ship, chosen by the state alone.
sim::TacticalOrder order_for(const sim::TacticalState& s, std::mt19937& random) {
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
    std::int64_t slowest_ms = 0;  // loading
};

// Ends the turn; `leave`: saves, leaves and loads again at every place the player is asked something.
Played play(const Case& c, const std::string& data, const std::shared_ptr<const content::GameRules>& rules,
            const fs::path& folder, bool leave) {
    Played out;
    auto g = open(c.save, data, save::SidecarMode::modern, rules, folder);
    const auto before = g->session.save;
    g->until = before->header.stardate_x10 + 1;
    g->end_turn(c);
    std::mt19937 random(439);
    std::size_t next = 0;
    int given = 0;
    std::size_t left_at = 1'000'000;
    bool fresh = false;  // just loaded: do something first
    std::string last;
    const auto reload = [&] {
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
            g->click({320, 300});
            g->run(1);
        }
        g->run(1);
        for (int n = 0; n < 60 && g->shown() == "turn-battles"; ++n) {
            g->run(1);  // a ground battle fades in
        }
        CHECK(g->shown() == where);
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
            auto& screen = dynamic_cast<ui::TacticalScreen&>(*g->stack.top());
            if (last != shown) {
                ++out.battles;
                given = 0;
            }
            last = shown;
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
                g->key(ui::Key::character, 'z');  // AUTO without pictures to the end
                continue;
            }
            g->stack.request(screen.order(order_for(screen.run()->state, random)));
            continue;
        }
        if (shown == "turn-battles" || shown == "hand-over") {
            if (shown == "hand-over") {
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
            g->run(60);
            if (steps() != before_ticks) {
                continue;
            }
        }
        g->run(10);
        fresh = false;
        last = shown;
        if (shown == "ground-combat") {
            g->click({320, 240});
        } else {
            g->answer(c, next);
        }
        g->run(1);
    }
    INFO("shown: " << g->shown());
    CHECK(g->session.save->header.stardate_x10 == before->header.stardate_x10 + 1);
    CHECK_FALSE(g->session.turn);
    out.game = app::replay_image(*g->session.save);
    // The name, the slot and the switches of the battle are the file's, not the game's.
    std::fill_n(out.game.begin() + 0x04, 0x25, std::uint8_t{0});
    out.game[0x43] = 0;
    std::fill_n(out.game.begin() + save::kBattleSwitchOffset, 5, std::uint8_t{0});
    out.log = g->session.log.to_lines();
    return out;
}

}  // namespace

TEST_CASE("battle save: a turn left in the middle of its battles ends like one played through (#439)",
          "[app][turn][battle-save][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    int battles = 0;
    for (const Case& c : read_cases(content::from_utf8(file))) {
        INFO(content::to_utf8(c.save));
        const fs::path folder = test::unique_root("openmoo2-battle-save");
        fs::create_directories(folder);
        const Played through = play(c, data, rules, folder, false);
        const Played left = play(c, data, rules, folder, true);
        CHECK(left.battles >= through.battles);
        CHECK(save_test::differences(left.game, through.game, {}) == "");
        CHECK(left.game == through.game);
        CHECK(left.log == through.log);
        WARN(content::to_utf8(c.save.filename()) << ": " << through.battles << " battles, " << left.loads
                                                 << " loads, the slowest " << left.slowest_ms << " ms");
        battles += through.battles;

        if (through.battles == 0) {
            fs::remove_all(folder);
            continue;  // only questions
        }
        // To the first battle, then: another game, the menu, a damaged record, Classic.
        const auto to_battle = [&](save::SidecarMode mode, const std::string& from = {}, bool to_question = false) {
            auto g = open(c.save, from.empty() ? data : from, mode, rules, folder);
            g->session.in_game = true;
            g->session.game_menu = [game = g.get()] {
                auto menu = app::open_game_menu(game->options, game->session, {});
                REQUIRE(menu);
                return ui::Transition::push(std::move(*menu));
            };
            g->end_turn(c);
            std::size_t next = 0;
            for (int n = 0; n < 4000 && g->shown() != "tactical"; ++n) {
                g->run(10);
                if (!g->session.data_notice.empty() || (to_question && g->shown() == "battle-target")) {
                    return g;  // the turn was given up, or stands at the first question
                }
                if (g->shown() == "hand-over") {
                    g->click({320, 300});
                } else if (g->shown() == "confirm-box") {
                    g->key(ui::Key::character, 'y');
                } else if (g->shown() == "notice-box") {
                    g->click({320, 300});
                } else if (g->shown() != "tactical" && g->shown() != "turn-battles") {
                    g->answer(c, next);
                }
            }
            REQUIRE(g->shown() == "tactical");
            return g;
        };
        {
            // Loading another game drops the turn: the loaded game is not touched by it.
            auto g = to_battle(save::SidecarMode::modern);
            ui::InputEvent escape;
            escape.type = ui::InputEvent::Type::key_down;
            escape.key = ui::Key::escape;
            g->stack.handle(escape);
            CHECK(g->shown() == "game-menu");
            CHECK(app::save_to_slot(g->session, 3, "in battle").empty());
            auto other = app::load_game(g->options, g->session, c.save);
            REQUIRE(other);
            const auto now = g->session.save;
            g->stack.request(std::move(*other).transition());
            g->run(5);
            CHECK(g->session.save == now);
            CHECK_FALSE(g->session.turn);
            // Leaving the program keeps the battle, in the slot of the auto-save.
            auto quits = to_battle(save::SidecarMode::modern);
            CHECK(app::leave_program(quits->options, quits->session).kind == ui::Transition::Kind::quit);
            for (const char* name : {"SAVE3.omsave", "SAVE10.omsave"}) {
                auto back = open(folder / name, data, save::SidecarMode::modern, rules, folder);
                back->run(3);
                CHECK(back->shown() == "tactical");
                auto saved = save::read_remake_save_file(folder / name);
                REQUIRE(saved);
                CHECK_FALSE(saved->turn.empty());
                CHECK_FALSE(save::to_original_save(*saved).has_value());
                // A turn that does not come out as it was: the game goes on before it, with a notice.
                for (std::string& line : saved->turn) {
                    if (line.starts_with("check ")) {
                        line.back() = line.back() == '0' ? '1' : '0';
                    }
                }
                REQUIRE(save::write_remake_save_file(folder / "WRONG.omsave", *saved).has_value());
                auto wrong = open(folder / "WRONG.omsave", data, save::SidecarMode::modern, rules, folder);
                wrong->run(3);
                CHECK(wrong->shown() == "notice-box");
                CHECK((app::hotseat_game(wrong->session) || !wrong->session.turn));  // there the turn starts again
                // Another answer to "whom to attack": the battle never comes, the turn would run to its end (#547).
                auto other_way = *saved;
                bool changed = false;
                for (std::string& line : other_way.turn) {
                    if (!changed && line.starts_with("answer 0 ")) {
                        line = "answer 0 -1 -1";
                        changed = true;
                    }
                }
                if (changed) {
                    REQUIRE(save::write_remake_save_file(folder / "WRONG.omsave", other_way).has_value());
                    wrong = open(folder / "WRONG.omsave", data, save::SidecarMode::modern, rules, folder);
                    const auto own = wrong->session.save;
                    wrong->run(3);
                    CHECK(wrong->shown() == "notice-box");
                    CHECK(wrong->session.save == own);
                }
                saved->turn = {"nonsense"};
                REQUIRE(save::write_remake_save_file(folder / "WRONG.omsave", *saved).has_value());
                wrong = open(folder / "WRONG.omsave", data, save::SidecarMode::modern, rules, folder);
                wrong->run(3);
                CHECK(wrong->shown() == "notice-box");
            }
        }
        {
            // A file of the data is missing for what the turn waits for (#541).
            const fs::path some = folder / "data";
            fs::create_directories(some);
            constexpr std::uintmax_t kLargest = 8U << 20U;  // no videos and music
            for (const auto& f : fs::directory_iterator(content::from_utf8(data))) {
                const std::string name = content::to_upper_ascii(content::to_utf8(f.path().filename()));
                if (f.is_regular_file() && name.ends_with(".LBX") && f.file_size() <= kLargest) {
                    fs::copy_file(f.path(), some / name);
                }
            }
            const auto lines_of = [](const fs::path& held) {
                auto saved = save::read_remake_save_file(held);
                REQUIRE(saved);
                return saved->turn;
            };
            const auto bytes_of = [](const fs::path& held) {
                std::ifstream in(held, std::ios::binary);
                return std::vector<char>{std::istreambuf_iterator<char>(in), {}};
            };
            // Closes the console that calls a human back to his map.
            const auto to_map = [](Game& g) {
                g.run(5);
                if (g.shown() == "hand-over") {
                    g.click({320, 300});
                }
                g.run(60);
                CHECK(g.shown() == "galaxy-map");
            };
            // TURN, and whatever comes until the battle or the question is open.
            const auto go_on = [](Game& g, const std::string& place) {
                g.session.data_notice.clear();
                g.click({578, 453});
                for (int n = 0; n < 200 && g.shown() != place; ++n) {
                    g.run(10);
                    if (g.shown() == "hand-over") {
                        g.click({320, 300});
                    }
                }
                CHECK(g.shown() == place);
            };
            {
                // A turn of this run is given up in the middle: nothing of it stays, and the next one starts anew.
                const fs::path held = some / "COMBAT.LBX";
                fs::rename(held, some / "away");
                auto g = to_battle(save::SidecarMode::modern, content::to_utf8(some));
                CHECK(app::data_file_of(g->session.data_notice) == "COMBAT.LBX");
                to_map(*g);
                CHECK_FALSE(g->session.turn);
                const fs::path plain = folder / "PLAIN.omsave";
                REQUIRE(app::write_quick_save(g->session, plain).empty());
                CHECK(lines_of(plain).empty());
                CHECK(app::leave_program(g->options, g->session).kind == ui::Transition::Kind::quit);
                CHECK(lines_of(folder / "SAVE10.omsave").empty());
                auto start = open(c.save, data, save::SidecarMode::modern, rules, folder);
                for (std::size_t k = 0; k + 1 < c.start.size(); ++k) {  // as far as the last human's turn
                    start->run(60);
                    start->click(c.start[k]);
                }
                start->run(60);
                CHECK(save_test::differences(app::replay_image(*g->session.save),
                                             app::replay_image(*start->session.save), {}) == "");
                CHECK(g->session.log.to_lines() == start->session.log.to_lines());
                fs::rename(some / "away", held);
                g->session.data_notice.clear();
                g->click({578, 453});
                g->run(1);
                REQUIRE(g->session.turn);
                CHECK_FALSE(g->session.turn->again);
                CHECK(g->session.turn->steps.empty());
            }
            // A game that was saved in its turn: the record stays in the game and in every save until it can go on.
            for (const auto& [place, missing] : {std::pair<std::string, std::string>{"tactical", "COMBAT.LBX"},
                                                 {"tactical", "SHIPNAME.LBX"},
                                                 {"battle-target", "CONFIRM.LBX"},
                                                 {"battle-target", "SHIPNAME.LBX"}}) {
                INFO("saved at " << place << ", without " << missing);
                auto g = to_battle(save::SidecarMode::modern, {}, place == "battle-target");
                if (g->shown() != place) {
                    continue;  // this turn asks for no target
                }
                if (place == "tactical") {
                    const auto waits = [&g] {
                        for (int n = 0; n < 3000 && g->shown() == "tactical"; ++n) {
                            if (dynamic_cast<const ui::TacticalScreen&>(*g->stack.top()).waiting()) {
                                return true;
                            }
                            g->run(1);
                        }
                        return false;
                    };
                    // An order, so that the place is not the battle's start; a battle that is over then: its start.
                    if (!waits()) {
                        continue;  // the player never comes to a turn in this battle
                    }
                    g->stack.request(
                        dynamic_cast<ui::TacticalScreen&>(*g->stack.top()).order({sim::TacticalOrder::Kind::done}));
                    g->run(1);
                    if (!waits()) {
                        g = to_battle(save::SidecarMode::modern);
                        REQUIRE(waits());
                    }
                }
                const auto battle = [](Game& game) {
                    const auto* screen = dynamic_cast<const ui::TacticalScreen*>(game.stack.top());
                    return screen != nullptr ? sim::format_tactical_state(screen->run()->state) : std::string{};
                };
                const std::string state = battle(*g);
                const fs::path held = folder / "IN.omsave";
                REQUIRE(app::write_quick_save(g->session, held).empty());
                const auto lines = lines_of(held);
                REQUIRE_FALSE(lines.empty());
                const auto on_disk = bytes_of(held);
                g.reset();
                fs::rename(some / missing, some / "away");
                g = open(held, content::to_utf8(some), save::SidecarMode::modern, rules, folder);
                g->session.in_game = true;
                const auto game = app::replay_image(*g->session.save);
                const auto log = g->session.log.to_lines();
                for (int n = 0; n < 200 && g->session.data_notice.empty(); ++n) {
                    g->run(5);
                    if (g->shown() == "hand-over" && g->session.data_notice.empty()) {
                        g->click({320, 300});
                    }
                }
                CHECK(app::data_file_of(g->session.data_notice) == missing);
                to_map(*g);
                REQUIRE(g->session.turn);
                CHECK(g->session.turn->kept);
                CHECK((app::replay_image(*g->session.save) == game));
                CHECK(g->session.log.to_lines() == log);
                // No order may make another turn of it.
                CHECK_FALSE(app::issue_command(g->session, {.player = g->session.viewer,
                                                            .order = sim::NameStar{.star = 0, .name = "NEW"}})
                                .ok());
                // Saving, and leaving while the notice is open, keep the record; the file itself is not touched.
                const fs::path again = folder / "AGAIN.omsave";
                g->session.comforts.save_in_battle = false;  // the switch is about new saves in a battle
                REQUIRE(app::write_quick_save(g->session, again).empty());
                CHECK(lines_of(again) == lines);
                g->session.comforts.save_in_battle = true;
                CHECK(app::leave_program(g->options, g->session).kind == ui::Transition::Kind::quit);
                CHECK(lines_of(folder / "SAVE10.omsave") == lines);
                CHECK((bytes_of(held) == on_disk));
                // TURN without the file: the same again.
                g->session.data_notice.clear();
                g->click({578, 453});
                for (int n = 0; n < 200 && g->session.data_notice.empty(); ++n) {
                    g->run(5);
                    if (g->shown() == "hand-over" && g->session.data_notice.empty()) {
                        g->click({320, 300});
                    }
                }
                CHECK(app::data_file_of(g->session.data_notice) == missing);
                to_map(*g);
                fs::rename(some / "away", some / missing);
                go_on(*g, place);
                CHECK(battle(*g) == state);
                REQUIRE(g->session.turn);
                CHECK_FALSE(g->session.turn->kept);
                REQUIRE(app::write_quick_save(g->session, again).empty());
                CHECK(lines_of(again) == lines);
                // The save made while the file was missing opens there too.
                auto back = open(folder / "SAVE10.omsave", data, save::SidecarMode::modern, rules, folder);
                for (int n = 0; n < 100 && back->shown() != place; ++n) {
                    back->run(5);
                    if (back->shown() == "hand-over") {
                        back->click({320, 300});
                    }
                }
                CHECK(back->shown() == place);
                CHECK(battle(*back) == state);
            }
        }
        {
            // Classic: Escape does nothing in a battle, and leaving keeps the game from before the turn.
            auto g = to_battle(save::SidecarMode::classic);
            const auto own = g->session.save;
            ui::InputEvent escape;
            escape.type = ui::InputEvent::Type::key_down;
            escape.key = ui::Key::escape;
            g->stack.handle(escape);
            CHECK(g->shown() == "tactical");
            REQUIRE(app::write_auto_save(g->session).empty());
            g.reset();
            auto back = open(folder / "SAVE10.GAM", data, save::SidecarMode::classic, rules, folder);
            CHECK(back->shown() == (app::hotseat_game(back->session) ? "turn-battles" : "galaxy-map"));
            CHECK_FALSE((back->session.turn && back->session.turn->again));
            CHECK(back->session.save->header.rng_seed == own->header.rng_seed);
        }
        fs::remove_all(folder);
    }
    CHECK(battles > 0);
}
