// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Saving in a battle without game data (#439, docs/design/battle-save.md): the moves a screen writes down give the same
// battle again, byte for byte, and a battle that is saved and loaded again and again ends like one played through.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../sim/tactical_cases.inc"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/comfort_features.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/tactical_moves.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/battle_windows.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

using namespace openmoo2;
namespace sf = sim::sf;

namespace {

using Order = sim::TacticalOrder;
using Random = std::mt19937;

struct Rules {
    sim::CombatRules combat;
    sim::TacticalRules tactical;
};

const Rules& classic() {
    static const Rules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        const auto c = sim::CombatRules::from_rule_file(*file);
        const auto t = sim::TacticalRules::from_rule_file(*file);
        REQUIRE(c.has_value());
        REQUIRE(t.has_value());
        return Rules{*c, *t};
    }();
    return rules;
}

int pick(Random& random, int n) {
    return static_cast<int>(random() % static_cast<unsigned>(std::max(n, 1)));
}

// Battle `number`: one of the invented set-ups with its own random state, humans, initiative and fuller ships.
std::unique_ptr<ui::TacticalRun> battle(unsigned number) {
    Random random(number);
    constexpr std::size_t kCases = std::size(sim::tactical_cases::kBattles);
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[number % kCases].state);
    REQUIRE(file.has_value());
    auto run = std::make_unique<ui::TacticalRun>();
    run->state = file->state;
    run->pictures = file->pictures;
    run->combat = &classic().combat;
    run->rules = &classic().tactical;
    run->in_turn = true;
    run->max_rounds = 12;
    sim::CombatState& c = run->state.combat;
    c.rng.set_seed(static_cast<std::uint32_t>(random()));
    constexpr int kHuman = 0x64;
    const bool two = number % 3 == 0;
    for (int p = 0; p < c.players.count(); ++p) {
        c.players.w8(p, sim::pf::control, p == c.attacker_player || (two && p == c.defender_player) ? kHuman : 1);
    }
    run->state.auto_attacker = 0;
    run->state.auto_defender = 0;
    run->state.initiative = number % 4 == 1 ? 1 : 0;
    for (int k = 1; k < c.count; ++k) {
        c.ships.w8(k, sf::drive, 2);
        c.ships.w8(k, sf::base_speed, 12);
        c.ships.w16(k, sf::speed, 12);
        c.ships.w16(k, sf::drive_hp, 10);
        c.ships.w16(k, sf::drive_max, 10);
    }
    return run;
}

std::unique_ptr<ui::TacticalScreen> open_screen(std::unique_ptr<ui::TacticalRun> run, std::int32_t width,
                                                std::int32_t height = 480) {
    if (!run->moves) {
        run->moves = std::make_shared<sim::TacticalMoves>();
    }
    auto setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
    auto screen =
        std::make_unique<ui::TacticalScreen>(std::move(setup), std::make_shared<ui::TacticalArt>(), std::move(run));
    screen->set_canvas({width, height});
    return screen;
}

// The moves as a save holds them.
std::shared_ptr<sim::TacticalMoves> through_text(const sim::TacticalMoves& moves) {
    auto out = std::make_shared<sim::TacticalMoves>();
    for (const std::string& line : moves.lines()) {
        INFO(line);
        REQUIRE(out->read(line));
    }
    CHECK(out->list == moves.list);
    out->camera = moves.camera;
    out->open_boxes = moves.open_boxes;  // the record holds it in a line of its own
    out->to_wait = moves.to_wait;        // this too
    return out;
}

// The battle `number` after the moves, ready for a new screen.
std::unique_ptr<ui::TacticalRun> loaded(unsigned number, const sim::TacticalMoves& moves) {
    auto run = battle(number);
    run->moves = through_text(moves);
    run->battle = std::make_unique<sim::TacticalBattle>(run->state, *run->combat, *run->rules, run->pictures,
                                                        sim::TacticalOptions{});
    const sim::PlayedMoves played = sim::play_moves(*run->battle, *run->moves, run->max_rounds, {},
                                                    ui::keep_open_boxes(*run, run->moves->open_boxes));
    INFO(played.problem);
    REQUIRE(played.problem.empty());
    run->rounds = played.rounds;
    run->result = played.result;
    return run;
}

