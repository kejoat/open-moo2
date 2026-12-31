// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Running turns (#294) and the message log of a game (#293) in the program: a run of turns gives the save of the same
// number of single turns, every stop reason stops, the log is only filled where asked for, Classic keeps nothing.
// Synthetic data; the comparison with the windows of real turns is tests/app/turn_events_data_test.cpp.
#include "openmoo2/app/run_turns.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <vector>

#include "../../src/app/src/auto_turn.hpp"
#include "../../src/app/src/battle_questions.hpp"
#include "../save/synthetic_save.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/log_words.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/turn_windows.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/message_log_screen.hpp"
#include "openmoo2/ui/run_status_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// The parts of a running program that a turn run needs.
struct Game {
    app::Options options;
    app::Session session;
    ComfortSettings settings{};
    std::unique_ptr<ui::ScreenStack> stack = std::make_unique<ui::ScreenStack>();
    std::unique_ptr<app::Comforts> comforts;
};

// Starts such a program on the synthetic galaxy save.
// `real`: a data folder with the game's own pictures, for a test that opens a window.
void setup(Game& g, const std::string& name, bool classic = false, const std::string& real = {}) {
    const auto data = test::make_galaxy_data(name + "-data", true);
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    for (save::Colony& c : parsed->colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    parsed->header.raw[save::kGameModeOffset] = 0;
    parsed->header.raw[save::kDifficultyOffset] = 2;
    parsed->header.stardate_x10 = 35000;
    parsed->header.raw[save::kStardateHighOffset] = 0;
    parsed->header.raw[save::kStardateHighOffset + 1] = 0;
    // One human: the empire the screens show; the others play by themselves.
    for (std::size_t p = 0; p < parsed->players.size(); ++p) {
        auto& raw = parsed->players[p].raw;
        raw[0x24] = p == 0 ? 0 : 1;    // eliminated: the turn skips the empire
        raw[0x28] = p == 0 ? 100 : 0;  // 100 = a human
        raw[0x89F] = 0;                // a government the spies' tables know
    }
    const fs::path file = data / "SAVE1.GAM";
    REQUIRE(save::write_original_save_file(file, *parsed).has_value());
    g.options.load = file.string();
    g.options.data_dir = real.empty() ? data.string() : real;
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    g.session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    g.session.game_mode = save::SidecarMode::classic;  // an original save plays on in Classic (#203)
    g.session.comforts = classic ? ComfortFeatures::none() : ComfortFeatures{};
    g.session.comforts.run_turns = !classic;  // off until the player switches it on (S132)
    g.settings.comforts = g.session.comforts;
    auto map = app::open_galaxy_map(g.options, g.session);
    REQUIRE(map);
    g.stack->push(std::move(*map));
    g.comforts = std::make_unique<app::Comforts>(g.options, g.session, *g.stack, g.settings);
}

// The key that runs turns.
ui::InputEvent shift_t() {
    ui::InputEvent e;
    e.key = ui::Key::character;
    e.character = 't';
    e.shift = true;
    return e;
}

// Lets the program run until nothing happens any more: the box of the run, the turns, the windows (a window is closed
// with Escape, as a player who reads each of them does).
void settle(Game& g, int max_ticks = 4000) {
    for (int n = 0; n < max_ticks && !g.stack->finished(); ++n) {
        g.stack->tick();
        g.comforts->tick();
        auto* map = dynamic_cast<ui::GalaxyMapScreen*>(g.stack->top());
        if (map != nullptr && !map->has_start_prompt() && !g.session.run.active) {
            return;
        }
        if (map == nullptr && g.stack->top()->name() != "run-turns") {
            ui::InputEvent escape;
            escape.key = ui::Key::escape;
            g.stack->handle(escape);
        }
    }
}

// One turn by clicking the turn button.
void single_turn(Game& g) {
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {580, 450};
    g.stack->handle(click);
    click.type = ui::InputEvent::Type::mouse_up;
    g.stack->handle(click);
    settle(g);
}

// The game as a save file, to compare two runs.
std::vector<std::uint8_t> game_bytes(const Game& g) {
    auto bytes = save::serialize_save(*g.session.save, "x.gam");
    REQUIRE(bytes.has_value());
    return std::move(*bytes);
}

}  // namespace

TEST_CASE("run turns: a run goes on while nobody sees the window (#1852)", "[app][run]") {
    const auto art = std::make_shared<ui::HelpBoxArt>(
        ui::HelpBoxArt{.box = std::make_shared<ui::NoticeBoxArt>(), .fonts = std::make_shared<render::FontSet>()});
    int steps = 0;
    ui::ScreenStack stack;
    stack.push(std::make_unique<ui::RunStatusScreen>(
        art, "title", "text",
        [&steps]() -> ui::Transition {
            ++steps;
            return ui::Transition::stay();
        },
        [] {}));
    stack.tick();
    CHECK(steps == 0);  // the box is shown first
    ui::Surface surface;
    stack.pass_unseen(surface);
    stack.tick();
    CHECK(steps == 1);
}

// Without a picture between the two, the box stays on the screen from the first turn to the last.
TEST_CASE("run turns: between two turns the box is on top or no picture is shown (#2449)", "[app][run]") {
    Game g;
    setup(g, "openmoo2-run-box");
    ComfortFeatures& on = g.session.comforts;
    on.run_limit = 5;
    on.stop_arrivals = on.stop_fleets = on.stop_events = on.stop_battles = false;
    on.stop_diplomacy = on.stop_spies = on.stop_leaders = on.stop_summary = false;
    g.settings.comforts = on;
    CHECK_FALSE(app::between_run_turns(g.session, g.stack->top()));
    REQUIRE(g.comforts->key(shift_t()));
    int between = 0;
    for (int n = 0; n < 200 && g.session.run.active; ++n) {
        g.stack->tick();
        g.comforts->tick();
        if (!g.session.run.active) {
            break;
        }
        const bool box = g.stack->top()->name() == "run-turns";
        const bool away = app::between_run_turns(g.session, g.stack->top());
        INFO("tick " << n << ", on top " << g.stack->top()->name());
        CHECK(box != away);
        between += away ? 1 : 0;
    }
    CHECK(between > 0);
    CHECK_FALSE(app::between_run_turns(g.session, g.stack->top()));  // the end of the run is seen
    CHECK_FALSE(app::between_run_turns(g.session, nullptr));
}

