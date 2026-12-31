// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A battle played by hand on the tactical screen without game data (issue #187): an invented battle, clicks and keys
// become orders, the panel shows the waiting ship.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../sim/tactical_cases.inc"
#include "held_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/battle_tiles_view.hpp"
#include "openmoo2/ui/guide_places.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "openmoo2/ui/wide_tactical.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;
namespace sf = sim::sf;

namespace {

// The rule groups of a battle.
struct Rules {
    sim::CombatRules combat;
    sim::TacticalRules tactical;
};

// The classic rules from data/rules, loaded once.
const Rules& classic() {
    static const Rules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        const auto c = sim::CombatRules::from_rule_file(*file);
        REQUIRE(c.has_value());
        const auto t = sim::TacticalRules::from_rule_file(*file);
        REQUIRE(t.has_value());
        return Rules{*c, *t};
    }();
    return rules;
}

// A battle of the generated cases in which a person plays one side.
std::unique_ptr<ui::TacticalRun> human_run() {
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    auto run = std::make_unique<ui::TacticalRun>();
    run->state = file->state;
    run->pictures = file->pictures;
    run->combat = &classic().combat;
    run->rules = &classic().tactical;
    sim::CombatState& c = run->state.combat;
    constexpr int kHuman = 0x64;
    for (int p = 0; p < c.players.count(); ++p) {
        c.players.w8(p, sim::pf::control, p == c.attacker_player ? kHuman : 1);
    }
    run->state.auto_attacker = 0;
    run->state.auto_defender = 0;
    return run;
}

// The tactical screen on that battle, without art.
std::unique_ptr<ui::TacticalScreen> open_screen(std::unique_ptr<ui::TacticalRun> run) {
    auto setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
    return std::make_unique<ui::TacticalScreen>(std::move(setup), std::make_shared<ui::TacticalArt>(), std::move(run));
}

// Ticks until the screen waits for an order or the battle is over.
void ticks_to_wait(ui::TacticalScreen& screen) {
    for (int k = 0; k < 5000 && !screen.waiting() && !screen.ended(); ++k) {
        screen.tick();
    }
}

// Input on the screen: a click, a typed character, the centre of a panel button.
ui::Transition click(ui::TacticalScreen& screen, render::Point at, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = at;
    e.button = button;
    return screen.handle(e);
}

// Input events for the screen under test.
ui::Transition key(ui::TacticalScreen& screen, char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return screen.handle(e);
}

render::Point centre(ui::TacticalButton button) {
    const render::ClipRect& r = ui::kTacticalButtons[static_cast<std::size_t>(button)].hit;
    return {(r.x1 + r.x2) / 2, (r.y1 + r.y2) / 2};
}

}  // namespace

TEST_CASE("tactical screen: the human side's ship waits for orders, the buttons and keys give them", "[ui][tactical]") {
    auto screen = open_screen(human_run());
    CHECK_FALSE(screen->waiting());
    ticks_to_wait(*screen);
    REQUIRE(screen->waiting());
    const sim::TacticalState& s = screen->run()->state;
    CHECK(screen->setup().viewer == s.combat.attacker_player);
    CHECK(screen->setup().selected == s.current);
    CHECK(s.combat.ships.u8(s.current, sf::owner) == s.combat.attacker_player);
    for (int k = 0; k < 50; ++k) {  // nothing happens without an order
        screen->tick();
    }
    CHECK(screen->waiting());

    click(*screen, centre(ui::TacticalButton::scan));
    CHECK(s.scan == 1);
    key(*screen, 'b');
    CHECK(s.scan == 0);
    CHECK(s.boarding == 1);
    key(*screen, 'b');
    CHECK(s.boarding == 0);

    // DONE: the next ship, or the other side's turn.
    const int first = s.current;
    click(*screen, centre(ui::TacticalButton::done));
    ticks_to_wait(*screen);
    CHECK((screen->ended() || s.current != first || s.round > 0));
}

TEST_CASE("tactical screen: a human jump fades before the next order in the Remake (#2670)", "[ui][tactical]") {
    using Kind = audio::EffectOrder::Kind;
    for (const bool classic : {false, true}) {
        INFO("Classic " << classic);
        auto run = human_run();
        run->fade_after_animation = !classic;
        auto& ships = run->state.combat.ships;
        constexpr int kTeleporter = 0x21, kByte = sf::specials + kTeleporter / 8;
        for (int i = 1; i < run->state.combat.count; ++i) {
            if (ships.u8(i, sf::owner) == run->state.combat.attacker_player) {
                ships.w8(i, kByte, ships.u8(i, kByte) | (1 << (kTeleporter % 8)));
                ships.w8(i, sf::drive, 2);
                ships.w8(i, sf::base_speed, 10);
                ships.w16(i, sf::speed, 10);
                ships.w16(i, sf::drive_hp, 10);
                ships.w16(i, sf::drive_max, 10);
            }
        }
        std::vector<Kind> heard;
        run->sound = [&](const audio::EffectOrder& order) {
            if (order.effect == audio::Effect::teleport) {
                heard.push_back(order.kind);
            }
        };
        auto screen = open_screen(std::move(run));
        ticks_to_wait(*screen);
        REQUIRE(screen->waiting());
        const auto& s = screen->run()->state;
        const int ship = s.current;
        const int x = ships.u8(ship, sf::grid_x), y = ships.u8(ship, sf::grid_y);
        std::optional<render::Point> cell;
        for (int i = std::max(0, x - 5); i <= std::min(sim::kTacticalGridW - 1, x + 5) && !cell; ++i) {
            for (int j = std::max(0, y - 5); j <= std::min(sim::kTacticalGridH - 1, y + 5); ++j) {
                if (s.grid[static_cast<std::size_t>(i * sim::kTacticalGridH + j)] == sim::kGridLegal) {
                    cell = render::Point{i, j};
                    break;
                }
            }
        }
        REQUIRE(cell);
        heard.clear();
        screen->order({sim::TacticalOrder::Kind::move, cell->x, cell->y});
        REQUIRE(screen->animating());
        screen->tick();
        REQUIRE(heard == std::vector{Kind::play});
        ticks_to_wait(*screen);
        REQUIRE(screen->waiting());
        CHECK(s.current == ship);
        CHECK(ships.i16(ship, sf::moves_left) > 0);
        CHECK(heard == (classic ? std::vector{Kind::play} : std::vector{Kind::play, Kind::fade}));
    }
}

TEST_CASE("tactical screen: letters with Ctrl or Alt are no keys of a battle, in both modes (#1199)",
          "[ui][tactical]") {
    for (const bool classic : {false, true}) {
        INFO("Classic " << classic);
        auto run = human_run();
        run->super_fast_rules = classic;
        run->moves = std::make_shared<sim::TacticalMoves>();
        const auto moves = run->moves;
        auto screen = open_screen(std::move(run));
        ticks_to_wait(*screen);
        REQUIRE(screen->waiting());
        const sim::TacticalState& s = screen->run()->state;
        const std::size_t before = moves->list.size();
        const auto with = [&screen](char letter, bool ctrl, bool alt) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::key_down;
            e.key = ui::Key::character;
            e.character = letter;
            e.ctrl = ctrl;
            e.alt = alt;
            (void)screen->handle(e);
        };
        for (const char letter : std::string_view{"abcdorstwz"}) {
            with(letter, true, false);
            with(letter, false, true);
            with(letter, true, true);
        }
        CHECK(moves->list.size() == before);
        CHECK_FALSE(screen->auto_on());
        CHECK_FALSE(screen->options().shown());
        CHECK(s.scan == 0);
        key(*screen, 's');  // alone it is one
        CHECK(s.scan == 1);
    }
}

