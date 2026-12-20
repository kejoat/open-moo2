// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Running turns (#294) and the message log of a game (#293) in the program: a run of turns gives the save of the same
// number of single turns, every stop reason stops, the log is only filled where asked for, Classic keeps nothing.
// Synthetic data; the comparison with the windows of real turns is tests/app/turn_events_data_test.cpp.
#include "openmoo2/app/run_turns.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "../save/synthetic_save.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

struct Game {
    app::Options options;
    app::Session session;
    ComfortSettings settings{};
    std::unique_ptr<ui::ScreenStack> stack = std::make_unique<ui::ScreenStack>();
    std::unique_ptr<app::Comforts> comforts;
};

void setup(Game& g, const std::string& name, bool classic = false) {
    const auto data = test::make_galaxy_data(name + "-data");
    auto parsed = save::parse_save(test::synthetic_galaxy_save_bytes(), "s.gam");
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
    g.options.data_dir = data.string();
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    g.session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    g.session.game_mode = save::SidecarMode::classic;  // an original save plays on in Classic (#203)
    g.session.comforts = classic ? ComfortFeatures::none() : ComfortFeatures{};
    g.settings.comforts = g.session.comforts;
    auto map = app::open_galaxy_map(g.options, g.session);
    REQUIRE(map);
    g.stack->push(std::move(*map));
    g.comforts = std::make_unique<app::Comforts>(g.options, g.session, *g.stack, g.settings);
}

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

void single_turn(Game& g) {
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {580, 450};
    g.stack->handle(click);
    settle(g);
}

std::vector<std::uint8_t> game_bytes(const Game& g) {
    auto bytes = save::serialize_save(*g.session.save, "x.gam");
    REQUIRE(bytes.has_value());
    return std::move(*bytes);
}

}  // namespace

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

TEST_CASE("run turns: the limit ends a run and says so", "[app][run]") {
    Game g;
    setup(g, "openmoo2-run-limit");
    g.session.comforts.run_limit = 3;
    g.settings.comforts = g.session.comforts;
    REQUIRE(g.comforts->key(shift_t()));
    settle(g);
    CHECK_FALSE(g.session.run.active);
    CHECK(g.session.run.done <= 3);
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

    Game off;
    setup(off, "openmoo2-run-off");
    off.session.comforts.run_turns = false;
    off.settings.comforts = off.session.comforts;
    CHECK_FALSE(off.session.run.active);
}

TEST_CASE("message log: a turn is recorded only where it is asked for; Classic keeps none", "[app][log]") {
    Game on;
    setup(on, "openmoo2-log-on");
    const std::string error = app::end_turn(on.session);
    INFO(error);
    REQUIRE(error.empty());
    const std::size_t kept = on.session.log.size();
    CHECK(kept <= kLogLimitMax);
    Game classic;
    setup(classic, "openmoo2-log-classic", true);
    REQUIRE(app::end_turn(classic.session).empty());
    CHECK(classic.session.log.empty());
    // The bytes of the game are the same with and without the log.
    Game off;
    setup(off, "openmoo2-log-off");
    off.session.comforts.message_log = false;
    REQUIRE(app::end_turn(off.session).empty());
    CHECK(game_bytes(on) == game_bytes(off));
    CHECK(game_bytes(on) == game_bytes(classic));
    CHECK(off.session.log.empty());
}

TEST_CASE("message log: with more than one human nothing is kept and M opens no window", "[app][log][hotseat]") {
    Game many;
    setup(many, "openmoo2-log-many");
    auto save = std::make_shared<save::SaveFile>(*many.session.save);
    save->players[1].raw[0x24] = 0;
    save->players[1].raw[0x28] = 100;
    many.session.save = save;
    REQUIRE(app::human_empires(many.session) == 2);
    app::record_turn_events(many.session);
    CHECK(many.session.log.empty());
    many.session.log.add({EventKind::spy, 4, EventPlace::none, 0, "a secret of the first human"});
    ui::InputEvent m;
    m.key = ui::Key::character;
    m.character = 'm';
    CHECK(many.comforts->key(m));
    CHECK(many.stack->top()->name() == "galaxy-map");
    CHECK_FALSE(many.session.run.note_english.empty());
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
    // A stored place the player does not know is refused as well (the window checks again at the click).
    const auto live = app::session_galaxy_view(g.session);
    REQUIRE(live.has_value());
    CHECK_FALSE(app::event_place_known(g.session, *live, star(9999)));
}