TEST_CASE("run turns: a run gives the game of the same number of single turns, byte for byte", "[app][run]") {
    Game run;
    Game single;
    setup(run, "openmoo2-run-a");
    setup(single, "openmoo2-run-b");
    REQUIRE(app::human_empires(run.session) == 1);
    run.session.comforts.run_limit = 5;
    run.settings.comforts = run.session.comforts;
    run.session.comforts.stop_arrivals = run.session.comforts.stop_fleets = run.session.comforts.stop_events = false;
    run.session.comforts.stop_battles = run.session.comforts.stop_diplomacy = run.session.comforts.stop_spies = false;
    run.session.comforts.stop_leaders = run.session.comforts.stop_summary = false;
    run.settings.comforts = run.session.comforts;

    REQUIRE(run.comforts->key(shift_t()));
    settle(run);
    INFO(run.session.run.note_english);
    const int turns = static_cast<int>(run.session.save->header.stardate_x10) - 35000;
    CHECK(turns >= 1);
    for (int n = 0; n < turns; ++n) {
        single_turn(single);
    }
    CHECK(single.session.save->header.stardate_x10 == run.session.save->header.stardate_x10);
    CHECK(game_bytes(run) == game_bytes(single));
}

TEST_CASE("TURN that comes again before the next picture lets the windows of the turn open", "[app][turn][run]") {
    for (const bool classic : {false, true}) {
        INFO((classic ? "classic" : "remake"));
        Game g;
        setup(g, classic ? "openmoo2-turn-again-c" : "openmoo2-turn-again", classic);
        // The automatic save of this turn has no folder to go to: a box says so after the turn.
        const fs::path file = fs::path(g.options.load).parent_path() / "no-folder";
        std::ofstream(file) << "a file";
        g.session.auto_save_dir = file / "saves";
        const auto press = [&g](bool shift) {
            ui::InputEvent t = shift_t();
            t.shift = shift;
            if (!g.comforts->key(t)) {
                g.stack->handle(t);
            }
        };
        const auto map = [&g]() -> ui::GalaxyMapScreen& {
            auto* top = dynamic_cast<ui::GalaxyMapScreen*>(g.stack->top());
            REQUIRE(top != nullptr);
            return *top;
        };
        // Pressed three times while the program was busy.
        for (int n = 0; n < 3; ++n) {
            press(false);
        }
        press(true);  // nor does a run of turns begin
        CHECK(g.session.save->header.stardate_x10 == 35001);
        CHECK_FALSE(g.session.pending_reports.empty());
        CHECK_FALSE(g.session.run.active);
        // Without a window to come TURN works again (the made-up data have no pictures, so none can be clicked away).
        REQUIRE(map().has_start_prompt());
        map().set_start_prompt(nullptr);
        // The made-up game has no human: every turn ends it, and TURN would show that end (#1146).
        g.session.game_end.reset();
        g.session.windows_held = false;
        press(false);
        CHECK(g.session.save->header.stardate_x10 == 35002);
    }
}

TEST_CASE("run turns: only the turn that reaches the limit or an event sounds (#2671)", "[app][run][audio]") {
    for (const bool event : {false, true}) {
        INFO("event " << event);
        Game g;
        setup(g, event ? "openmoo2-run-event-sound" : "openmoo2-run-limit-sound");
        auto& session = g.session;
        session.program_mode = save::SidecarMode::modern;
        session.comforts.stop_events = true;
        session.run.active = true;
        session.run.limit = 3;
        const int last = event ? 2 : 3;
        for (int turn = 1; turn <= last; ++turn) {
            INFO("turn " << turn);
            session.run.done = turn;
            session.pending_effects.clear();
            const auto error = app::end_turn(session);
            INFO(error);
            REQUIRE(error.empty());
            session.pending_effects.push_back({.effect = audio::Effect::click});
            // Give the synthetic turn just the stop reason under test.
            session.game_end.reset();
            session.run.pending.clear();
            if (event && turn == last) {
                session.run.pending.push_back({app::StopCause::event, "an event"});
            }
            REQUIRE(app::run_after_turn(session, true) == (turn < last));
            const auto& orders = session.pending_effects;
            CHECK(std::ranges::count(orders, audio::Effect::new_turn, &audio::EffectOrder::effect) ==
                  (turn == last ? 1 : 0));
            CHECK(std::ranges::count(orders, audio::Effect::click, &audio::EffectOrder::effect) == 1);
        }
    }
}

TEST_CASE("run turns: a run that a key stops sounds once at its end (#2832)", "[app][run][audio]") {
    // Pressed on the map between two turns, or while the next turn is worked out: that turn brings its own call.
    for (const bool classic : {false, true}) {
        for (const bool in_turn : {false, true}) {
            CAPTURE(classic, in_turn);
            Game g;
            setup(g, std::string{"openmoo2-run-key-sound"} + (classic ? "-c" : "") + (in_turn ? "-t" : ""));
            auto& session = g.session;
            session.program_mode = classic ? save::SidecarMode::classic : save::SidecarMode::modern;
            session.run.active = true;
            session.run.limit = 5;
            auto* map = dynamic_cast<ui::GalaxyMapScreen*>(g.stack->top());
            REQUIRE(map != nullptr);
            const auto calls = [&session] {
                return std::ranges::count(session.pending_effects, audio::Effect::new_turn,
                                          &audio::EffectOrder::effect);
            };
            const auto turn = [&](int number) {
                session.run.done = number;
                const auto error = app::end_turn(session);
                INFO(error);
                REQUIRE(error.empty());
                session.game_end.reset();  // the made-up game ends with every turn
                session.run.pending.clear();
                return app::run_after_turn(session, true);
            };
            session.pending_effects.clear();
            REQUIRE(turn(1));
            REQUIRE(turn(2));
            CHECK(calls() == 0);  // quiet as long as it goes on
            if (in_turn) {
                app::stop_run(session, "a key or a click", "Run stopped.", "Durchlauf angehalten.");
                CHECK_FALSE(turn(3));
            } else {
                ui::InputEvent press;
                press.key = ui::Key::escape;
                REQUIRE(g.comforts->key(press));
            }
            REQUIRE_FALSE(session.run.active);
            map->set_start_prompt(nullptr);
            g.comforts->tick();
            CHECK(calls() == (classic ? 0 : 1));
            g.comforts->tick();
            CHECK(calls() == (classic ? 0 : 1));
        }
    }
}