TEST_CASE("tactical screen: without the right button a ship is not turned (#868)", "[ui][tactical]") {
    for (const bool answers : {true, false}) {
        INFO("the button answers " << answers);
        auto run = human_run();
        run->right_button = answers;
        run->moves = std::make_shared<sim::TacticalMoves>();
        const auto moves = run->moves;
        auto screen = open_screen(std::move(run));
        ticks_to_wait(*screen);
        REQUIRE(screen->waiting());
        constexpr render::Point kAt{300, 200};
        (void)click(*screen, kAt, ui::MouseButton::right);
        ui::InputEvent up;
        up.type = ui::InputEvent::Type::mouse_up;
        up.pos = kAt;
        up.button = ui::MouseButton::right;
        (void)screen->handle(up);
        const auto lines = moves->lines();
        CHECK(std::ranges::any_of(lines, [](const auto& l) { return l.starts_with("order turn"); }) == answers);
    }
}

TEST_CASE("tactical screen: a click sounds as the original's field under it, on the map it is silent (#1976)",
          "[ui][tactical]") {
    auto run = human_run();
    run->panel = std::make_shared<ui::TacticalPanelArt>();
    auto setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
    ui::TacticalScreen screen(std::move(setup), std::make_shared<ui::TacticalArt>(), std::move(run));
    ticks_to_wait(screen);
    REQUIRE(screen.waiting());
    using ui::ClickSound;
    const std::vector<std::pair<render::Point, ClickSound>> places{
        {{300, 374}, ClickSound::button},  // AUTO
        {{330, 456}, ClickSound::button},  // OPTIONS
        {{150, 368}, ClickSound::field},   // the tabs
        {{225, 368}, ClickSound::field},
        {{200, 385}, ClickSound::field},  // the lines of the weapons, also without
                                          // one
        {{200, 460}, ClickSound::field},
        {{56, 420}, ClickSound::field},  // the portrait
        {{560, 420}, ClickSound::none},  // the radar
        {{60, 60}, ClickSound::none},
        {{330, 200}, ClickSound::none},
        {{470, 400}, ClickSound::none}};
    for (const auto& [at, sound] : places) {
        INFO("at " << at.x << "," << at.y);
        CHECK(screen.click_sound(at) == sound);
    }
    const auto of_key = [&](char c) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::character;
        e.character = c;
        return screen.key_sound(e);
    };
    CHECK(of_key('d') == ClickSound::button);
    CHECK(of_key('c') == ClickSound::field);
    CHECK(of_key('x') == ClickSound::none);
}

// Verified with a recording (German 1.31): the reasons against a boarding come in the red-lit box, others in a notice.
TEST_CASE("tactical screen: a refused boarding opens the warning box, a refused retreat a notice (#252)",
          "[ui][tactical]") {
    using Order = sim::TacticalOrder::Kind;
    auto run = human_run();
    run->panel = std::make_shared<ui::TacticalPanelArt>();
    sim::RecordTable& ships = run->state.combat.ships;
    for (int k = 1; k < run->state.combat.count; ++k) {
        ships.w8(k, sf::drive, 0);
    }
    auto art = std::make_shared<ui::TacticalArt>();
    art->warning = std::make_shared<ui::WarningBoxArt>();
    auto setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
    ui::TacticalScreen screen(std::move(setup), std::move(art), std::move(run));
    ticks_to_wait(screen);
    REQUIRE(screen.waiting());
    const auto retreat = screen.order({Order::retreat});
    REQUIRE(retreat.next);
    CHECK(retreat.next->name() == "notice-box");
    key(screen, 'b');
    const auto board = screen.order({Order::capture, screen.run()->state.current, 0});
    REQUIRE(board.next);
    CHECK(board.next->name() == "warning-box");
}

// Verified in the running original: the same ship refused twice, the list bright or dark by a few pixels.
TEST_CASE("tactical screen: under a refused boarding the list is lit for what the box's pointer stands on (#615)",
          "[ui][tactical]") {
    // The battle's pictures count 12 pixels off their corner, that of a box at the corner; the system's arrow always at
    // its tip, so there the box never lights the list for anything but the clicked ship (#1091).
    for (const auto& [original, system] : {std::pair{true, false}, std::pair{false, false}, std::pair{true, true}}) {
        const std::int32_t kHot = system ? 0 : 12;
        CAPTURE(original, system);
        auto run = human_run();
        run->panel = std::make_shared<ui::TacticalPanelArt>();
        run->box_lights_weapons = original;
        auto art = std::make_shared<ui::TacticalArt>();
        art->warning = std::make_shared<ui::WarningBoxArt>();
        auto setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
        ui::TacticalScreen screen(std::move(setup), std::move(art), std::move(run));
        screen.set_system_pointer(system);
        CHECK(screen.pointer_hot(ui::kPointerNormal) == 0);  // the original's pictures (#2425)
        CHECK(screen.pointer_hot(12) == ui::kBattlePointerHot);
        ticks_to_wait(screen);
        REQUIRE(screen.waiting());
        key(screen, 'b');
        REQUIRE(screen.run()->state.boarding == 1);
        int on_ship = 0;
        int beside = 0;
        for (std::int32_t y = kHot; y < 340; y += 4) {
            for (std::int32_t x = kHot; x < 620; x += 4) {
                const auto box = click(screen, {x, y});
                if (!box.next || box.next->name() != "warning-box") {
                    CHECK_FALSE(screen.box_target().has_value());
                    continue;
                }
                CHECK(screen.box_target().has_value() == original);
                if (screen.box_target()) {
                    const ui::TacticalPick under =
                        ui::tactical_pick(screen.run()->state, {x - kHot, y - kHot}, std::nullopt, kHot);
                    const auto cell = static_cast<std::size_t>(under.x) * sim::kTacticalGridH;
                    const bool ship = under.what == ui::TacticalPick::What::ship &&
                                      screen.run()->state.grid[cell + static_cast<std::size_t>(under.y)] == under.index;
                    CHECK(screen.box_target()->ship == (ship ? under.index : -1));
                    CHECK(screen.box_target()->list_only);
                    ++(ship ? on_ship : beside);
                }
                screen.tick();  // the box is closed
                CHECK_FALSE(screen.box_target().has_value());
            }
        }
        CHECK((on_ship > 0) == original);
        CHECK((beside > 0) == (original && !system));
    }
}