// An order that may or may not be allowed.
Order any_order(const sim::TacticalState& s, Random& random) {
    using Kind = Order::Kind;
    const int ship = pick(random, s.combat.count);
    switch (pick(random, 16)) {
        case 0:
        case 1:
        case 2: {  // a cell the ship can fly to
            std::vector<std::pair<int, int>> cells;
            for (int x = 0; x < sim::kTacticalGridW; ++x) {
                for (int y = 0; y < sim::kTacticalGridH; ++y) {
                    if (s.grid[static_cast<std::size_t>(x * sim::kTacticalGridH + y)] == sim::kGridLegal) {
                        cells.emplace_back(x, y);
                    }
                }
            }
            if (cells.empty()) {
                return {Kind::done};
            }
            const auto [x, y] = cells[static_cast<std::size_t>(pick(random, static_cast<int>(cells.size())))];
            return {Kind::move, x, y};
        }
        case 3:
        case 4:
        case 5:
        case 6:
            return {Kind::fire_ship, ship};
        case 7:
            return {Kind::fire_stack, pick(random, 20)};
        case 8:
            return {Kind::weapon_state, pick(random, 8)};
        case 9:
            return {Kind::turn, pick(random, sim::kTacticalGridW), pick(random, sim::kTacticalGridH)};
        case 10:
            return {Kind::scroll, pick(random, 7) - 3, pick(random, 7) - 3};
        case 11:
            return {Kind::look, pick(random, sim::kTacticalGridW), pick(random, sim::kTacticalGridH)};
        case 12:
            return pick(random, 2) == 0 ? Order{Kind::wait} : Order{Kind::select, ship};
        case 13:
            return pick(random, 6) == 0 ? Order{Kind::self_destruct} : Order{Kind::board_mode};
        case 14:
            return pick(random, 3) == 0 ? Order{Kind::retreat} : Order{Kind::capture, ship, 1};
        default:
            return pick(random, 4) == 0 ? Order{Kind::end_turn} : Order{Kind::done};
    }
}

void to_wait(ui::TacticalScreen& screen) {
    for (int k = 0; k < 20000 && !screen.waiting() && !(screen.ended() && !screen.animating()); ++k) {
        if (screen.box_waiting()) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::key_down;
            e.key = ui::Key::escape;
            screen.handle(e);
        }
        screen.tick();
    }
}

void type(ui::TacticalScreen& screen, char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    screen.handle(e);
}

}  // namespace

TEST_CASE("battle save: battles saved and loaded over and over end like battles played through (#439)",
          "[ui][tactical][battle-save]") {
    int ended = 0;
    int stacks = 0;
    for (unsigned number = 0; number < 60; ++number) {
        INFO("battle " << number);
        // The original's canvas, a wide one, a tall one and both.
        constexpr std::array<render::Size, 4> kSizes{{{640, 480}, {1120, 480}, {640, 600}, {960, 540}}};
        const auto [width, height] = kSizes.at(number % kSizes.size());
        const auto through = open_screen(battle(number), width, height);
        auto again = open_screen(battle(number), width, height);
        Random random(number + 1000);
        for (int k = 0; k < 120 && !through->ended(); ++k) {
            to_wait(*through);
            to_wait(*again);
            INFO("order " << k);
            REQUIRE(sim::compare_tactical_states(again->run()->state, through->run()->state).empty());
            REQUIRE(again->ended() == through->ended());
            REQUIRE(again->run()->moves->list == through->run()->moves->list);
            if (through->ended()) {
                break;
            }
            if (pick(random, 3) == 0) {
                const auto saved = again->run()->moves;
                again.reset();  // the player leaves
                CHECK(saved->state == nullptr);
                again = open_screen(loaded(number, *saved), width, height);
                to_wait(*again);
                // The larger view stands where it was, too.
                CHECK(again->setup().view_x == through->setup().view_x);
                CHECK(again->setup().view_y == through->setup().view_y);
                CHECK(again->setup().layers == through->setup().layers);
            }
            const Order order = k > 90 ? Order{Order::Kind::auto_play} : any_order(through->run()->state, random);
            INFO(sim::format_tactical_order(order));
            through->order(order);
            again->order(order);
            const sim::RecordTable& flying = through->run()->state.combat.stacks;
            for (int m = 0; m < flying.count(); ++m) {
                stacks += flying.i16(m, sim::mf::weapon) > 0 ? 1 : 0;
            }
        }
        ended += through->ended() ? 1 : 0;
    }
    CHECK(ended > 20);
    CHECK(stacks > 0);  // some were saved with missiles in flight
}