TEST_CASE("run turns: the limit ends a run and says so", "[app][run]") {
    Game g;
    setup(g, "openmoo2-run-limit");
    g.session.comforts.run_limit = 3;
    g.settings.comforts = g.session.comforts;
    REQUIRE(g.comforts->key(shift_t()));
    settle(g);
    CHECK_FALSE(g.session.run.active);
    CHECK(g.session.run.done <= 3);
    // Something else may have stopped that run. With nothing waiting it is the limit, not a turn earlier (#1167).
    g.session.run.active = true;
    g.session.run.limit = 3;
    g.session.run.pending.clear();
    g.session.run.done = 2;
    CHECK(app::run_after_turn(g.session, true) == true);
    g.session.run.done = 3;
    CHECK(app::run_after_turn(g.session, true) == false);
    CHECK_FALSE(g.session.run.active);
    CHECK(g.session.run.note_english == "Run ended after 3 turns.");
}

TEST_CASE("run turns: a stopped run does not go on by itself with \"wait after every turn\" off (#2249)",
          "[app][run]") {
    // Asked of the step behind a turn itself: a whole turn ends the made-up game.
    Game g;
    setup(g, "openmoo2-run-no-wait");
    g.session.options.turn_wait = false;
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(g.stack->top());
    REQUIRE(map != nullptr);
    map->set_start_prompt(nullptr);
    // The made-up bytes are random: nothing marked for the player, no colony a stranger could be at.
    auto calm = std::make_shared<save::SaveFile>(*g.session.save);
    calm->tail[save::kInterestingOffset - save::kTailOffset + static_cast<std::size_t>(g.session.viewer)] = 0;
    for (auto& star : calm->stars) {
        star.raw[0x38] = 0;
    }
    g.session.save = calm;
    REQUIRE(app::quiet_turn(g.session, map->view()));
    g.session.run.active = true;
    g.session.run.limit = 1;
    g.session.run.done = 1;
    CHECK_FALSE(app::run_after_turn(g.session, true));
    app::arm_next_turn(g.session, *map);
    CHECK_FALSE(map->has_start_prompt());
    // Once the note is told, a quiet turn goes on as before.
    g.session.run.note_english.clear();
    app::arm_next_turn(g.session, *map);
    CHECK(map->has_start_prompt());
    // The turn that starts by itself has the clock at the pointer, from its note on until somebody stops it (#2477).
    CHECK_FALSE(g.session.clock.shown());
    g.stack->tick();
    REQUIRE(g.stack->top()->name() == "turn-note");
    CHECK(g.session.clock.number() == 7);
    g.stack->handle({.type = ui::InputEvent::Type::key_down, .key = ui::Key::escape});
    CHECK_FALSE(g.session.clock.shown());
    // And a map that waits for the player has the ordinary one again.
    g.session.clock.show();
    g.session.options.turn_wait = true;
    app::arm_next_turn(g.session, *map);
    CHECK_FALSE(g.session.clock.shown());
}

TEST_CASE("run turns: every reason the player wants stops it, a reason switched off does not", "[app][run]") {
    using app::StopCause;
    Game g;
    setup(g, "openmoo2-run-stops");
    g.session.run.active = true;
    g.session.run.limit = 10;
    g.session.run.done = 1;
    struct Case {
        StopCause cause;
        bool ComfortFeatures::* flag;
    };
    const Case cases[] = {
        {StopCause::arrival, &ComfortFeatures::stop_arrivals}, {StopCause::fleet, &ComfortFeatures::stop_fleets},
        {StopCause::battle, &ComfortFeatures::stop_battles},   {StopCause::diplomacy, &ComfortFeatures::stop_diplomacy},
        {StopCause::leader, &ComfortFeatures::stop_leaders},   {StopCause::spy, &ComfortFeatures::stop_spies},
        {StopCause::event, &ComfortFeatures::stop_events},     {StopCause::summary, &ComfortFeatures::stop_summary}};
    for (const Case& c : cases) {
        INFO(static_cast<int>(c.cause));
        g.session.comforts = ComfortFeatures{};
        g.session.comforts.run_turns = true;  // off at first (S132)
        g.session.run.active = true;
        g.session.run.pending = {{c.cause, "something"}};
        CHECK(app::run_after_turn(g.session, true) == false);
        CHECK_FALSE(g.session.run.active);
        CHECK(g.session.run.note_english.find("something") != std::string::npos);
        g.session.comforts.*(c.flag) = false;
        g.session.run.active = true;
        g.session.run.pending = {{c.cause, "something"}};
        CHECK(app::run_after_turn(g.session, true) == true);
        CHECK(g.session.run.active);
    }
    // The questions and notices stop whatever the settings say.
    for (const StopCause cause : {StopCause::question, StopCause::notice, StopCause::game_end}) {
        g.session.comforts = ComfortFeatures::none();
        g.session.comforts.run_turns = true;
        g.session.run.active = true;
        g.session.run.pending = {{cause, "why"}};
        CHECK(app::run_after_turn(g.session, true) == false);
    }
    // Something that only tells never does.
    g.session.comforts = ComfortFeatures::none();
    g.session.comforts.run_turns = true;
    g.session.run.active = true;
    g.session.run.pending = {{StopCause::none, "tells"}};
    CHECK(app::run_after_turn(g.session, true) == true);
    // The limit.
    g.session.run.pending.clear();
    g.session.run.done = g.session.run.limit;
    CHECK(app::run_after_turn(g.session, true) == false);
}

