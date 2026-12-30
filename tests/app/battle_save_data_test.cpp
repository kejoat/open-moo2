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
// The turn is ended on the program's screens twice: played through, and saved, left and loaded at every question,
// after every few orders of every battle and while its end is still shown (#1118). Both games must be the same, byte
// for byte.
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
#include "battle_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "save_differences.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
namespace fs = std::filesystem;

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
        CHECK(left.ends >= through.battles);
        WARN(content::to_utf8(c.save.filename()) << ": " << through.battles << " battles, " << left.loads
                                                 << " loads, the slowest " << left.slowest_ms << " ms");
        battles += through.battles;

        if (through.battles == 0) {
            fs::remove_all(folder);
            continue;  // only questions
        }
        // To the first battle, then: another game, the menu, a damaged record, Classic.
        std::weak_ptr<const app::TurnRecord> running;  // of the turn that came last; it lives as long as its worker
        const auto to_battle = [&](save::SidecarMode mode, const std::string& from = {}, bool to_question = false,
                                   const std::vector<std::string>& fixes = {}) {
            auto g = open(c.save, from.empty() ? data : from, mode, rules, folder);
            if (!fixes.empty()) {
                REQUIRE(g->session.sidecar);
                g->session.sidecar->options = fixes;
            }
            g->session.in_game = true;
            g->session.game_menu = [game = g.get()] {
                auto menu = app::open_game_menu(game->options, game->session, {});
                REQUIRE(menu);
                return ui::Transition::push(std::move(*menu));
            };
            g->end_turn(c);
            std::size_t next = 0;
            for (int n = 0; n < 4000 && g->shown() != "tactical"; ++n) {
                if (g->session.turn) {
                    running = g->session.turn;
                }
                g->run(10);
                if (!g->session.data_notice.empty() || (to_question && g->shown() == "battle-target")) {
                    return g;  // the turn was given up, or stands at the first question
                }
                if (g->shown() == "hand-over") {
                    g->run(ui::kCallDeafTicks);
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
            // The battle the player fights himself follows the fixes of his game, like one the program fights.
            const std::vector<std::string> fixes{"fix.combat.damage_quirks", "fix.combat.out_of_range_reads",
                                                 "fix.ui.refused_boarding_list"};
            for (const bool on : {true, false}) {
                auto g = to_battle(save::SidecarMode::modern, {}, false,
                                   on ? fixes : std::vector<std::string>{"fix.ui.queue_moves"});
                const auto* run = dynamic_cast<const ui::TacticalScreen&>(*g->stack.top()).run();
                CHECK(run->combat->fix_damage_quirks == on);
                CHECK(run->combat->fix_out_of_range_shot == on);
                CHECK(run->box_lights_weapons == !on);  // the switch of the screen (#1193)
            }
        }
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
            REQUIRE(quits->session.sidecar);
            quits->session.sidecar->options.clear();  // as with the preset "None"
            CHECK(app::leave_program(quits->options, quits->session).kind == ui::Transition::Kind::quit);
            for (const char* name : {"SAVE3.omsave", "SAVE10.omsave"}) {
                auto back = open(folder / name, data, save::SidecarMode::modern, rules, folder);
                back->run(3);
                CHECK(back->shown() == "tactical");
                // Loaded first thing, before any map, with every switch off: the right button works all the same
                // (#1030).
                CHECK_FALSE(back->session.right_button);
                CHECK(app::rule_option_on(back->session, "fix.ui.right_button_after_load") ==
                      std::string_view{name}.starts_with("SAVE3."));
                CHECK(dynamic_cast<const ui::TacticalScreen&>(*back->stack.top()).run()->right_button);
                // With data of another language, too: the same battle, and the names keep their letters (#2149).
                for (const DataLanguage language : content::DataFiles(content::from_utf8(data)).languages()) {
                    INFO("data language " << data_language_word(language).code);
                    auto abroad = open(folder / name, data, save::SidecarMode::modern, rules, folder, language);
                    abroad->run(3);
                    CHECK(abroad->shown() == "tactical");
                    const auto& stars = back->session.save->stars;
                    for (std::size_t s = 0; s < stars.size(); ++s) {
                        CHECK(app::data_name(abroad->session, abroad->session.save->stars[s].name) ==
                              app::data_name(back->session, stars[s].name));
                    }
                }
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
                g.run(ui::kCallDeafTicks + 5);  // the console takes no click at once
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
                        g.run(ui::kCallDeafTicks);
                        g.click({320, 300});
                    }
                }
                CHECK(g.shown() == place);
            };
            {
                // A turn of this run is given up in the middle: nothing of it stays, and the next one starts anew.
                const fs::path held = some / "COMBAT.LBX";
                test::rename_when_free(held, some / "away");
                auto g = to_battle(save::SidecarMode::modern, content::to_utf8(some));
                CHECK(app::data_file_of(g->session.data_notice) == "COMBAT.LBX");
                to_map(*g);
                CHECK_FALSE(g->session.turn);
                CHECK(running.expired());  // nothing keeps the turn that was given up (#1668)
                const fs::path plain = folder / "PLAIN.omsave";
                REQUIRE(app::write_quick_save(g->session, plain).empty());
                CHECK(lines_of(plain).empty());
                const fs::path ten = folder / "SAVE10.omsave";  // still of the battle before
                fs::remove(ten);
                CHECK(app::leave_program(g->options, g->session).kind == ui::Transition::Kind::quit);
                // Nothing of the turn is left, so nothing was played since loading: nothing is written (#1122).
                CHECK((!fs::exists(ten) || lines_of(ten).empty()));
                auto start = open(c.save, data, save::SidecarMode::modern, rules, folder);
                for (std::size_t k = 0; k + 1 < c.start.size(); ++k) {  // as far as the last human's turn
                    start->run(60);
                    start->click(c.start[k]);
                }
                start->run(60);
                CHECK(save_test::differences(app::replay_image(*g->session.save),
                                             app::replay_image(*start->session.save), {}) == "");
                CHECK(g->session.log.to_lines() == start->session.log.to_lines());
                test::rename_when_free(some / "away", held);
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
                test::rename_when_free(some / missing, some / "away");
                g = open(held, content::to_utf8(some), save::SidecarMode::modern, rules, folder);
                g->session.in_game = true;
                const auto game = app::replay_image(*g->session.save);
                const auto log = g->session.log.to_lines();
                for (int n = 0; n < 200 && g->session.data_notice.empty(); ++n) {
                    g->run(5);
                    if (g->shown() == "hand-over" && g->session.data_notice.empty()) {
                        g->run(ui::kCallDeafTicks);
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
                        g->run(ui::kCallDeafTicks);
                        g->click({320, 300});
                    }
                }
                CHECK(app::data_file_of(g->session.data_notice) == missing);
                to_map(*g);
                test::rename_when_free(some / "away", some / missing);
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
                        back->run(ui::kCallDeafTicks);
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

namespace {

// Two people whose warships stand at one star get one of them each at an empty star as well: two battles in one turn
// that do not depend on each other. False: there is no such star, or too few ships.
bool two_battles(app::Session& session, int one, int other) {
    constexpr int kKind = 0x11, kOwner = 0x63, kMode = 0x64, kStar = 0x65, kX = 0x67, kY = 0x69;
    auto next = std::make_shared<save::SaveFile>(*session.save);
    auto state = save::to_turn_state(*next, "two battles");
    REQUIRE(state);
    const auto warships = [&](int owner, int star) {
        std::vector<int> out;
        for (int i = 0; i < state->num_ships; ++i) {
            if (state->ships.u8(i, kOwner) == owner && state->ships.u8(i, kMode) == 0 &&
                state->ships.u8(i, kKind) == 0 && state->ships.u16(i, kStar) == star) {
                out.push_back(i);
            }
        }
        return out;
    };
    int common = -1, empty = -1;
    for (int star = 0; star < state->num_stars; ++star) {
        common = warships(one, star).size() >= 2 && warships(other, star).size() >= 2 ? star : common;
        bool used = false;
        for (int i = 0; i < state->num_ships; ++i) {
            used = used || (state->ships.u8(i, kMode) <= 2 && state->ships.u16(i, kStar) == star);
        }
        for (int p = 0; p < state->num_planets; ++p) {
            used = used || (state->planets.u8(p, 2) == star && state->planets.i16(p, 0) >= 0);
        }
        empty = empty < 0 && !used ? star : empty;
    }
    if (common < 0 || empty < 0) {
        return false;
    }
    for (const int owner : {one, other}) {
        const int ship = warships(owner, common).front();
        state->ships.w16(ship, kStar, empty);
        state->ships.w16(ship, kX, next->stars[static_cast<std::size_t>(empty)].x);
        state->ships.w16(ship, kY, next->stars[static_cast<std::size_t>(empty)].y);
    }
    REQUIRE_FALSE(save::apply_turn_state(*next, *state, "two battles").has_value());
    session.save = std::move(next);
    return true;
}

}  // namespace

// A person whose battle was saved sits at another computer when the game is loaded (#2455): that battle is calculated,
// and the next one of the turn, which opens here, must have nothing of it.
TEST_CASE("battle save: a loaded battle that no screen takes leaves nothing to the next one (#2455)",
          "[app][turn][battle-save][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    int second_battles = 0;
    for (const Case& c : read_cases(content::from_utf8(file))) {
        if (second_battles > 0) {
            break;
        }
        INFO(content::to_utf8(c.save));
        const fs::path folder = test::unique_root("openmoo2-battle-left");
        fs::create_directories(folder);
        auto g = open(c.save, data, save::SidecarMode::modern, rules, folder);
        const auto seats = save::living_seats(*g->session.save);
        if (seats.size() != 2 || !two_battles(g->session, seats[0].empire, seats[1].empire)) {
            fs::remove_all(folder);
            continue;
        }
        const int next_turn = g->session.save->header.stardate_x10 + 1;
        g->until = next_turn;
        g->end_turn(c);
        std::size_t next = 0;
        // To the next battle; false: the turn has none any more.
        const auto to_battle = [&] {
            for (int n = 0; n < 4000 && g->shown() != "tactical"; ++n) {
                g->run(10);
                if (g->session.save->header.stardate_x10 == next_turn) {
                    return false;
                }
                if (g->shown() == "hand-over") {
                    g->run(ui::kCallDeafTicks);
                    g->click({320, 300});
                } else if (g->shown() == "confirm-box") {
                    g->key(ui::Key::character, 'y');
                } else if (g->shown() != "tactical" && g->shown() != "turn-battles") {
                    g->answer(c, next);
                }
            }
            return g->shown() == "tactical";
        };
        const auto battle = [&g] {
            return sim::format_tactical_state(dynamic_cast<const ui::TacticalScreen&>(*g->stack.top()).run()->state);
        };
        if (!to_battle()) {
            fs::remove_all(folder);
            continue;
        }
        for (int n = 0, given = 0; n < 3000 && given < 6 && g->shown() == "tactical"; ++n) {
            auto& screen = dynamic_cast<ui::TacticalScreen&>(*g->stack.top());
            if (screen.waiting()) {
                ++given;
                g->stack.request(screen.order({sim::TacticalOrder::Kind::done}));
            } else if (screen.box_waiting()) {
                g->click({320, 300});
            }
            g->run(1);
        }
        if (g->shown() != "tactical") {
            fs::remove_all(folder);
            continue;
        }
        const std::string old = battle();
        const fs::path held = folder / "LEFT.omsave";
        REQUIRE(app::write_quick_save(g->session, held).empty());
        g = open(held, data, save::SidecarMode::modern, rules, folder);
        g->until = next_turn;
        REQUIRE(g->shown() == "turn-battles");
        g->session.far_people = {seats[0].empire, seats[1].empire};
        g->run(1);  // the turn comes to that battle, and nobody here fights it
        CHECK(g->shown() == "turn-battles");
        g->session.far_people.clear();
        if (to_battle()) {
            ++second_battles;
            CHECK(battle() != old);
        }
        fs::remove_all(folder);
    }
    CHECK(second_battles > 0);
}