// The Remake shows the system's arrow, whose tip is the mouse position; the original's pictures count at their middle.
TEST_CASE("tactical screen: the point of the pointer that counts is that of the pointer that is seen (#1091)",
          "[ui][tactical][wide]") {
    constexpr int kTarget = 12, kNothing = 2, kOwn = 1;
    for (const std::int32_t width : {640, 1280}) {
        for (const int hull : {0, 3}) {
            for (const bool system : {true, false}) {
                CAPTURE(width, hull, system);
                const std::int32_t hot = system ? 0 : 12;
                auto run = human_run();
                for (int k = 1; k < run->state.combat.count; ++k) {
                    run->state.combat.ships.w8(k, sf::hull_class, static_cast<std::uint8_t>(hull));
                }
                int scanned = -1;
                run->scan = [&scanned](const sim::TacticalState&, int ship) {
                    scanned = ship;
                    return ui::Transition::stay();
                };
                run->moves = std::make_shared<sim::TacticalMoves>();
                const auto moves = run->moves;
                auto owned = open_screen(std::move(run));
                ui::TacticalScreen& screen = *owned;
                ui::ScreenStack stack;
                stack.set_fade_speed(0);
                stack.set_canvas({width, 480});
                stack.set_system_pointer(system);
                stack.push(std::move(owned));
                for (int k = 0; k < 5000 && !screen.waiting() && !screen.ended(); ++k) {
                    stack.tick();
                }
                REQUIRE(screen.waiting());
                const sim::TacticalState& s = screen.run()->state;
                const auto on_grid = [&s](int x, int y) -> int {
                    return s.grid[static_cast<std::size_t>(x) * sim::kTacticalGridH + static_cast<std::size_t>(y)];
                };
                const auto send = [&stack](ui::InputEvent::Type type, render::Point at, ui::MouseButton button) {
                    ui::InputEvent e;
                    e.type = type;
                    e.pos = at;
                    e.button = button;
                    stack.handle(e);
                };
                const auto owner = [&s](int ship) { return s.combat.ships.u8(ship, sf::owner); };
                constexpr std::array kIn{render::Point{10, 10}, render::Point{0, 0}, render::Point{19, 0},
                                         render::Point{0, 19}, render::Point{19, 19}};
                // The mouse position that puts the point of the pointer on a place in a cell.
                const auto mouse_on = [&screen, hot](render::Point cell, render::Point in) {
                    return render::Point{(cell.x - screen.setup().view_x) * 20 + in.x - hot,
                                         (cell.y - screen.setup().view_y) * 20 + in.y - hot};
                };
                // Every cell of the view with its middle and its four corners: where the point of the pointer stands is
                // what the pointer shows. First as the battle shows itself, then with an enemy in the middle.
                int targets = 0;
                std::optional<render::Point> enemy_cell;
                const auto look_at_enemy = [&] {
                    for (int k = 1; k < s.combat.count && !enemy_cell; ++k) {
                        if (s.combat.ships.u8(k, sf::removed) == 0 && owner(k) != owner(s.current)) {
                            enemy_cell =
                                render::Point{s.combat.ships.u8(k, sf::grid_x), s.combat.ships.u8(k, sf::grid_y)};
                        }
                    }
                    REQUIRE(enemy_cell);
                    (void)screen.order({sim::TacticalOrder::Kind::look, enemy_cell->x, enemy_cell->y});
                };
                for (const bool enemy : {false, true}) {
                    if (enemy) {
                        look_at_enemy();
                    }
                    const render::Point view{screen.setup().view_x, screen.setup().view_y};
                    for (int cy = view.y + 1; cy < std::min(view.y + 17, sim::kTacticalGridH); ++cy) {
                        for (int cx = view.x + 1; cx < std::min(view.x + width / 20, sim::kTacticalGridW); ++cx) {
                            const int there = on_grid(cx, cy);
                            for (const render::Point in : kIn) {
                                const render::Point mouse = mouse_on({cx, cy}, in);
                                const render::Point point{mouse.x + hot, mouse.y + hot};
                                CAPTURE(enemy, cx, cy, there, point.x, point.y);
                                const int shown = stack.pointer_cursor(mouse);
                                if (there > 0 && there < s.combat.count && owner(there) != owner(s.current)) {
                                    CHECK(shown == kTarget);
                                    ++targets;
                                } else if (there > 0 && there < s.combat.count) {
                                    CHECK(shown == (there == s.current ? kNothing : kOwn));
                                }
                            }
                        }
                    }
                }
                CHECK(targets > 0);
                // The right button turns to the cell under the point, SCAN asks for the ship under it.
                const int enemy = on_grid(enemy_cell->x, enemy_cell->y);
                REQUIRE(enemy > 0);
                int turned = 0;
                for (const render::Point in : kIn) {
                    CAPTURE(in.x, in.y);
                    if (screen.waiting()) {
                        send(ui::InputEvent::Type::mouse_down, mouse_on(*enemy_cell, in), ui::MouseButton::right);
                        send(ui::InputEvent::Type::mouse_up, mouse_on(*enemy_cell, in), ui::MouseButton::right);
                        const auto lines = moves->lines();
                        REQUIRE_FALSE(lines.empty());
                        // Equal orders one after the other are one line with their number.
                        const std::string order = std::format("order turn {} {}", enemy_cell->x, enemy_cell->y);
                        CHECK((lines.back() == order || lines.back().starts_with(order + " x")));
                        ++turned;
                    }
                }
                CHECK(turned > 0);
                for (int k = 0; k < 5000 && !screen.waiting() && !screen.ended(); ++k) {
                    stack.tick();
                }
                REQUIRE(screen.waiting());
                (void)screen.order({sim::TacticalOrder::Kind::look, enemy_cell->x, enemy_cell->y});
                (void)screen.order({sim::TacticalOrder::Kind::scan_mode});
                for (const render::Point in : kIn) {
                    CAPTURE(in.x, in.y);
                    scanned = -1;
                    (void)click(screen, mouse_on(*enemy_cell, in));
                    CHECK(scanned == enemy);
                }
                // The player takes the other pointer during the battle: its point counts at once.
                screen.tick();  // the scanned ship's window is closed
                (void)screen.order({sim::TacticalOrder::Kind::scan_mode});
                const render::Point corner{mouse_on(*enemy_cell, {19 + hot, 19 + hot})};
                stack.set_system_pointer(true);
                CHECK(stack.pointer_cursor(corner) == kTarget);
                stack.set_system_pointer(false);
                CHECK(stack.pointer_cursor({corner.x - 12, corner.y - 12}) == kTarget);
            }
        }
    }
}

TEST_CASE("tactical screen: a base's portrait keeps its facing until the screen is made again (#252)",
          "[ui][tactical]") {
    constexpr int kFacing = 0x23;
    const std::int32_t width = GENERATE(640, 854, 1280);
    INFO("width " << width);
    auto run = human_run();
    sim::RecordTable& ships = run->state.combat.ships;
    for (int k = 1; k < run->state.combat.count; ++k) {
        if (ships.u8(k, sf::owner) == run->state.combat.attacker_player) {
            ships.w8(k, sf::drive, 0);  // turns by two steps when its side's turn starts
        }
    }
    const auto screen = open_screen(std::move(run));
    screen->set_canvas_width(width);
    ticks_to_wait(*screen);
    REQUIRE(screen->waiting());
    const sim::TacticalState& s = screen->run()->state;
    const int now = s.combat.ships.u8(s.current, kFacing);
    const std::optional<std::int32_t> before = (now + 14) % 16;
    CHECK(screen->setup().portrait_facing == before);
    using Kind = sim::TacticalOrder::Kind;
    for (const sim::TacticalOrder& order :
         {sim::TacticalOrder{Kind::scan_mode}, sim::TacticalOrder{Kind::board_mode},
          sim::TacticalOrder{Kind::board_mode}, sim::TacticalOrder{Kind::weapon_state, 0},
          sim::TacticalOrder{Kind::scroll, 1, 1}}) {
        screen->order(order);
        screen->tick();
        CHECK(screen->setup().portrait_facing == before);
    }
    screen->order({Kind::look, 20, 20});  // a click on the radar makes the whole screen again
    screen->tick();
    CHECK_FALSE(screen->setup().portrait_facing.has_value());
}