TEST_CASE("run turns: an own ship that arrives stops a run, at a star visited before as well (#1373)", "[app][run]") {
    constexpr std::size_t kShip = 2, kTo = 7;
    Game g;
    setup(g, "openmoo2-run-arrive");
    // Not with a whole turn: in the made-up game it ends the game and gives the ship to somebody else.
    const auto game = [&g](std::uint8_t mode, std::uint16_t star) {
        auto save = std::make_shared<save::SaveFile>(*g.session.save);
        for (save::Ship& s : save->ships) {
            s.mode = save::kShipFreeMode;
        }
        save->header.stardate_x10 = 35001;
        save::Ship& ship = save->ships[kShip];
        ship.owner = static_cast<std::uint8_t>(g.session.viewer);
        ship.mode = mode;
        ship.star_or_trip = star;
        return save;
    };
    const auto arrivals_after = [&g](const save::SaveFile& before, const std::shared_ptr<save::SaveFile>& now) {
        g.session.save = now;
        app::note_arrivals(g.session, before);
        app::record_turn_events(g.session);
        return std::ranges::count(g.session.run.pending, app::StopCause::arrival, &app::PendingStop::cause);
    };
    const auto there = game(0, kTo);
    g.session.run.active = true;
    g.session.run.limit = 10;
    g.session.run.done = 1;
    for (const std::uint8_t under_way : {std::uint8_t{1}, std::uint8_t{2}}) {
        CHECK(arrivals_after(*game(under_way, 500 + kTo), there) == 1);
        CHECK_FALSE(app::run_after_turn(g.session, true));
        g.session.run.active = true;
    }
    CHECK(arrivals_after(*there, there) == 0);                            // it stays there
    CHECK(arrivals_after(*game(1, 500 + kTo), game(1, 500 + kTo)) == 0);  // still on its way
    const auto lost = game(0, kTo);
    lost->ships[kShip].owner = 1;
    CHECK(arrivals_after(*game(1, 500 + kTo), lost) == 0);
    g.session.run.active = false;  // outside a run nobody asks
    CHECK(arrivals_after(*game(1, 500 + kTo), there) == 0);
}

TEST_CASE("run turns: every window of a very large turn is read, however many there are (#2073)", "[app][run]") {
    constexpr std::size_t kStars = 254, kLeaders = 3, kLeaderStatus = 0x39, kLeaderEmployer = 0x3A, kLevel = 0x38;
    constexpr int kArrived = 0x34, kSpecial = 0x28, kSeesAll = 0x8BA;
    Game g;
    setup(g, "openmoo2-run-many-windows");
    const auto viewer = static_cast<sim::PlayerId>(g.session.viewer);
    auto save = std::make_shared<save::SaveFile>(*g.session.save);
    save->stars.resize(kStars + 1, save->stars.front());
    save->star_count = static_cast<std::uint16_t>(kStars);
    save->header.stardate_x10 = 35001;  // nothing is reported at the first stardate
    auto state = save::to_turn_state(*save, "x.gam");
    REQUIRE(state.has_value());
    for (std::size_t s = 0; s < kStars; ++s) {
        state->stars.w8(static_cast<int>(s), kSpecial, 0);
        state->stars.w8(static_cast<int>(s), kArrived, std::int64_t{1} << viewer);
    }
    state->players.w8(viewer, kSeesAll, 0);
    state->reports_done = 0;  // the made-up save holds any bytes there
    for (std::size_t l = 0; l < kLeaders; ++l) {
        state->leaders.w8(static_cast<int>(l), kLeaderStatus, 0);
        state->leaders.w8(static_cast<int>(l), kLeaderEmployer, viewer);
        state->leaders.w8(static_cast<int>(l), kLevel, 1);
    }
    REQUIRE_FALSE(save::apply_turn_state(*save, *state, "x.gam"));
    g.session.save = save;
    g.session.run.active = true;
    g.session.run.limit = 10;
    g.session.run.done = 1;
    g.session.run.pending.clear();
    REQUIRE(sim::next_leader_level(*state, viewer));
    CHECK(app::run_after_turn(g.session, true));
    const auto after = save::to_turn_state(*g.session.save, "x.gam");
    REQUIRE(after.has_value());
    CHECK_FALSE(sim::next_arrival_report(*after, viewer));
    CHECK_FALSE(sim::next_leader_level(*after, viewer));  // the windows behind the 256th
}

TEST_CASE("run turns: not with more than one human, not in Classic, not when switched off", "[app][run]") {
    Game many;
    setup(many, "openmoo2-run-many");
    auto save = std::make_shared<save::SaveFile>(*many.session.save);
    save->players[1].raw[0x24] = 0;
    save->players[1].raw[0x28] = 100;
    many.session.save = save;
    CHECK(app::human_empires(many.session) == 2);
    CHECK(many.session.save->header.stardate_x10 == 35000);
    CHECK(many.comforts->key(shift_t()));
    CHECK(many.session.save->header.stardate_x10 == 35000);
    CHECK(many.stack->top()->name() == "galaxy-map");
    INFO(many.session.run.note_english << " / done " << many.session.run.done);
    CHECK_FALSE(many.session.run.active);
    CHECK(many.stack->top()->name() == "galaxy-map");  // no box of a run opened

    Game classic;
    setup(classic, "openmoo2-run-classic", true);
    CHECK_FALSE((classic.comforts->key(shift_t()) && classic.session.run.active));
    CHECK_FALSE(classic.session.run.active);
    ui::InputEvent f10;
    f10.key = ui::Key::function;
    f10.number = 10;
    CHECK_FALSE(classic.comforts->interrupt_run(f10));

    Game off;
    setup(off, "openmoo2-run-off");
    off.session.comforts.run_turns = false;
    off.settings.comforts = off.session.comforts;
    (void)off.comforts->key(shift_t());  // without the key the switch was never asked (#1167)
    CHECK_FALSE(off.session.run.active);
    CHECK(off.session.run.done == 0);
    CHECK(off.session.save->header.stardate_x10 <= 35001);  // T ends one turn, as before
}