// The key for all ships of a side: those that have not come up yet wait after loading, too, without being asked.
TEST_CASE("battle save: ships that are still to wait do so after loading (#1154)", "[ui][tactical][battle-save]") {
    using WaitAll = ui::TacticalScreen::WaitAll;
    int kept = 0;
    for (unsigned number = 1; number < 80; number += 4) {  // the battles with ship initiative
        INFO("battle " << number);
        const auto screen = open_screen(battle(number), 640);
        to_wait(*screen);
        for (int turn = 0; turn < 12 && screen->waiting(); ++turn) {
            INFO("turn " << turn);
            if (screen->let_all_wait() == WaitAll::started) {
                const sim::TacticalMoves& moves = *screen->run()->moves;
                const std::vector<int> left = moves.to_wait;
                const auto again = open_screen(loaded(number, moves), 640);
                CHECK(again->run()->moves->to_wait == left);
                to_wait(*again);
                to_wait(*screen);
                CHECK(sim::format_tactical_state(again->run()->state) ==
                      sim::format_tactical_state(screen->run()->state));
                CHECK(again->run()->moves->to_wait == moves.to_wait);
                kept += left.empty() ? 0 : 1;
            }
            screen->order({Order::Kind::done});
            to_wait(*screen);
        }
    }
    CHECK(kept > 0);
}

// Until a ship really asks: one that comes up while something moves passes its turn on in the tick after that.
void to_asked(ui::TacticalScreen& screen) {
    to_wait(screen);
    for (int k = 0; k < 100 && screen.waiting(); ++k) {
        const std::vector<int>& told = screen.run()->moves->to_wait;
        if (std::ranges::find(told, screen.run()->state.current) == told.end()) {
            return;
        }
        screen.tick();
        to_wait(screen);
    }
}

// Two people at one computer: a ship of the first one, one of the second, one of the first, with a load in between.
TEST_CASE("battle save: after loading the key of a second person leaves the first one's ships waiting (#2191)",
          "[ui][tactical][battle-save]") {
    using WaitAll = ui::TacticalScreen::WaitAll;
    int met = 0;
    for (unsigned number = 9; number < 600; number += 12) {  // the battles with ship initiative and two people
        INFO("battle " << number);
        const auto screen = open_screen(battle(number), 640);
        const auto side = [&screen] {
            const sim::TacticalState& s = screen->run()->state;
            return static_cast<int>(s.combat.ships.u8(s.current, sf::owner));
        };
        to_asked(*screen);
        for (int turn = 0; turn < 12 && screen->waiting(); ++turn) {
            INFO("turn " << turn);
            const int one = side();
            if (screen->let_all_wait() == WaitAll::started) {
                to_asked(*screen);
                const std::vector<int> left = screen->run()->moves->to_wait;
                if (screen->waiting() && side() != one && !left.empty()) {
                    const int two = side();
                    const auto again = open_screen(loaded(number, *screen->run()->moves), 640);
                    to_asked(*again);
                    for (ui::TacticalScreen* const s : {screen.get(), again.get()}) {
                        REQUIRE(s->let_all_wait() == WaitAll::started);
                        to_asked(*s);
                        const sim::TacticalState& now = s->run()->state;
                        // A ship that was told to wait is asked only when nobody is left to wait for.
                        if (s->waiting() && !ui::battle_ships_to_move(now, two).empty()) {
                            CHECK(std::ranges::find(left, now.current) == left.end());
                            ++met;
                        }
                    }
                    CHECK(sim::format_tactical_state(again->run()->state) ==
                          sim::format_tactical_state(screen->run()->state));
                }
            }
            screen->order({Order::Kind::done});
            to_asked(*screen);
        }
    }
    CHECK(met > 0);
}

TEST_CASE("battle save: at any moment the moves give the battle as it stands (#439)", "[ui][tactical][battle-save]") {
    for (unsigned number = 0; number < 30; ++number) {
        INFO("battle " << number);
        const auto screen = open_screen(battle(number), 640);
        Random random(number + 5000);
        for (int k = 0; k < 40 && !screen->ended(); ++k) {
            for (int t = pick(random, 90); t > 0; --t) {
                screen->tick();
            }
            if (screen->waiting()) {
                if (pick(random, 5) == 0) {
                    type(*screen, 'a');
                } else {
                    screen->order(any_order(screen->run()->state, random));
                }
            } else if (screen->auto_on() && pick(random, 3) == 0) {
                type(*screen, 'a');  // takes the ships back while the computer plays them
            }
            const auto run = loaded(number, *screen->run()->moves);
            REQUIRE(sim::compare_tactical_states(run->state, screen->run()->state).empty());
        }
    }
}