TEST_CASE("tactical screen: a battle of the turn opens on the ship that waits for orders", "[ui][tactical]") {
    auto run = human_run();
    run->in_turn = true;
    // the turn's set-up leaves the view at the corner of the map, far from every ship
    run->state.view_x = 0;
    run->state.view_y = 0;
    const auto screen = open_screen(std::move(run));
    ticks_to_wait(*screen);
    REQUIRE(screen->waiting());
    const ui::TacticalSetup& s = screen->setup();
    const auto ship =
        std::find_if(s.ships.begin(), s.ships.end(), [&s](const auto& t) { return t.slot == s.selected; });
    REQUIRE(ship != s.ships.end());
    CHECK(ship->x >= s.view_x);
    CHECK(ship->x < s.view_x + ui::kTacticalViewCells);
    CHECK(ship->y >= s.view_y);
    CHECK(ship->y < s.view_y + ui::kTacticalViewRows);
}

TEST_CASE("tactical screen: the human player's battle can be given to the computer and taken back", "[ui][tactical]") {
    auto screen = open_screen(human_run());
    ticks_to_wait(*screen);
    REQUIRE(screen->waiting());
    key(*screen, 'a');
    CHECK(screen->auto_on());
    CHECK_FALSE(screen->waiting());
    click(*screen, centre(ui::TacticalButton::auto_play));
    CHECK_FALSE(screen->auto_on());

    // A recorded AUTO battle begins with the button only.
    auto run = human_run();
    run->wait_for_auto = true;
    int ended = 0;
    run->on_end = [&ended](const ui::TacticalRun&, int, int, std::string_view) { ++ended; };
    run->max_rounds = 3;
    const int round = run->state.round;
    auto recorded = open_screen(std::move(run));
    for (int k = 0; k < 50; ++k) {
        recorded->tick();
    }
    CHECK(recorded->run()->state.round == round);
    click(*recorded, centre(ui::TacticalButton::auto_play));
    for (int k = 0; k < 5000 && !recorded->ended(); ++k) {
        recorded->tick();
    }
    CHECK(recorded->ended());
    CHECK(ended == 1);
}

TEST_CASE("tactical screen: the pointer over the map picks cells, ships and stacks", "[ui][tactical]") {
    auto run = human_run();
    sim::TacticalState& s = run->state;
    s.grid.fill(sim::kGridEmpty);
    s.scan = 0;
    s.boarding = 0;
    s.current = 1;
    s.view_x = 10;
    s.view_y = 5;
    s.combat.ships.w8(1, sf::hull_class, 0);
    const auto grid = [&s](int x, int y) -> std::int16_t& {
        return s.grid[static_cast<std::size_t>(x) * sim::kTacticalGridH + static_cast<std::size_t>(y)];
    };
    grid(12, 7) = sim::kGridLegal;
    grid(14, 9) = 1;
    s.combat.ships.w8(1, sf::removed, 0);
    using What = ui::TacticalPick::What;
    auto p = ui::tactical_pick(s, {40, 40});
    CHECK(p.what == What::move);
    CHECK(p.x == 12);
    CHECK(p.y == 7);
    p = ui::tactical_pick(s, {80, 80});
    CHECK(p.what == What::ship);
    CHECK(p.index == 1);
    CHECK(ui::tactical_pick(s, {300, 100}).what == What::nothing);
    // The system's arrow: the cell under its tip, and a missile group no further from it than from the picture's
    // middle.
    CHECK(ui::tactical_pick(s, {52, 52}, std::nullopt, ui::kSystemPointerHot).what == What::move);
    CHECK(ui::tactical_pick(s, {39, 40}, std::nullopt, ui::kSystemPointerHot).what == What::nothing);
    s.combat.stacks.w16(3, sim::mf::weapon, 14);
    s.combat.stacks.w16(3, sim::mf::x, 16 * 20 + 10);
    s.combat.stacks.w16(3, sim::mf::y, 8 * 20 + 10);
    for (const std::int32_t hot : {ui::kSystemPointerHot, ui::kBattlePointerHot}) {
        const auto stack_at = [&](std::int32_t dx, std::int32_t dy) {
            return ui::tactical_pick(s, {130 + dx - hot, 70 + dy - hot}, std::nullopt, hot).what == What::stack;
        };
        CAPTURE(hot);
        CHECK(stack_at(0, 0));
        CHECK(stack_at(4, -4));
        CHECK(stack_at(-4, 4));
        CHECK_FALSE(stack_at(5, 0));
        CHECK_FALSE(stack_at(0, -5));
    }
    s.combat.stacks.w16(3, sim::mf::weapon, 0);
    // The box of the place a ship would fly to stands round the point, for a small and a large ship.
    s.combat.ships.w8(1, sf::removed, 0);
    const auto before = s.grid;
    s.grid.fill(sim::kGridLegal);
    for (const int hull : {0, 3, 5}) {
        s.combat.ships.w8(1, sf::hull_class, static_cast<std::uint8_t>(hull));
        for (const std::int32_t hot : {ui::kSystemPointerHot, ui::kBattlePointerHot}) {
            for (const render::Point point : {render::Point{210, 150}, render::Point{200, 140}, render::Point{219, 140},
                                              render::Point{200, 159}, render::Point{219, 159}}) {
                CAPTURE(hull, hot, point.x, point.y);
                const auto shown = ui::tactical_setup_at(s, s.combat.ships.u8(1, sf::owner),
                                                         render::Point{point.x - hot, point.y - hot}, nullptr, hot);
                REQUIRE(shown.hover_x >= 0);
                const std::int32_t size = shown.hover_size * 20;
                CHECK(render::Rect{shown.hover_x * 20, shown.hover_y * 20, size, size}.contains(point));
                // It holds the ship at its middle: the point is never further from there than half a cell.
                CHECK(std::abs(shown.hover_x * 20 + size / 2 - point.x) <= 10);
                CHECK(std::abs(shown.hover_y * 20 + size / 2 - point.y) <= 10);
            }
        }
    }
    s.grid = before;
    s.combat.ships.w8(1, sf::hull_class, 0);
    s.scan = 1;  // the scan mode picks no cell to fly to
    CHECK(ui::tactical_pick(s, {40, 40}).what == What::nothing);
}

TEST_CASE("tactical panel: name, systems, weapon list and switched buttons of a ship", "[ui][tactical]") {
    auto run = human_run();
    sim::TacticalState& s = run->state;
    sim::RecordTable& S = s.combat.ships;
    s.current = 1;
    s.scan = 0;
    s.boarding = 1;
    S.w8(1, 0, 'X');
    S.w8(1, 1, 0);
    for (int k = 0; k < 8; ++k) {
        S.w16(1, sf::weapon(k, sf::w_id), 0);
    }
    S.w16(1, sf::weapon(2, sf::w_id), 1);
    S.w8(1, sf::weapon(2, sf::w_count), 3);
    S.w8(1, sf::weapon(2, sf::w_shots), 3);
    S.w8(1, sf::weapon(2, sf::w_state), 1);
    S.w8(1, sf::weapon(2, sf::w_arc), 15);
    S.w8(1, sf::drive, 0);
    S.w8(1, sf::shield_type, 1);
    S.w16(1, sf::shield_hp, 17);
    ui::TacticalTexts texts;
    for (int n = 0; n < 120; ++n) {
        texts.messages[n] = "m" + std::to_string(n);
    }
    const ui::TacticalPanel p = ui::tactical_panel(s, nullptr, classic().combat, nullptr, texts, 1, false, {});
    CHECK(p.left.ship == 1);
    CHECK(p.left.name == "X");
    CHECK(p.right.ship == -1);
    REQUIRE(p.lines.size() == 1);
    CHECK(p.lines[0].slot == 2);
    CHECK(p.lines[0].count == "3");
    CHECK(p.lines[0].text.find("360") != std::string::npos);
    CHECK(p.pressed[static_cast<std::size_t>(ui::TacticalButton::board)]);
    CHECK_FALSE(p.pressed[static_cast<std::size_t>(ui::TacticalButton::scan)]);
    REQUIRE(p.systems.size() == 7);
    CHECK(p.systems[0].label == "m37");  // no drive
    CHECK(p.systems[1].value == "17");
    CHECK(ui::tactical_panel(s, nullptr, classic().combat, nullptr, texts, 1, true, {}).specials);
    CHECK(ui::tactical_refusal_message(sim::TacticalRefusal::board_range) == ui::tm::board_range);
    CHECK(ui::tactical_refusal_message(sim::TacticalRefusal::cell_not_legal) == -1);
}