namespace {
// The texts of the message log, newest first.
std::vector<std::string> texts_of(const MessageLog& log) {
    std::vector<std::string> out;
    for (const TurnEvent& e : log.newest_first(kAllEventKinds)) {
        out.push_back(e.text);
    }
    return out;
}
bool has_text(const MessageLog& log, const std::string& text) {
    const auto all = texts_of(log);
    return std::ranges::find(all, text) != all.end();
}
}  // namespace

TEST_CASE("message log: a turn is recorded only where it is asked for; Classic keeps none", "[app][log]") {
    // The program has something to tell after the turn, so that there is a line for whoever wants one (#1190).
    const auto play = [](Game& g) {
        const std::string error = app::end_turn(g.session);
        INFO(error);
        REQUIRE(error.empty());
        g.session.pending_reports.emplace_back("a report of this turn");
        app::record_turn_events(g.session);
    };
    Game on;
    setup(on, "openmoo2-log-on");
    play(on);
    CHECK(has_text(on.session.log, "a report of this turn"));
    CHECK(on.session.log.size() <= kLogLimitMax);
    Game classic;
    setup(classic, "openmoo2-log-classic", true);
    play(classic);
    CHECK(classic.session.log.empty());
    // The bytes of the game are the same with and without the log.
    Game off;
    setup(off, "openmoo2-log-off");
    off.session.comforts.message_log = false;
    play(off);
    CHECK(game_bytes(on) == game_bytes(off));
    CHECK(game_bytes(on) == game_bytes(classic));
    CHECK(off.session.log.empty());
}

TEST_CASE("message log: the opened window lists no more than the number chosen (needs MOO2_LBX_DIR) (#2231)",
          "[app][log][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Game g;
    setup(g, "openmoo2-log-window", false, dir);
    for (int i = 0; i < 120; ++i) {
        g.session.log.add({EventKind::spy, i, EventPlace::none, 0, "news"});
    }
    g.session.comforts.log_keep = 100;
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(g.stack->top());
    REQUIRE(map != nullptr);
    const ui::Transition opened = app::open_message_log(g.session, *map);
    const auto* window = dynamic_cast<const ui::MessageLogScreen*>(opened.next.get());
    REQUIRE(window != nullptr);
    CHECK(window->shown().size() == 100);
}

TEST_CASE("message log: every human of a hot seat has a log of his own, saved per empire", "[app][log][hotseat]") {
    Game g;
    setup(g, "openmoo2-log-many");
    g.session.game_mode = save::SidecarMode::modern;
    auto save = std::make_shared<save::SaveFile>(*g.session.save);
    save->players[1].raw[0x24] = 0;
    save->players[1].raw[0x28] = 100;
    save::set_game_mode(*save, save::GameMode::hotseat);
    g.session.save = save;
    REQUIRE(app::human_empires(g.session) == 2);
    // The turn's end collects nothing for anybody: it is for all humans.
    app::record_turn_events(g.session);
    CHECK(g.session.log.empty());

    REQUIRE(app::take_seat(g.session, 0, g.options.load));
    g.session.log.add({EventKind::spy, 4, EventPlace::none, 0, "first human's secret"});
    REQUIRE(app::take_seat(g.session, 1, g.options.load));
    CHECK_FALSE(has_text(g.session.log, "first human's secret"));  // nothing of the human before is in the session
    g.session.log.add({EventKind::spy, 4, EventPlace::none, 0, "second human's secret"});
    // The window is made from the session's log (his own): it refuses nobody now, and holds only his messages. (The
    // synthetic data has no pictures for the window itself, so the list it is given is checked.)
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(g.stack->top());
    REQUIRE(map != nullptr);
    (void)app::open_message_log(g.session, *map);
    CHECK(g.session.run.note_english.empty());
    const auto shown = g.session.log.newest_first(kAllEventKinds);
    REQUIRE(shown.size() == 1);
    CHECK(shown[0].text == "second human's secret");

    // The save holds both, each after the marker of its empire; loaded again each human gets his own.
    const fs::path path = fs::path(g.options.load).parent_path() / "HOT.omsave";
    REQUIRE(app::write_game_save(g.session, *g.session.save, path).empty());
    auto loaded = save::load_save_with_sidecar(path);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->sidecar.has_value());
    const auto& lines = loaded->sidecar->message_log;
    CHECK(std::ranges::count(lines, "@0") == 1);
    CHECK(std::ranges::count(lines, "@1") == 1);
    Game back;
    setup(back, "openmoo2-log-many-back");
    back.session.sidecar = loaded->sidecar;
    back.session.save = std::make_shared<save::SaveFile>(loaded->save);
    app::restore_seat_logs(back.session);
    REQUIRE(back.session.seats != nullptr);
    CHECK(has_text(back.session.seats->views[0].log, "first human's secret"));
    CHECK_FALSE(has_text(back.session.seats->views[0].log, "second human's secret"));
    CHECK(has_text(back.session.seats->views[1].log, "second human's secret"));
    CHECK_FALSE(has_text(back.session.seats->views[1].log, "first human's secret"));
    // A save of the original's format has no log at all, from either human.
    auto bytes = save::serialize_save(*g.session.save, "x.gam");
    REQUIRE(bytes.has_value());
    const std::string raw(bytes->begin(), bytes->end());
    CHECK(raw.find("secret") == std::string::npos);
    // The log of a save with one log (before this change) goes to the human of the game.
    back.session.sidecar->message_log = {"4 spy none 0 an old line"};
    back.session.viewer = 0;
    app::restore_seat_logs(back.session);
    CHECK(has_text(back.session.seats->views[0].log, "an old line"));
    CHECK_FALSE(has_text(back.session.seats->views[1].log, "an old line"));
    // Empire 12 has a log of its own, not that of empire 1 or 2; a marker that names nobody hides its lines (#565).
    back.session.sidecar->message_log = {"@1",  "4 spy none 0 of one", "@12", "4 spy none 0 of twelve",
                                         "@13", "4 spy none 0 lost",   "@1x", "4 spy none 0 lost"};
    app::restore_seat_logs(back.session);
    const auto& views = back.session.seats->views;
    for (std::size_t e = 0; e < views.size(); ++e) {
        INFO("empire " << e);
        CHECK(has_text(views[e].log, "of twelve") == (e == 12));
        CHECK(has_text(views[e].log, "of one") == (e == 1));
        CHECK_FALSE(has_text(views[e].log, "lost"));
    }
}