// Ticks until a result box waits or a ship waits for its order.
void to_box(ui::TacticalScreen& screen) {
    for (int k = 0; k < 20000 && !screen.box_waiting() && !screen.waiting() && !(screen.ended() && !screen.animating());
         ++k) {
        screen.tick();
    }
}

TEST_CASE("battle save: a result box that waits shows again after loading (#548)", "[ui][tactical][battle-save]") {
    int boxes = 0;
    for (unsigned number = 0; number < 400; ++number) {
        INFO("battle " << number);
        auto screen = open_screen(battle(number), 640);
        Random random(number + 9000);
        for (int k = 0; k < 150; ++k) {
            to_box(*screen);
            if (screen->box_waiting()) {
                INFO("order " << k);
                const auto saved = through_text(*screen->run()->moves);
                REQUIRE(saved->open_boxes > 0);
                ui::InputEvent close;
                close.type = ui::InputEvent::Type::key_down;
                close.key = ui::Key::escape;
                // A new screen hears its canvas and its pointer before the battle starts: the number of the boxes that
                // wait must outlive both (#1101).
                for (const auto& [width, system] :
                     {std::pair{640, false}, std::pair{640, true}, std::pair{1280, false}, std::pair{1280, true}}) {
                    INFO("width " << width << ", the system's pointer " << system);
                    auto again = open_screen(loaded(number, *saved), width);
                    again->set_system_pointer(system);
                    CHECK(again->run()->moves->open_boxes == saved->open_boxes);
                    to_box(*again);
                    REQUIRE(again->box_waiting());
                    CHECK(again->run()->moves->open_boxes == saved->open_boxes);
                    CHECK(again->ended() == screen->ended());
                    CHECK(sim::compare_tactical_states(again->run()->state, screen->run()->state).empty());
                    // As if this box had ended the battle: it shows all the same, and the end is told once.
                    auto over = loaded(number, *saved);
                    over->result = 1;
                    int told = 0;
                    over->on_end = [&told](const ui::TacticalRun&, int, int, std::string_view) { ++told; };
                    auto last = open_screen(std::move(over), width);
                    last->set_system_pointer(system);
                    to_box(*last);
                    REQUIRE(last->box_waiting());
                    CHECK(last->ended());
                    CHECK(told == 1);
                    again->handle(close);
                }
                // While the pictures before it ran the player took AUTO back or touched a switch: the box still comes
                // (#1627).
                for (const sim::TacticalMove& later :
                     {sim::TacticalMove{.kind = sim::TacticalMove::Kind::stop_auto,
                                        .value = screen->run()->state.combat.attacker_player},
                      sim::TacticalMove{.kind = sim::TacticalMove::Kind::grid, .value = 1}}) {
                    if (screen->ended()) {
                        break;
                    }
                    const auto touched = through_text(*saved);
                    touched->add(later);
                    touched->add({.kind = sim::TacticalMove::Kind::grid, .value = 0});
                    auto again = open_screen(loaded(number, *touched), 640);
                    to_box(*again);
                    REQUIRE(again->box_waiting());
                    CHECK(again->run()->moves->open_boxes == saved->open_boxes);
                }
                ++boxes;
                screen->handle(close);
                // Once closed it is not shown after loading any more.
                CHECK(screen->run()->moves->open_boxes == saved->open_boxes - 1);
                continue;
            }
            if (screen->ended() || !screen->waiting()) {
                break;
            }
            screen->order(k > 60 || pick(random, 4) == 0 ? Order{Order::Kind::auto_play}
                                                         : any_order(screen->run()->state, random));
        }
    }
    CHECK(boxes > 0);
}