// The original's battle, 2026-12-23 (docs/re/input-fields.md "Battle").
TEST_CASE("tactical screen: every field counts when the mouse button is let go (#252)", "[ui][tactical]") {
    using Type = ui::InputEvent::Type;
    ui::ScreenStack stack;
    auto run = human_run();
    for (int k = 1; k < run->state.combat.count; ++k) {
        run->state.combat.ships.w8(k, sf::drive, 2);
        run->state.combat.ships.w16(k, sf::speed, 10);
        run->state.combat.ships.w8(k, sf::base_speed, 10);
        run->state.combat.ships.w16(k, sf::drive_hp, 10);
        run->state.combat.ships.w16(k, sf::drive_max, 10);
    }
    auto opened = open_screen(std::move(run));
    ui::TacticalScreen& screen = *opened;
    stack.push(std::move(opened));
    ticks_to_wait(screen);
    REQUIRE(screen.waiting());
    const sim::TacticalState& s = screen.run()->state;
    const auto mouse = [&stack](Type type, render::Point at, ui::MouseButton button = ui::MouseButton::left) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.button = button;
        stack.handle(e);
    };
    const auto drag = [&mouse](render::Point from, render::Point to) {
        mouse(Type::mouse_down, from);
        mouse(Type::mouse_move, to);
        mouse(Type::mouse_up, to);
    };
    const render::Point scan = centre(ui::TacticalButton::scan), beside{108, 440};
    mouse(Type::mouse_down, scan);
    CHECK(s.scan == 0);
    mouse(Type::mouse_up, scan);
    CHECK(s.scan == 1);
    drag(scan, beside);
    CHECK(s.scan == 1);
    drag(beside, scan);
    CHECK(s.scan == 0);

    // The right mouse button turns the ship, once it is let go over the map.
    const int facing = s.combat.ships.u8(s.current, 0x23);
    const int x = s.combat.ships.u8(s.current, sf::grid_x) - s.view_x;
    const render::Point behind{std::clamp((facing < 4 || facing > 12 ? x - 8 : x + 8) * 20, 10, 630), 170};
    const auto look = [&s] { return static_cast<int>(s.combat.ships.u8(s.current, 0x23)); };
    mouse(Type::mouse_down, behind, ui::MouseButton::right);
    CHECK(look() == facing);
    mouse(Type::mouse_up, beside, ui::MouseButton::right);
    CHECK(look() == facing);
    mouse(Type::mouse_down, behind, ui::MouseButton::right);
    mouse(Type::mouse_up, behind, ui::MouseButton::right);
    ticks_to_wait(screen);
    CHECK(look() != facing);
}

TEST_CASE("tactical screen: the portrait and C show the current ship, the open options panel leaves few fields (#252)",
          "[ui][tactical]") {
    const auto screen = open_screen(human_run());
    ticks_to_wait(*screen);
    REQUIRE(screen->waiting());
    using Kind = sim::TacticalOrder::Kind;
    const sim::TacticalState& s = screen->run()->state;
    const auto away = [&] { screen->order({Kind::look, 0, 0}); };
    const auto home = [&] {
        return std::pair{std::clamp(s.combat.ships.u8(s.current, sf::grid_x) - 16, 0, 49),
                         std::clamp(s.combat.ships.u8(s.current, sf::grid_y) - 9, 0, 50)};
    };
    away();
    key(*screen, 'c');
    CHECK(std::pair<int, int>{s.view_x, s.view_y} == home());
    away();
    click(*screen, {40, 400});
    CHECK(std::pair<int, int>{s.view_x, s.view_y} == home());

    const auto slide = [&screen] {
        for (int k = 0; k < 60; ++k) {
            screen->tick();
        }
    };
    key(*screen, 'o');
    slide();
    REQUIRE(screen->options().is_open());
    const int first = s.current;
    key(*screen, 's');
    click(*screen, centre(ui::TacticalButton::done));
    CHECK(s.scan == 0);
    CHECK(s.current == first);
    away();
    key(*screen, 'c');
    CHECK(std::pair<int, int>{s.view_x, s.view_y} == home());
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(screen->handle(escape).kind == ui::Transition::Kind::stay);
    slide();
    CHECK_FALSE(screen->options().shown());

    // While the computer plays, one field covers the screen: any click takes the ships back.
    key(*screen, 'a');
    REQUIRE(screen->auto_on());
    click(*screen, {300, 100});
    CHECK_FALSE(screen->auto_on());
}

TEST_CASE("tactical screen: the boarding box's slider follows the held pointer (#252)", "[ui][tactical]") {
    ui::TacticalBoardScreen box(nullptr, 3, {});
    const auto mouse = [&box](ui::InputEvent::Type type, render::Point at, ui::MouseButton b = ui::MouseButton::left) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.button = b;
        return box.handle(e).kind;
    };
    using Type = ui::InputEvent::Type;
    // Places and numbers of the original with three marines.
    mouse(Type::mouse_down, {188, 255});
    CHECK(box.marines() == 0);
    mouse(Type::mouse_move, {239, 255});
    CHECK(box.marines() == 1);
    mouse(Type::mouse_move, {327, 249});
    CHECK(box.marines() == 2);
    mouse(Type::mouse_move, {392, 262});
    CHECK(box.marines() == 3);
    mouse(Type::mouse_move, {188, 263});  // off it
    CHECK(box.marines() == 3);
    mouse(Type::mouse_up, {188, 263});
    mouse(Type::mouse_move, {188, 255});
    CHECK(box.marines() == 3);
    CHECK(mouse(Type::mouse_down, {188, 255}, ui::MouseButton::right) == ui::Transition::Kind::stay);
}

TEST_CASE("tactical screen: the boarding box gives the number of marines", "[ui][tactical]") {
    int marines = -1;
    ui::TacticalBoardScreen box(nullptr, 5, [&marines](bool, int n) { marines = n; });
    CHECK(box.marines() == 5);
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::left;
    box.handle(e);
    box.handle(e);
    CHECK(box.marines() == 3);
    e.key = ui::Key::right;
    box.handle(e);
    CHECK(box.marines() == 4);
    e.key = ui::Key::escape;
    CHECK(box.handle(e).kind == ui::Transition::Kind::pop);
    CHECK(marines == -1);
}