TEST_CASE("message log: a Remake game saves its log and loads it again, an original save starts empty", "[app][log]") {
    Game g;
    setup(g, "openmoo2-log-save");
    g.session.game_mode = save::SidecarMode::modern;
    g.session.log.add({EventKind::spy, 3, EventPlace::none, 0, "A spy reports."});
    g.session.log.add({EventKind::fleet, 4, EventPlace::star, 2, "Ships arrive."});
    const fs::path path = fs::path(g.options.load).parent_path() / "LOG.omsave";
    REQUIRE(app::write_game_save(g.session, *g.session.save, path).empty());
    auto loaded = save::load_save_with_sidecar(path);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->sidecar.has_value());
    CHECK(MessageLog::from_lines(loaded->sidecar->message_log, 500) == g.session.log);

    Game fresh;
    setup(fresh, "openmoo2-log-fresh");
    CHECK(fresh.session.log.empty());  // a game from an original save
}

TEST_CASE("message log: a place the player does not know is no place, now and at the click", "[app][log]") {
    Game g;
    setup(g, "openmoo2-log-places");
    sim::GalaxyView view;
    view.stars.resize(3);
    view.stars[0].explored = true;                   // visited
    view.stars[1].name_tone = sim::NameTone::plain;  // its name shows (lore officer, all-seeing empire)
    // star 2: unexplored, name hidden
    const auto star = [](int n) { return TurnEvent{EventKind::event, 5, EventPlace::star, n, "News."}; };
    CHECK(app::event_place_known(g.session, view, star(0)));
    CHECK(app::event_place_known(g.session, view, star(1)));
    CHECK_FALSE(app::event_place_known(g.session, view, star(2)));
    CHECK_FALSE(app::event_place_known(g.session, view, star(3)));  // not in the view at all
    // A colony of another empire (or a free slot) is no place of the player.
    REQUIRE_FALSE(g.session.save->colonies.empty());
    auto save = std::make_shared<save::SaveFile>(*g.session.save);
    save->colonies[0].owner = static_cast<std::uint8_t>(g.session.viewer);
    save->colonies[1].owner = static_cast<std::uint8_t>(g.session.viewer + 1);
    g.session.save = save;
    CHECK(app::event_place_known(g.session, view, {EventKind::colony, 5, EventPlace::colony, 0, "x"}));
    CHECK_FALSE(app::event_place_known(g.session, view, {EventKind::event, 5, EventPlace::colony, 1, "x"}));
    // An empire is a place only when the race screen lists it: met, gone, or any for a viewer who sees all (#462).
    const auto viewer = g.session.viewer;
    const std::size_t other = viewer + 1U;
    const auto empire = [&] {
        return app::event_place_known(g.session, view,
                                      {EventKind::event, 5, EventPlace::empire, static_cast<int>(other), "x"});
    };
    const auto set = [&](std::size_t player, std::size_t offset, std::uint8_t value) {
        auto next = std::make_shared<save::SaveFile>(*g.session.save);
        next->players[player].raw[offset] = value;
        g.session.save = std::move(next);
    };
    set(viewer, save::kPlayerContactOffset + other, 0);
    set(viewer, save::kPlayerGalacticLoreOffset, 0);
    set(viewer, save::kPlayerAllSeeingOffset, 0);
    set(other, save::kPlayerEliminatedOffset, 0);
    CHECK_FALSE(empire());
    set(viewer, save::kPlayerAllSeeingOffset, 1);  // the race pick sees all, as the lore officer does (#1435)
    CHECK(empire());
    set(viewer, save::kPlayerAllSeeingOffset, 0);
    set(viewer, save::kPlayerContactOffset + other, 1);
    CHECK(empire());
    set(viewer, save::kPlayerContactOffset + other, 0);
    set(viewer, save::kPlayerGalacticLoreOffset, 1);
    CHECK(empire());
    set(viewer, save::kPlayerGalacticLoreOffset, 0);
    set(other, save::kPlayerEliminatedOffset, 1);
    CHECK(empire());
    // A stored place the player does not know is refused as well (the window checks again at the click).
    const auto live = app::session_galaxy_view(g.session);
    REQUIRE(live.has_value());
    CHECK_FALSE(app::event_place_known(g.session, *live, star(9999)));
}

TEST_CASE("message log: the empires 8 to 12 are places as soon as the player has met them (#930)", "[app][log]") {
    Game g;
    setup(g, "openmoo2-log-many-empires");
    auto wide = save::widen_save(*g.session.save, "wide");
    REQUIRE(wide.has_value());
    REQUIRE(wide->players.size() == 13);
    auto& me = wide->players[g.session.viewer].raw;
    for (std::size_t e = 0; e < 13; ++e) {
        sim::set_empire_u8(me, save::kPlayerContactOffset, e, e == 9 ? 1 : 0);
        wide->players[e].raw[save::kPlayerEliminatedOffset] = 0;
    }
    me[save::kPlayerGalacticLoreOffset] = 0;
    me[save::kPlayerAllSeeingOffset] = 0;
    for (std::size_t k = 0; k < 5; ++k) {  // what lies behind the first eight entries: new contacts and their counters
        me[save::kPlayerContactOffset + 8 + k] = k == 1 ? 0 : 1;
    }
    g.session.save = std::make_shared<save::SaveFile>(std::move(*wide));
    const sim::GalaxyView view;
    for (int e = 0; e < 14; ++e) {
        INFO("empire " << e);
        CHECK(app::event_place_known(g.session, view, {EventKind::event, 5, EventPlace::empire, e, "x"}) == (e == 9));
    }
}