TEST_CASE("battle save: the switches of the options panel belong to the moves (#439)", "[ui][tactical][battle-save]") {
    const auto screen = open_screen(battle(2), 640);
    to_wait(*screen);
    type(*screen, 'o');
    for (int k = 0; k < 60; ++k) {
        screen->tick();
    }
    for (const auto& row : ui::kLampZoneY) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_down;
        e.pos = {ui::kLampZoneX1 + 5, row[0] + 5};
        screen->handle(e);
    }
    using Kind = sim::TacticalMove::Kind;
    int switches = 0;
    for (const sim::TacticalMove& m : screen->run()->moves->list) {
        switches += m.kind != Kind::step && m.kind != Kind::order ? 1 : 0;
    }
    CHECK(switches == 5);
    auto run = battle(2);
    sim::TacticalBattle again(run->state, *run->combat, *run->rules, run->pictures, {});
    const auto played = sim::play_moves(again, *through_text(*screen->run()->moves), 12, {});
    CHECK(played.problem.empty());
    CHECK(played.grid == screen->options().switches[ui::TacticalSwitch::grid]);
    CHECK(played.legal_boxes == screen->options().switches[ui::TacticalSwitch::legal_boxes]);
    CHECK(sim::compare_tactical_states(run->state, screen->run()->state).empty());
}

TEST_CASE("battle save: moves that do not fit are refused, damaged ones never crash (#439)",
          "[ui][tactical][battle-save]") {
    sim::TacticalMoves none;
    for (const std::string_view line :
         {"", "step", "step 0", "step -1", "step 9999999999", "order", "order fly 1 2", "order done x0", "grid 2",
          "stop-auto 99", "stop-auto -1", "speed", "march 3", "step 3 3"}) {
        INFO(line);
        CHECK_FALSE(none.read(line));
    }
    CHECK(none.list.empty());
    // An order while no ship waits.
    auto run = battle(0);
    sim::TacticalBattle fight(run->state, *run->combat, *run->rules, run->pictures, {});
    sim::TacticalMoves early;
    REQUIRE(early.read("order done"));
    CHECK_FALSE(sim::play_moves(fight, early, 12, {}).problem.empty());
    // Too many steps end as soon as the battle is over or cannot go on.
    auto endless = battle(0);
    sim::TacticalBattle long_fight(endless->state, *endless->combat, *endless->rules, endless->pictures, {});
    sim::TacticalMoves many;
    REQUIRE(many.read("step 2000000"));
    REQUIRE(many.read("step 2000000"));
    CHECK_FALSE(sim::play_moves(long_fight, many, 12, {}).problem.empty());
    // Any numbers at all.
    Random random(77);
    for (int n = 0; n < 200; ++n) {
        auto wild = battle(static_cast<unsigned>(n));
        sim::TacticalBattle b(wild->state, *wild->combat, *wild->rules, wild->pictures, {});
        sim::TacticalMoves moves;
        for (int k = 0; k < 30; ++k) {
            moves.add({.times = static_cast<std::uint32_t>(1 + random() % 40)});
            moves.add({.kind = sim::TacticalMove::Kind::order,
                       .order = {static_cast<Order::Kind>(random() % 19), static_cast<int>(random()),
                                 static_cast<int>(random())}});
        }
        (void)sim::play_moves(b, moves, 12, {});
    }
}

TEST_CASE("battle save: Escape opens the game menu in a battle of the Remake only, F5 and F9 work there (#439)",
          "[ui][tactical][battle-save]") {
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    int opened = 0;
    auto run = battle(1);
    run->menu = [&opened] {
        ++opened;
        return ui::Transition::stay();
    };
    const auto remake = open_screen(std::move(run), 640);
    to_wait(*remake);
    type(*remake, 'o');
    remake->tick();
    remake->handle(escape);  // closes the options panel first
    CHECK(opened == 0);
    for (int k = 0; k < 60; ++k) {
        remake->tick();
    }
    remake->handle(escape);
    CHECK(opened == 1);
    const auto original = open_screen(battle(1), 640);
    to_wait(*original);
    CHECK(original->handle(escape).kind == ui::Transition::Kind::stay);

    ui::InputEvent f;
    f.type = ui::InputEvent::Type::key_down;
    f.key = ui::Key::function;
    for (const std::string_view screen : {"tactical", "ground-combat"}) {
        f.number = 5;
        CHECK(ui::comfort_action(screen, f, ComfortFeatures{}) == ui::ComfortAction::quick_save);
        CHECK_FALSE(ui::comfort_action(screen, f, ComfortFeatures::none()));
        ComfortFeatures off;
        off.save_in_battle = false;
        CHECK(ui::comfort_action(screen, f, off) == ui::ComfortAction::quick_save);  // Comforts says that it is off
        f.number = 9;
        CHECK_FALSE(ui::comfort_action(screen, f, off));
        CHECK(ui::comfort_action(screen, f, ComfortFeatures{}) == ui::ComfortAction::quick_load);
        CHECK_FALSE(ui::comfort_action(screen, f, ComfortFeatures::none()));
    }
}