TEST_CASE("tactical screen: the panel shows the current ship alone while a scanned ship's window is open (#252)",
          "[ui][tactical][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    auto run = human_run();
    const auto panel = ui::load_tactical_panel_art(assets);
    REQUIRE(panel);
    run->panel = *panel;
    int scanned = -1;
    run->scan = [&scanned](const sim::TacticalState&, int ship) {
        scanned = ship;
        return ui::Transition::stay();  // the window itself is not the point here
    };
    const auto screen = open_screen(std::move(run));
    ticks_to_wait(*screen);
    REQUIRE(screen->waiting());
    const sim::TacticalState& s = screen->run()->state;
    render::Point on{};
    for (std::int32_t y = 10; y < 340 && on.x == 0; y += 10) {
        for (std::int32_t x = 10; x < 630 && on.x == 0; x += 10) {
            const ui::TacticalPick p = ui::tactical_pick(s, {x, y});
            if (p.what == ui::TacticalPick::What::ship && p.index != s.current && p.index > 0) {
                on = {x, y};
            }
        }
    }
    REQUIRE(on.x > 0);
    const auto look = [&screen](std::optional<render::Point> pointer) {
        if (pointer) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::mouse_move;
            e.pos = *pointer;
            screen->handle(e);
        }
        ui::Surface surface;
        screen->draw(surface);
        std::vector<std::uint8_t> systems;  // the window at the right: the systems, or the ship under the pointer
        for (std::int32_t y = 361; y < 468; ++y) {
            for (std::int32_t x = 401; x < 489; ++x) {
                systems.push_back(surface.pixels().at({x, y}));
            }
        }
        return systems;
    };
    click(*screen, centre(ui::TacticalButton::scan));
    REQUIRE(s.scan != 0);
    const auto alone = look(centre(ui::TacticalButton::scan));
    const auto pointed = look(on);
    CHECK(pointed == alone);  // while SCAN is lit the panel does not follow the pointer (recording 2026-12-20, #252)
    click(*screen, on);
    CHECK(scanned > 0);
    CHECK(look(std::nullopt) == alone);
    screen->tick();  // the window is closed again
    CHECK(look(std::nullopt) == pointed);
}

TEST_CASE("tactical screen: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][tactical][speed]") {
    // Only the test: the battle's own code stays as it is (feat-wide-combat works on it).
    speed_test::check_screen_speed([] { return open_screen(human_run()); });
}

TEST_CASE(
    "tactical screen: every held button takes its click once; a drag from the map clicks no button in the Remake "
    "(#252)",
    "[ui][tactical]") {
    using Type = ui::InputEvent::Type;
    for (const bool classic_keys : {false, true}) {
        CAPTURE(classic_keys);
        ui::ScreenStack stack;
        stack.set_original_keys([classic_keys] { return classic_keys; });
        auto opened = open_screen(human_run());
        ui::TacticalScreen& screen = *opened;
        stack.push(std::move(opened));
        ticks_to_wait(screen);
        REQUIRE(screen.waiting());
        CHECK(test::walk_held(screen) >= 1);
        const sim::TacticalState& s = screen.run()->state;
        const auto drag = [&stack](render::Point from, render::Point to) {
            ui::InputEvent e;
            e.button = ui::MouseButton::left;
            e.type = Type::mouse_down;
            e.pos = from;
            stack.handle(e);
            e.type = Type::mouse_move;
            e.pos = to;
            stack.handle(e);
            e.type = Type::mouse_up;
            stack.handle(e);
        };
        const render::Point scan = centre(ui::TacticalButton::scan), map{20, 20}, panel{108, 440};
        drag(map, scan);
        CHECK(s.scan == (classic_keys ? 1 : 0));
        const int before = s.scan;
        drag(panel, scan);  // not a drag of the screen's own
        CHECK(s.scan == 1 - before);
    }
}

namespace {
// A one-colour picture.
render::Sprite plain(render::Size size, std::uint8_t color) {
    render::Sprite s;
    s.size = size;
    s.coding = render::Sprite::Coding::raw;
    s.bytes.assign(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h), color);
    return s;
}

// A box over another screen: a click on its button closes it; what hangs at the pointer is colour 9.
class CarryBox final : public ui::Screen {
public:
    explicit CarryBox(const render::Sprite* lit) : lit_(lit) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "carry-box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    ui::Transition handle(const ui::InputEvent& e) override {
        return e.type == ui::InputEvent::Type::mouse_down ? ui::Transition::pop() : ui::Transition::stay();
    }
    [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override {
        return {{.field = {10, 10, 4, 4}, .picture = lit_, .at = {10, 10}}};
    }
    void draw(ui::Surface& s) override { draw_over_held(s); }
    void draw_over_held(ui::Surface& s) override { s.draw(hung_, {12, 12}); }

private:
    const render::Sprite* lit_;
    render::Sprite hung_ = plain({1, 1}, 9);
};
}  // namespace

TEST_CASE(
    "screen stack: what hangs at the pointer lies over a held button; a closed box tells the screen below where "
    "the pointer is (#252)",
    "[ui]") {
    const render::Sprite lit = plain({4, 4}, 5);
    std::vector<ui::InputEvent> events;
    ui::ScreenStack stack;
    stack.push(std::make_unique<test::HeldProbe>(std::vector<ui::HeldButton>{}, events));
    stack.push(std::make_unique<CarryBox>(&lit));
    ui::InputEvent e;
    e.button = ui::MouseButton::left;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {11, 11};
    stack.handle(e);
    ui::Surface surface;
    stack.draw(surface);
    CHECK(surface.pixels().at({11, 11}) == 5);
    CHECK(surface.pixels().at({12, 12}) == 9);
    e.type = ui::InputEvent::Type::mouse_up;
    stack.handle(e);
    REQUIRE(stack.size() == 1);
    REQUIRE(events.size() == 1);
    CHECK(events[0].type == ui::InputEvent::Type::mouse_move);
    CHECK(events[0].pos == render::Point{11, 11});
}

TEST_CASE("tactical screen: a tab let go beside it lights, but the list stays until the panel is made again (#347)",
          "[ui][tactical]") {
    using Type = ui::InputEvent::Type;
    using Kind = sim::TacticalOrder::Kind;
    ui::ScreenStack stack;
    auto run = human_run();
    auto panel = std::make_shared<ui::TacticalPanelArt>();
    for (auto& tab : panel->tabs) {
        for (auto& picture : tab) {
            auto sprite = std::make_shared<render::Sprite>();
            sprite->size = {74, 13};
            picture = std::move(sprite);
        }
    }
    run->panel = std::move(panel);
    auto opened = open_screen(std::move(run));
    ui::TacticalScreen& screen = *opened;
    stack.push(std::move(opened));
    ticks_to_wait(screen);
    REQUIRE(screen.waiting());
    const auto mouse = [&stack](Type type, render::Point at) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        stack.handle(e);
    };
    const render::Point specials{225, 367}, beside{108, 440}, map{150, 100};
    mouse(Type::mouse_down, specials);
    mouse(Type::mouse_move, beside);
    mouse(Type::mouse_up, beside);
    CHECK_FALSE(screen.listed_specials());
    mouse(Type::mouse_move, map);  // over the map the chosen SPECIALS list is drawn
    CHECK(screen.listed_specials());
    mouse(Type::mouse_move, beside);
    CHECK_FALSE(screen.listed_specials());
    screen.order({Kind::scan_mode});  // SCAN does not make the panel again
    screen.order({Kind::scan_mode});
    CHECK_FALSE(screen.listed_specials());
    screen.order({Kind::look, 20, 20});  // a click on the radar does
    CHECK(screen.listed_specials());

    mouse(Type::mouse_down, {150, 367});  // WEAPONS, let go beside it: the specials stay, over the map too
    mouse(Type::mouse_move, beside);
    mouse(Type::mouse_up, beside);
    CHECK(screen.listed_specials());
    mouse(Type::mouse_move, map);
    CHECK(screen.listed_specials());
    mouse(Type::mouse_down, {150, 367});  // a whole click changes the list at once
    mouse(Type::mouse_up, {150, 367});
    CHECK_FALSE(screen.listed_specials());
}