TEST_CASE("run turns: the note names a question first, else the first text, else the turn summary", "[app][run]") {
    const ComfortFeatures on{};
    const std::vector<app::PendingStop> mixed{{app::StopCause::summary, ""},
                                              {app::StopCause::arrival, "Ships arrived."},
                                              {app::StopCause::question, "A field has to be chosen."}};
    REQUIRE(app::main_stop(mixed, on) != nullptr);
    CHECK(app::main_stop(mixed, on)->text == "A field has to be chosen.");  // the question wins
    const std::vector<app::PendingStop> no_question{{app::StopCause::summary, ""},
                                                    {app::StopCause::arrival, "Ships arrived."}};
    CHECK(app::main_stop(no_question, on)->text == "Ships arrived.");  // the summary has no text
    const std::vector<app::PendingStop> only_summary{{app::StopCause::summary, ""}};
    CHECK(app::main_stop(only_summary, on)->cause == app::StopCause::summary);
    ComfortFeatures off = on;
    off.stop_summary = false;
    CHECK(app::main_stop(only_summary, off) == nullptr);
    CHECK(app::main_stop({}, on) == nullptr);
}

TEST_CASE("run turns: every key and click stops a run in every phase and goes no further", "[app][run]") {
    Game g;
    setup(g, "openmoo2-run-input");
    const auto key = [](ui::Key k, char c = 0) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = k;
        e.character = c;
        return e;
    };
    const auto click = [] {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_down;
        e.button = ui::MouseButton::left;
        e.pos = {320, 200};
        return e;
    };
    // Phase 1: the box must stop the run before the program handles F10.
    REQUIRE(g.comforts->key(shift_t()));
    for (int n = 0; n < 20 && g.stack->top()->name() != "run-turns"; ++n) {
        g.stack->tick();
        g.comforts->tick();
    }
    REQUIRE(g.stack->top()->name() == "run-turns");
    auto f10 = key(ui::Key::function);
    f10.number = 10;
    REQUIRE(g.comforts->interrupt_run(f10));
    CHECK_FALSE(g.session.run.active);
    CHECK(g.stack->top()->name() == "galaxy-map");
    settle(g);
    // Phases 2 to 4 (between two turns, a turn that was computed, a window that just closed): the bare map is on top
    // while the run is on. Every key and every press is swallowed and stops the run; the map does nothing.
    const std::vector<ui::InputEvent> inputs{f10,
                                             key(ui::Key::escape),
                                             key(ui::Key::character, 'g'),
                                             key(ui::Key::character, 't'),
                                             key(ui::Key::character, 'c'),
                                             click()};
    for (const ui::InputEvent& input : inputs) {
        g.session.run.active = true;
        g.session.run.done = 2;
        const auto stardate = g.session.save->header.stardate_x10;
        ui::GalaxyMapScreen* map = dynamic_cast<ui::GalaxyMapScreen*>(g.stack->top());
        REQUIRE(map != nullptr);
        const bool taken =
            input.type == ui::InputEvent::Type::mouse_down ? g.comforts->mouse(input) : g.comforts->key(input);
        CHECK(taken);
        CHECK_FALSE(g.session.run.active);
        CHECK(g.session.run.done == 2);  // no turn was played behind the run's back
        CHECK(g.session.save->header.stardate_x10 == stardate);
        CHECK(g.stack->top() == map);  // no window opened
    }
    // The map of the next turn has asked for the box already: it does not come any more, and the next key is the map's.
    auto* const asked = dynamic_cast<ui::GalaxyMapScreen*>(g.stack->top());
    REQUIRE(asked != nullptr);
    g.session.run.active = true;
    app::arm_run_turns(g.session, *asked);
    REQUIRE(asked->has_start_prompt());
    REQUIRE(g.comforts->interrupt_run(f10));
    for (int n = 0; n < 20; ++n) {
        g.stack->tick();
        g.comforts->tick();
        REQUIRE(g.stack->top()->name() == "galaxy-map");
    }
    CHECK_FALSE(asked->has_start_prompt());
    // The turn worker may still be on top while the player sees the last picture of the run.
    struct Working final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "turn-battles"; }
        [[nodiscard]] bool only_works() const override { return true; }
        ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
        void draw(ui::Surface&) override {}
    };
    g.stack->push(std::make_unique<Working>());
    g.session.run.active = true;
    CHECK(g.comforts->interrupt_run(f10));
    CHECK_FALSE(g.session.run.active);
    CHECK(g.stack->top()->name() == "turn-battles");
    g.session.run.active = true;
    CHECK(g.comforts->mouse(click()));
    CHECK_FALSE(g.session.run.active);
    // Without a run the same keys are not taken by it.
    CHECK_FALSE(g.comforts->interrupt_run(f10));
}