// Every place of the panel is tried: the click that closes a waiting box must reach none of its buttons (#1600).
TEST_CASE("battle: the click that closes a waiting result box presses nothing of the panel", "[ui][tactical][access]") {
    ui::set_access_look({.large_boxes = true, .messages_stay = true});
    int boxes = 0;
    for (unsigned number = 0; number < 400 && boxes < 3; ++number) {
        INFO("battle " << number);
        ui::ScreenStack stack;
        stack.push(open_screen(battle(number), 640));
        auto& screen = dynamic_cast<ui::TacticalScreen&>(*stack.top());
        Random random(number + 9000);
        for (int k = 0; k < 150; ++k) {
            to_box(screen);
            if (screen.box_waiting() || screen.ended() || !screen.waiting()) {
                break;
            }
            screen.order(k > 60 || pick(random, 4) == 0 ? Order{Order::Kind::auto_play}
                                                        : any_order(screen.run()->state, random));
        }
        if (!screen.box_waiting()) {
            continue;
        }
        ++boxes;
        const auto held = screen.held_buttons();
        REQUIRE(held.size() == 1);
        CHECK(held.front().field == ui::held_everywhere().field);
        const bool automatic = screen.auto_on();
        const std::string before = sim::format_tactical_state(screen.run()->state);
        ui::InputEvent click;
        click.pos = {300, 373};  // AUTO
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            click.type = type;
            stack.handle(click);
        }
        CHECK_FALSE(screen.box_waiting());
        CHECK(screen.auto_on() == automatic);
        CHECK(sim::format_tactical_state(screen.run()->state) == before);
    }
    CHECK(boxes > 0);
    ui::set_access_look({});
}

// The same without the switches of the access page, and by Enter in Classic: it used to press what lay below (#2053).
TEST_CASE("battle: the result of a boarding takes the whole click that closes it (#2053)", "[ui][tactical]") {
    for (const bool classic : {false, true}) {
        for (const ui::TacticalButton below :
             {ui::TacticalButton::done, ui::TacticalButton::retreat, ui::TacticalButton::auto_play}) {
            CAPTURE(classic, static_cast<int>(below));
            int boxes = 0;
            for (unsigned number = 0; number < 400 && boxes < 3; ++number) {
                INFO("battle " << number);
                ui::ScreenStack stack;
                stack.set_original_keys([classic] { return classic; });
                stack.push(open_screen(battle(number), 640));
                auto& screen = dynamic_cast<ui::TacticalScreen&>(*stack.top());
                Random random(number + 9000);
                for (int k = 0; k < 150; ++k) {
                    to_box(screen);
                    if (screen.box_waiting() || screen.ended() || !screen.waiting()) {
                        break;
                    }
                    screen.order(any_order(screen.run()->state, random));
                }
                if (!screen.box_waiting()) {
                    continue;
                }
                ++boxes;
                const std::string before = sim::format_tactical_state(screen.run()->state);
                ui::InputEvent e;
                const render::ClipRect& r = ui::kTacticalButtons[static_cast<std::size_t>(below)].hit;
                e.pos = {(r.x1 + r.x2) / 2, (r.y1 + r.y2) / 2};
                e.type = ui::InputEvent::Type::mouse_move;
                stack.handle(e);
                if (classic && boxes % 2 == 0) {
                    ui::InputEvent enter;
                    enter.key = ui::Key::enter;
                    stack.handle(enter);
                } else {
                    e.type = ui::InputEvent::Type::mouse_down;
                    stack.handle(e);
                    CHECK(screen.box_waiting());  // it goes when the button is let go
                    e.type = ui::InputEvent::Type::mouse_up;
                    stack.handle(e);
                }
                CHECK_FALSE(screen.box_waiting());
                CHECK(sim::format_tactical_state(screen.run()->state) == before);
            }
            CHECK(boxes > 0);
        }
    }
}