TEST_CASE("tactical screen: with two people a click takes back the AUTO of the side that is moving", "[ui][tactical]") {
    auto run = human_run();
    sim::CombatState& c = run->state.combat;
    c.players.w8(c.defender_player, sim::pf::control, 0x64);
    auto screen = open_screen(std::move(run));
    const sim::TacticalState& s = screen->run()->state;
    const auto owner = [&s] { return s.combat.ships.u8(s.current, sf::owner); };
    ticks_to_wait(*screen);
    REQUIRE(screen->waiting());
    const int first = owner();
    const bool attacks = first == s.combat.attacker_player;
    const int& on = attacks ? s.auto_attacker : s.auto_defender;
    const int& other_on = attacks ? s.auto_defender : s.auto_attacker;
    key(*screen, 'a');
    REQUIRE(on == 1);
    ticks_to_wait(*screen);
    REQUIRE(screen->waiting());
    REQUIRE(owner() != first);  // the other one plays by hand
    key(*screen, 't');
    for (int k = 0; k < 5000 && !screen->ended() && (owner() != first || screen->waiting()); ++k) {
        if (screen->waiting()) {
            key(*screen, 't');
        }
        screen->tick();
    }
    REQUIRE_FALSE(screen->ended());
    REQUIRE(owner() == first);
    click(*screen, {300, 200});
    CHECK(on == 0);
    CHECK(other_on == 0);
    ticks_to_wait(*screen);
    CHECK(owner() == first);  // his ships wait for his orders again
}

TEST_CASE("tactical screen: help in a battle with a weapon no rule knows (a damaged or strange save)",
          "[ui][tactical]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto design = sim::DesignRules::from_rule_file(*file);
    REQUIRE(design.has_value());
    for (const int weapon : {3, 300, -3}) {
        INFO("weapon " << weapon);
        auto run = human_run();
        run->panel = std::make_shared<ui::TacticalPanelArt>();
        run->design = &*design;
        for (int i = 1; i < run->state.combat.count; ++i) {
            run->state.combat.ships.w16(i, sf::weapon(0, sf::w_id), weapon);
        }
        auto screen = open_screen(std::move(run));
        ticks_to_wait(*screen);
        REQUIRE(screen->waiting());
        ui::ScreenHelp help;
        CHECK_NOTHROW(help = screen->help());  // asked for at every click of the right button
        CHECK_FALSE(help.areas.empty());
    }
}

// Classic's key Z plays by the rules of the original's super-fast mode (docs/re/tactical-ai.md 10); the Remake's only
// leaves the pictures out.
TEST_CASE("tactical screen: the key Z starts the super-fast rules in Classic only (#743)", "[ui][tactical]") {
    for (const bool classic_mode : {false, true}) {
        CAPTURE(classic_mode);
        auto run = human_run();
        run->super_fast_rules = classic_mode;
        run->moves = std::make_shared<sim::TacticalMoves>();
        auto screen = open_screen(std::move(run));
        key(*screen, 'a');
        ticks_to_wait(*screen);
        if (!screen->waiting()) {
            key(*screen, 'a');  // AUTO off again: a ship waits
            ticks_to_wait(*screen);
        }
        REQUIRE(screen->waiting());
        CHECK(screen->run()->state.fast_forward == 0);
        key(*screen, 'z');
        CHECK(screen->auto_on());
        CHECK(screen->run()->state.fast_forward == (classic_mode ? 1 : 0));
        // A saved battle knows it.
        const auto lines = screen->run()->moves->lines();
        CHECK((std::ranges::find(lines, "super-fast 1") != lines.end()) == classic_mode);
        sim::TacticalMoves again;
        CHECK(again.read("super-fast 1"));
        if (!screen->ended()) {  // AUTO off ends the mode
            key(*screen, 'a');
            CHECK_FALSE(screen->auto_on());
            CHECK(screen->run()->state.fast_forward == 0);
        }
    }
}

// Classic with a game of the Remake: the key is taken when the original takes it, the battle keeps its rules (#1545).
TEST_CASE("tactical screen: in Classic Z waits for a ship, also in a game of the Remake (#1545)", "[ui][tactical]") {
    // The ship that waits is given to the computer by one key, then perhaps Z. How long the battle lasts then.
    const auto ticks_to_the_end = [](bool classic_program, char first, char second) {
        auto run = human_run();
        run->fast_key_waits = classic_program;
        run->moves = std::make_shared<sim::TacticalMoves>();
        auto screen = open_screen(std::move(run));
        key(*screen, 'a');
        ticks_to_wait(*screen);
        if (!screen->waiting()) {
            key(*screen, 'a');
            ticks_to_wait(*screen);
        }
        REQUIRE(screen->waiting());
        key(*screen, first);
        CHECK(screen->auto_on());
        REQUIRE_FALSE(screen->waiting());
        if (second != 0) {
            key(*screen, second);
        }
        CHECK(screen->auto_on());
        CHECK(screen->run()->state.fast_forward == 0);
        const auto lines = screen->run()->moves->lines();
        CHECK(std::ranges::find(lines, "super-fast 1") == lines.end());
        int ticks = 0;
        for (; ticks < 100000 && !screen->ended(); ++ticks) {
            screen->tick();
        }
        REQUIRE(screen->ended());
        return ticks;
    };
    const int slow = ticks_to_the_end(true, 'a', 0);
    CHECK(ticks_to_the_end(false, 'a', 0) == slow);
    CHECK(ticks_to_the_end(true, 'z', 0) < slow);     // a ship waits: taken
    CHECK(ticks_to_the_end(true, 'a', 'z') == slow);  // none waits: Classic does not take it
    CHECK(ticks_to_the_end(false, 'a', 'z') < slow);
}