// The text of a stop or a message may name a star or a leader: the log gets the kind and the length only (#517).
TEST_CASE("run turns: the log of a run that stops holds no names", "[app][run][log]") {
    Game g;
    setup(g, "openmoo2-run-no-names");
    g.session.comforts = ComfortFeatures{};
    g.session.comforts.run_turns = true;  // off at first (S132)
    g.session.run.active = true;
    g.session.run.limit = 10;
    g.session.run.done = 2;
    g.session.run.pending = {{app::StopCause::arrival, "A ship at Zyxstar waits for your order"}};
    CHECK(app::run_after_turn(g.session, true) == false);
    CHECK(g.session.run.note_english.find("Zyxstar") != std::string::npos);  // the player still reads it
    g.comforts->tick();                                                      // shows it as a message
    // An order with a name the player typed.
    const sim::Command naming{.player = 0, .order = sim::NameStar{.star = 0, .name = "Zyxstar"}};
    CHECK(sim::command_log_text(naming).find("Zyxstar") == std::string::npos);
    (void)app::issue_command(g.session, naming);
    int stops = 0;
    int shown = 0;
    for (const std::string& line : log::recent_lines()) {
        CHECK(line.find("Zyxstar") == std::string::npos);
        stops += line.find("run of turns ends after 2 turns: an arrival") != std::string::npos ? 1 : 0;
        shown += line.find("message shown: why the run of turns ended") != std::string::npos ? 1 : 0;
    }
    CHECK(stops == 1);
    CHECK(shown == 1);
}

TEST_CASE("run turns: the note of a stopped run waits until the map is in front", "[app][run]") {
    Game g;
    setup(g, "openmoo2-run-note");
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(g.stack->top());
    REQUIRE(map != nullptr);
    g.session.run.active = true;
    app::stop_run(g.session, "the council", "Run stopped at the council.", "Durchlauf beim Rat angehalten.");
    // A window of the turn still to come: the note waits.
    map->set_start_prompt([](ui::GalaxyMapScreen&) { return ui::Transition::stay(); });
    g.comforts->tick();
    CHECK_FALSE(g.session.run.note_english.empty());
    g.stack->tick();  // the window has come and gone
    g.comforts->tick();
    CHECK(g.session.run.note_english.empty());  // told on the bare map
}

TEST_CASE("run turns: while Shift is held the button for the turn shows RUN and a click runs (#1053, S132)",
          "[app][run_turns][classic]") {
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.pos = {ui::kTurnButton.x + 10, ui::kTurnButton.y + 10};
    const auto picture = [](Game& g) {
        ui::Surface surface;
        g.stack->draw(surface);
        const auto all = surface.pixels().pixels();
        return std::vector<std::uint8_t>(all.begin(), all.end());
    };
    const auto map_of = [](Game& g) { return dynamic_cast<ui::GalaxyMapScreen*>(g.stack->top()); };
    {
        Game g;
        setup(g, "openmoo2-run-button");
        REQUIRE(map_of(g) != nullptr);
        g.comforts->look(false, false);
        const auto at_rest = picture(g);
        CHECK_FALSE(map_of(g)->shows_run());
        g.comforts->look(true, false);
        CHECK(map_of(g)->shows_run());
        CHECK_FALSE(picture(g) == at_rest);
        g.comforts->look(true, true);  // the guide of a campaign holds the input
        CHECK_FALSE(map_of(g)->shows_run());
        g.comforts->look(false, false);
        CHECK(picture(g) == at_rest);
        // The click does what the key does.
        g.comforts->look(true, false);
        g.stack->handle(click);
        click.type = ui::InputEvent::Type::mouse_up;
        g.stack->handle(click);
        CHECK(g.session.run.active);
    }
    // Switched off, and in Classic: Shift changes nothing.
    for (const bool classic : {false, true}) {
        Game g;
        setup(g, classic ? "openmoo2-run-button-classic" : "openmoo2-run-button-off", classic);
        g.settings.comforts.run_turns = g.session.comforts.run_turns = false;
        g.comforts->look(false, false);
        const auto at_rest = picture(g);
        g.comforts->look(true, false);
        CHECK_FALSE(map_of(g)->shows_run());
        CHECK(picture(g) == at_rest);
    }
}

TEST_CASE("build lists: what a save holds of lost colonies and ships is forgotten at loading (#2083)",
          "[app][build-lists]") {
    Game g;
    setup(g, "openmoo2-lost-load");
    g.session.game_mode = save::SidecarMode::modern;
    const auto viewer = static_cast<std::uint8_t>(g.session.viewer);
    g.session.build_waits = {{.empire = viewer, .colony = 5, .items = {kListHousing}}};  // no colony there
    g.session.scouts = {{.empire = 1, .ship = 3, .name = 1}};                            // no ship of empire 1
    const fs::path path = fs::path(g.options.load).parent_path() / "LOST.omsave";
    REQUIRE(app::write_game_save(g.session, *g.session.save, path).empty());
    auto written = save::load_save_with_sidecar(path);
    REQUIRE(written.has_value());
    REQUIRE(written->sidecar.has_value());
    REQUIRE(written->sidecar->build_waits.size() == 1);
    REQUIRE(written->sidecar->scouts.size() == 1);
    app::Options options = g.options;
    options.load = path.string();
    app::Session back;
    back.rules = g.session.rules;
    back.comforts = ComfortFeatures::none();  // switched off, too
    REQUIRE(app::open_galaxy_map(options, back));
    CHECK(back.build_waits.empty());
    CHECK(back.scouts.empty());
}

TEST_CASE("build lists: a turn forgets what another human has lost, before he sits down (#2083)",
          "[app][build-lists][hotseat]") {
    Game g;
    setup(g, "openmoo2-lost-turn");
    g.session.game_mode = save::SidecarMode::modern;
    auto save = std::make_shared<save::SaveFile>(*g.session.save);
    save->players[1].raw[0x24] = 0;
    save->players[1].raw[0x28] = 100;
    save::set_game_mode(*save, save::GameMode::hotseat);
    g.session.save = save;
    REQUIRE(app::take_seat(g.session, 0, g.options.load));
    g.session.build_waits = {{.empire = 1, .colony = 5, .items = {kListHousing}}};
    g.session.scouts = {{.empire = 1, .ship = 3, .name = 1}};
    const std::string error = app::end_turn(g.session);
    INFO(error);
    REQUIRE(error.empty());
    CHECK(g.session.build_waits.empty());
    CHECK(g.session.scouts.empty());
}