// Off has two meanings: the original's point defence fires all the same, the Remake's is silent, and the line says so.
TEST_CASE("tactical screen: clicks on a weapon line switch it off completely and show it (#737)", "[ui][tactical]") {
    const bool remake = GENERATE(false, true);
    const int layout = GENERATE(0, 1, 2);  // the original's panel, the same on a wide canvas, the wide one's tiles
    const bool defends = GENERATE(false, true);  // the mount for point defence
    CAPTURE(remake, layout, defends);
    const std::int32_t width = layout == 0 ? 640 : 1280;
    static const ComfortFeatures comforts{};
    const ui::BattleTilePlan plan = layout == 2 ? ui::battle_tiles_for(width, comforts) : ui::BattleTilePlan{};
    auto run = human_run();
    run->options.defence_off = remake;
    run->comforts = layout == 2 ? &comforts : nullptr;
    sim::RecordTable& S = run->state.combat.ships;
    for (int k = 1; k < run->state.combat.count; ++k) {
        S.w16(k, sf::weapon(0, sf::w_id), 3);
        S.w16(k, sf::weapon(0, sf::w_mods), defends ? 4 : 0);
        S.w8(k, sf::weapon(0, sf::w_count), 5);
        S.w8(k, sf::weapon(0, sf::w_state), 1);
    }
    const auto screen = open_screen(std::move(run));
    screen->set_canvas_width(width);
    ticks_to_wait(*screen);
    REQUIRE(screen->waiting());
    const sim::TacticalState& s = screen->run()->state;
    const int ship = s.current;
    render::Point line = ui::TacticalPanelPlaces::for_tiles({width, 480}, plan)
                             .on_canvas(render::Point{ui::kTacticalRowX1 + 10, ui::kTacticalRowY + 3});
    if (layout == 2) {
        const ui::BattleTilePlace* weapons = plan.find(true, BattleContent::weapons);
        REQUIRE(weapons != nullptr);
        line = {weapons->from + 30, ui::kTacticalRowY + 3};
    }
    const auto look = [&] {
        const auto lines = ui::tactical_weapon_lines(s, nullptr, classic().combat, ui::TacticalTexts{}, ship, {});
        REQUIRE_FALSE(lines.empty());
        return lines.front();
    };
    using Look = ui::TacticalPanelLine::Look;
    CHECK_FALSE(look().shut);
    CHECK(screen->tooltip(line).starts_with("On.") == remake);
    click(*screen, line);
    CHECK(s.combat.ships.i8(ship, sf::weapon(0, sf::w_state)) == 0);
    CHECK_FALSE(look().shut);
    CHECK(look().look == Look::used);
    CHECK(screen->tooltip(line).starts_with("Held") == remake);
    CHECK((screen->tooltip(line).find("missiles") != std::string::npos) == (remake && defends));
    click(*screen, line);
    CHECK(s.combat.ships.i8(ship, sf::weapon(0, sf::w_state)) == (remake ? sim::kWeaponShut : -1));
    CHECK(look().shut == remake);
    CHECK((look().look == Look::off || !remake));
    CHECK(screen->tooltip(line).starts_with("Off") == remake);
    CHECK((screen->tooltip(line).find("also against missiles") != std::string::npos) == (remake && defends));
    CHECK(screen->tooltip({line.x, 100}).empty());  // the map has none
    click(*screen, line);
    CHECK(s.combat.ships.i8(ship, sf::weapon(0, sf::w_state)) == 1);
    CHECK_FALSE(look().shut);
}

TEST_CASE("lost press: battle and boarding (#1507)", "[ui][lost-press]") {
    lost_press::check<ui::TacticalScreen>([] { return open_screen(human_run()); });
    int acts = 0;
    lost_press::check<ui::TacticalBoardScreen>(
        [&] {
            return std::make_unique<ui::TacticalBoardScreen>(std::make_shared<ui::TacticalPanelArt>(), 5,
                                                             [&acts](bool, int) { ++acts; });
        },
        {.points = {{250, 256}, {300, 256}},
         .acts = [&acts] { return acts; },
         .shows =
             [](const ui::Screen& s) {
                 return std::to_string(dynamic_cast<const ui::TacticalBoardScreen&>(s).marines());
             }});
}

// Without pictures the panel's buttons are no fields, as with the enlarged boxes: the press finds the map's. What a
// click of the map does is seen on the scan: with it on, a click on a ship looks at that ship.
TEST_CASE("tactical screen: Escape under a press on the options panel gives no order", "[ui][tactical]") {
    int looked = 0;
    const auto scanning = [&looked] {
        auto run = human_run();
        run->scan = [&looked](const sim::TacticalState&, int) {
            ++looked;
            return ui::Transition::stay();
        };
        auto made = open_screen(std::move(run));
        ticks_to_wait(*made);
        (void)key(*made, 's');
        return made;
    };
    std::optional<render::Point> ship;
    {
        const auto probe = scanning();
        for (std::int32_t y = 4; y < 480 && !ship; y += 8) {
            for (std::int32_t x = 4; x < 640 && !ship; x += 8) {
                (void)click(*probe, {x, y});
                if (looked > 0 && probe->run()->state.scan != 0) {
                    ship = render::Point{x, y};
                }
            }
        }
    }
    REQUIRE(ship);
    auto owned = scanning();
    ui::TacticalScreen& screen = *owned;
    ui::ScreenStack stack;
    stack.push(std::move(owned));
    const auto send = [&stack](ui::InputEvent::Type type, render::Point at) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.button = ui::MouseButton::left;
        stack.handle(e);
    };
    const auto slide = [&stack] {
        for (int k = 0; k < 60; ++k) {
            stack.tick();
        }
    };
    ui::InputEvent o;
    o.type = ui::InputEvent::Type::key_down;
    o.key = ui::Key::character;
    o.character = 'o';
    stack.handle(o);
    slide();
    REQUIRE(screen.options().is_open());
    looked = 0;
    send(ui::InputEvent::Type::mouse_down, *ship);
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    stack.handle(escape);
    slide();
    REQUIRE_FALSE(screen.options().shown());
    send(ui::InputEvent::Type::mouse_up, *ship);
    CHECK(looked == 0);
    // The next click of the map is one again.
    send(ui::InputEvent::Type::mouse_down, *ship);
    send(ui::InputEvent::Type::mouse_up, *ship);
    CHECK(looked == 1);
}

TEST_CASE("tactical screen: the guide sends nobody to the radar while a missile warning stands there (#1920)",
          "[ui][tactical]") {
    const bool warned = GENERATE(false, true);
    INFO("warning " << warned);
    constexpr int kCampaignShip = 0x1E;
    auto screen = open_screen(human_run());
    ticks_to_wait(*screen);
    REQUIRE(screen->waiting());
    // The test's own ship is moved after the battle has come to rest, far from what is looked at.
    auto& s = const_cast<sim::TacticalState&>(screen->run()->state);  // NOLINT(cppcoreguidelines-pro-type-const-cast)
    sim::CombatState& c = s.combat;
    int target = 0;
    for (int i = 1; i < c.count && target == 0; ++i) {
        if (i != s.current && c.ships.u8(i, sf::removed) == 0) {
            target = i;
        }
    }
    REQUIRE(target > 0);
    const int x = c.ships.u8(s.current, sf::grid_x), y = c.ships.u8(s.current, sf::grid_y);
    c.ships.w8(target, sf::grid_x, x < sim::kTacticalGridW / 2 ? sim::kTacticalGridW - 4 : 1);
    c.ships.w8(target, sf::grid_y, y < sim::kTacticalGridH / 2 ? sim::kTacticalGridH - 4 : 1);
    c.ships.w16(target, kCampaignShip, 7);
    s.step_word = warned ? 1 : 0;
    const std::vector<std::uint16_t> ships{7};
    ui::GuideAnswer out;
    screen->guide_place({.part = ui::GuidePart::radar, .ships = ships}, out);
    REQUIRE_FALSE(out.done);
    CHECK(out.players_choice == warned);
    CHECK(out.mark.has_value() != warned);
}

// One field lies over the whole screen while the other side moves (docs/re/input-fields.md "Battle").
TEST_CASE("tactical screen: in Classic the options open only while a ship waits (#2059)", "[ui][tactical][classic]") {
    for (const bool classic_program : {true, false}) {
        CAPTURE(classic_program);
        auto run = human_run();
        run->fast_key_waits = classic_program;
        auto screen = open_screen(std::move(run));
        ticks_to_wait(*screen);
        REQUIRE(screen->waiting());
        key(*screen, 't');  // the end of the side's turn
        REQUIRE_FALSE(screen->waiting());
        REQUIRE_FALSE(screen->auto_on());
        click(*screen, centre(ui::TacticalButton::options));
        CHECK(screen->options().wanted() == !classic_program);
        ticks_to_wait(*screen);
        if (classic_program && screen->waiting()) {
            click(*screen, centre(ui::TacticalButton::options));
            CHECK(screen->options().wanted());
        }
    }
}
