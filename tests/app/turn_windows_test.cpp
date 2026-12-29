// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// When the map asks for the windows after a turn (docs/re/turn-reports.md section 1): after a turn and after loading,
// also when only one of them waits. Synthetic save; what each window shows: turn_windows_data_test.cpp.
#include "../../src/app/src/turn_windows.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "../../src/app/src/battle_questions.hpp"
#include "../new_game_input.hpp"
#include "../save/synthetic_save.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

using namespace openmoo2;

namespace {

constexpr std::size_t kTargetField = 0x321, kOffer = 0x5A1, kBreakthrough = 0x30, kMessageToMe = 0x657;

// The session gets a quiet game in the middle of a campaign, changed by `what`; the turn's own rule decides about the
// reports bit.
void quiet_game(app::Session& session, app::Options& options, const std::function<void(sim::TurnState&)>& what) {
    auto map = app::open_galaxy_map(options, session);
    REQUIRE(map);
    save::SaveFile quiet = *session.save;
    quiet.header.stardate_x10 = 35014;
    // The synthetic bytes are random: no colony may keep a random owner (the turn code indexes tables by it).
    for (save::Colony& c : quiet.colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    quiet.header.colony_slot_high_water = 10;
    quiet.header.raw[save::kDifficultyOffset] = 2;
    auto state = save::to_turn_state(quiet, "quiet");
    INFO((state ? std::string{} : state.error().message));
    REQUIRE(state);
    const int me = session.viewer;
    for (int c = 0; c < sim::kColonySlotCount; ++c) {
        state->colonies.w8(c, 0, 0xFF);
    }
    for (int s = 0; s < sim::kStarSlotCount; ++s) {
        state->stars.w8(s, 0x28, 0);
        state->stars.w8(s, 0x34, 0);
    }
    for (int p = 0; p < sim::kPlayerSlotCount; ++p) {
        state->players.w8(p, kOffer, 0xFF);
        state->players.w8(p, static_cast<int>(kMessageToMe) + me, 0);
    }
    state->players.w8(me, 0x28, 100);
    state->players.w8(me, 0x24, 0);
    state->players.w8(me, kBreakthrough, 0);
    state->players.w8(me, kTargetField, 29);
    state->players.w8(me, 0xC4, 3);  // field 0 is known in every real game
    state->players.w8(me, 0x155, 0);
    state->players.w8(me, 0x8BA, 0);
    state->players.w16(me, 0xE60, 0);
    what(*state);
    state->reports_done = 0;
    sim::update_reports_done(*state);
    REQUIRE_FALSE(save::apply_turn_state(quiet, *state));
    session.save = std::make_shared<const save::SaveFile>(std::move(quiet));
}

// Whether the map of such a game asks for a window.
bool asks(app::Session& session, app::Options& options, bool loaded, const std::function<void(sim::TurnState&)>& what) {
    quiet_game(session, options, what);
    auto fresh = app::build_galaxy_map(session, "quiet");
    REQUIRE(fresh);
    if (loaded) {
        app::arm_loaded_reports(session, **fresh);
    } else {
        app::arm_research_prompt(session, **fresh);
    }
    return dynamic_cast<const ui::GalaxyMapScreen&>(**fresh).has_start_prompt();
}

}  // namespace

TEST_CASE("app: a window that waits alone is asked for after a turn and after loading", "[app][reports]") {
    app::Options options;
    const auto data = test::make_galaxy_data("openmoo2-turn-windows");
    const auto file = data / "SAVE1.GAM";
    test::write_galaxy_file(file, test::loadable_galaxy_save_bytes());
    options.load = file.string();
    options.data_dir = data.string();
    app::Session session;
    auto rules = content::load_game_rules(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    session.rules = std::make_shared<const content::GameRules>(std::move(*rules));
    for (const bool loaded : {false, true}) {
        INFO((loaded ? "after loading" : "after a turn"));
        const auto waits = [&](const std::function<void(sim::TurnState&)>& what) {
            return asks(session, options, loaded, what);
        };
        CHECK_FALSE(waits([](sim::TurnState&) {}));
        CHECK(waits([&](sim::TurnState& t) { t.players.w8(session.viewer, kOffer, 6); }));
        CHECK(waits([&](sim::TurnState& t) { t.players.w8(session.viewer, kBreakthrough, 1); }));
        CHECK(waits([&](sim::TurnState& t) { t.players.w8(session.viewer, kTargetField, 0); }));
        CHECK(waits([&](sim::TurnState& t) { t.stars.w8(0, 0x34, std::int64_t{1} << session.viewer); }));
        CHECK(waits([&](sim::TurnState& t) { t.stars.w8(0, 0x28, 60 + session.viewer); }));
        CHECK(waits([&](sim::TurnState& t) {
            const int other = session.viewer == 0 ? 1 : 0;
            t.players.w8(other, 0x24, 0);
            t.players.w8(other, kMessageToMe + session.viewer, 1);
        }));
        CHECK(waits([&](sim::TurnState& t) {
            t.colonies.w8(0, 0, session.viewer);
            t.colonies.w8(0, 6, 0);
            t.colonies.w16(0, 0x115, 0xFFFF);
        }));
    }
}

TEST_CASE("app: the map counts the new ships when the player is through the windows of the turn (#968)",
          "[app][reports]") {
    app::Options options;
    const auto data = test::make_galaxy_data("openmoo2-new-ships");
    const auto file = data / "SAVE1.GAM";
    test::write_galaxy_file(file, test::loadable_galaxy_save_bytes());
    options.load = file.string();
    options.data_dir = data.string();
    app::Session session;
    auto rules = content::load_game_rules(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    session.rules = std::make_shared<const content::GameRules>(std::move(*rules));
    REQUIRE(app::open_galaxy_map(options, session));
    session.viewer = 0;
    constexpr int kUsed = 0x3C, kHull = 0x10, kKind = 0x11, kOwner = 0x63, kMode = 0x64, kNew = 0x80;
    int hull = -1;
    // The first turn of a new game, after which the colony without orders waits. `fresh`: a warship was completed in
    // it.
    const auto used_after = [&](bool fresh) {
        auto game = save::build_new_game_save(test::make_input(3, 0, 1, 1207), "new");
        REQUIRE(game.has_value());
        auto state = save::to_turn_state(*game, "new");
        REQUIRE(state.has_value());
        hull = -1;
        for (int s = 0; s < state->num_ships; ++s) {
            if (state->ships.u8(s, kOwner) != 0) {
                continue;
            }
            if (state->ships.u8(s, kKind) != 0) {  // no colony ship: no star asks whether to settle
                state->ships.w8(s, kMode, 5);
                state->ships.w16(s, kMode + 1, 0xFFFF);
            } else if (hull < 0) {
                hull = state->ships.u8(s, kHull);
                state->ships.w8(s, kNew, fresh ? 1 : 0);
            }
        }
        REQUIRE(hull >= 0);
        REQUIRE_FALSE(save::apply_turn_state(*game, *state, "new"));
        session.save = std::make_shared<const save::SaveFile>(std::move(*game));
        const std::string error = app::end_turn(session);
        INFO(error);
        REQUIRE(error.empty());
        REQUIRE(app::turn_windows_wait(session));
        const auto after = save::to_turn_state(*session.save, "after");
        REQUIRE(after.has_value());
        return after->players.i16(0, kUsed);
    };
    const int used = used_after(false);
    CHECK(session.new_ships_unread.command_used == 0);
    CHECK(used_after(true) == used);  // the rules count the new ship at the end of the turn ...
    CHECK(session.new_ships_unread.command_used == hull + 1);  // ... and the map leaves it out under the windows
    app::finish_turn_windows(session);
    CHECK(session.new_ships_unread.command_used == 0);
}

TEST_CASE("app: a new ship that goes on to another star stands in orbit until the last window is closed (#1082)",
          "[app][reports]") {
    app::Options options;
    const auto data = test::make_galaxy_data("openmoo2-new-ships-leave");
    const auto file = data / "SAVE1.GAM";
    test::write_galaxy_file(file, test::loadable_galaxy_save_bytes());
    options.load = file.string();
    options.data_dir = data.string();
    app::Session session;
    auto rules = content::load_game_rules(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    session.rules = std::make_shared<const content::GameRules>(std::move(*rules));
    REQUIRE(app::open_galaxy_map(options, session));
    constexpr int kKind = 0x11, kOwner = 0x63, kMode = 0x64, kTrip = 0x65, kNew = 0x80, kRelocation = 0x54;
    session.viewer = 0;
    int ship = -1, home = -1;
    // The first turn of a new game in which a warship was completed whose star sends its new ships to star `to`.
    const auto play = [&](int to) {
        auto game = save::build_new_game_save(test::make_input(3, 0, 1, 1207), "new");
        REQUIRE(game.has_value());
        auto state = save::to_turn_state(*game, "new");
        REQUIRE(state.has_value());
        ship = -1;
        for (int s = 0; s < state->num_ships; ++s) {
            if (state->ships.u8(s, kOwner) != 0) {
                continue;
            }
            if (state->ships.u8(s, kKind) != 0) {  // no colony ship: no star asks whether to settle
                state->ships.w8(s, kMode, 5);
                state->ships.w16(s, kTrip, 0xFFFF);
            } else if (ship < 0) {
                ship = s;
                home = state->ships.u16(s, kTrip);
                state->ships.w8(s, kNew, 1);
            }
        }
        REQUIRE(ship >= 0);
        if (to >= state->num_stars) {
            return false;
        }
        state->stars.w16_of(home, kRelocation, 0, to);
        REQUIRE_FALSE(save::apply_turn_state(*game, *state, "new"));
        session.save = std::make_shared<const save::SaveFile>(std::move(*game));
        const std::string error = app::end_turn(session);
        INFO(error);
        REQUIRE(error.empty());
        return true;
    };
    int to = 0;
    while (play(to) && (to == home || session.save->ships[static_cast<std::size_t>(ship)].mode != 2)) {
        ++to;
    }
    const auto slot = static_cast<std::size_t>(ship);
    REQUIRE(session.save->ships[slot].mode == 2);  // the rules have sent it
    REQUIRE(app::turn_windows_wait(session));
    REQUIRE(session.new_ships_unread.leaving.size() == 1);
    // Where the viewer's map has the ship: its star while in orbit, more than 999 once it is ordered to leave.
    const auto shown = [&] {
        const auto state = app::map_game_state(session, *session.save, "map");
        REQUIRE(state.has_value());
        const auto before = std::count_if(session.save->ships.begin(), session.save->ships.begin() + ship,
                                          [](const save::Ship& s) { return s.mode <= 2; });
        return static_cast<int>(state->ships[static_cast<std::size_t>(before)].star_or_trip);
    };
    const auto kept = session.save;
    const auto revision = session.revision;
    CHECK(shown() == home);
    // A fleet clicked while the map shows this is found again in the real game, whatever its number is there.
    const auto map_now = [&] {
        const auto state = app::map_game_state(session, *session.save, "map");
        REQUIRE(state.has_value());
        return sim::galaxy_view(*state, 0, {});
    };
    {
        const sim::GalaxyView held = map_now();
        const auto leaving = session.new_ships_unread.leaving;
        std::vector<std::optional<std::uint16_t>> ships;
        for (const sim::FleetSight& fleet : held.fleets) {
            ships.push_back(app::ship_of_shown_fleet(session, fleet));
        }
        session.new_ships_unread.leaving.clear();
        const sim::GalaxyView real = map_now();
        session.new_ships_unread.leaving = leaving;
        for (std::size_t icon = 0; icon < held.fleets.size(); ++icon) {
            INFO("icon " << icon);
            REQUIRE(ships[icon].has_value());
            const auto now = save::fleet_of_slot(*session.save, real, *ships[icon]);
            REQUIRE(now.has_value());
            CHECK(real.fleets[*now].owner == held.fleets[icon].owner);
            CHECK(real.fleets[*now].x == held.fleets[icon].x);
            CHECK(real.fleets[*now].y == held.fleets[icon].y);
        }
        // Of a fleet with a ship that stays, that one: the panel opens for what is still in orbit there.
        sim::FleetSight mixed;
        for (std::uint16_t member = 0; member < 2; ++member) {
            mixed.members.push_back(member);
        }
        std::vector<std::uint16_t> slots;
        for (std::size_t s = 0; slots.size() < 2 && s < session.save->ships.size(); ++s) {
            if (session.save->ships[s].mode <= 2) {
                slots.push_back(static_cast<std::uint16_t>(s));
            }
        }
        REQUIRE(slots.size() == 2);
        session.new_ships_unread.leaving = {{.ship = slots[0]}};
        CHECK(app::ship_of_shown_fleet(session, mixed) == std::optional{slots[1]});
        session.new_ships_unread.leaving = {{.ship = slots[0]}, {.ship = slots[1]}};
        CHECK(app::ship_of_shown_fleet(session, mixed) == std::optional{slots[0]});
        session.new_ships_unread.leaving = leaving;
    }
    // Another order than the one of the turn is shown at once.
    session.new_ships_unread.leaving[0].order = 0;
    CHECK(shown() == 1000 + to);
    session.new_ships_unread.leaving[0].order = static_cast<std::uint16_t>(1000 + to);
    app::show_ships_leaving(session);
    CHECK(session.save == kept);  // only the picture was another one
    CHECK(shown() == 1000 + to);
    CHECK(session.revision != revision);  // the map looks again
}

TEST_CASE("app: behind the windows of a turn Classic shows owners and foreign fleets as they were before (#1780)",
          "[app][reports][classic]") {
    app::Options options;
    const auto data = test::make_galaxy_data("openmoo2-held-map");
    const auto file = data / "SAVE1.GAM";
    test::write_galaxy_file(file, test::loadable_galaxy_save_bytes());
    options.load = file.string();
    options.data_dir = data.string();
    app::Session session;
    auto rules = content::load_game_rules(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    session.rules = std::make_shared<const content::GameRules>(std::move(*rules));
    REQUIRE(app::open_galaxy_map(options, session));
    constexpr int kKind = 0x11, kOwner = 0x63, kMode = 0x64, kTrip = 0x65, kX = 0x67, kY = 0x69;
    constexpr int kContact = 0x584, kBestScanner = 0x1B7, kKnown = 3;
    session.viewer = 0;

    // The first turn of a new game: a warship of empire 1 stands at star `at`. In the turn the viewer meets empire 1
    // (step 41) and learns the best scanner (step 31), with `gain`.
    int rival_home = -1;
    int stars = 0;
    int people = 1;
    const auto play = [&](int at, bool gain, const std::function<void()>& in_battles = {}) {
        auto game = save::build_new_game_save(test::make_input(3, 0, 1, 1207), "new");
        REQUIRE(game.has_value());
        auto state = save::to_turn_state(*game, "new");
        REQUIRE(state.has_value());
        stars = state->num_stars;
        bool placed = false;
        for (int s = 0; s < state->num_ships; ++s) {
            const int owner = state->ships.u8(s, kOwner);
            if (state->ships.u8(s, kKind) != 0) {  // no colony ship: no star asks whether to settle
                state->ships.w8(s, kMode, 5);
                state->ships.w16(s, kTrip, 0xFFFF);
            } else if (owner == 1 && !placed) {
                placed = true;
                rival_home = state->ships.u16(s, kTrip);
                state->ships.w16(s, kTrip, at);
                state->ships.w16(s, kX, state->stars.u16(at, 0x0F));
                state->ships.w16(s, kY, state->stars.u16(at, 0x11));
            }
        }
        REQUIRE(placed);
        REQUIRE_FALSE(save::apply_turn_state(*game, *state, "new"));
        for (int p = 0; p < people; ++p) {
            game->players[static_cast<std::size_t>(p)].raw[save::kSeatControlOffset] = save::kHumanControl;
        }
        save::set_game_mode(*game, people > 1 ? save::GameMode::hotseat : save::GameMode::single);
        session.save = std::make_shared<const save::SaveFile>(std::move(*game));
        sim::TurnHooks hooks;
        hooks.after_step = [&in_battles](sim::TurnState&, const sim::StepRun& run) {
            if (in_battles && run.step == sim::kStepTurnBattleSearch) {
                in_battles();
            }
        };
        // The computer empires keep their ships where they are.
        hooks.replace[sim::kStepAiFleetPass] = [](sim::TurnState&) {};
        hooks.replace[sim::kStepContactRecalc] = [gain](sim::TurnState& t) {
            t.players.w8(0, kContact + 1, gain ? 1 : 0);
        };
        hooks.after_player_research = [gain](sim::TurnState& t, int player) {
            if (gain && player == 0) {
                t.players.w8(0, kBestScanner, kKnown);
            }
        };
        const std::string error = app::end_turn(session, hooks);
        INFO(error);
        REQUIRE(error.empty());
        REQUIRE((people > 1 || app::turn_windows_wait(session)));
    };
    // What the map screen of the program shows: the tone of the rival's home star, and whether his ship is in sight.
    struct Seen {
        sim::NameTone home = sim::NameTone::hidden;
        bool ship = false;
    };
    const auto map_now = [&](int at) {
        const auto map = app::build_galaxy_map(session, "map");
        REQUIRE(map);
        const auto& view = dynamic_cast<const ui::GalaxyMapScreen&>(**map).view();
        return Seen{.home = view.stars.at(static_cast<std::size_t>(rival_home)).name_tone,
                    .ship = std::ranges::any_of(view.fleets, [at](const sim::FleetSight& f) {
                        return f.owner == 1 && static_cast<int>(f.star) == at;
                    })};
    };
    // A star that only the best scanner reaches.
    session.game_mode = save::SidecarMode::modern;
    int far = -1;
    play(0, false);
    for (int star = 0; star < stars && far < 0; ++star) {
        play(star, false);
        const bool before = map_now(star).ship;
        play(star, true);
        if (!before && map_now(star).ship) {
            far = star;
        }
    }
    REQUIRE(far >= 0);

    // The Remake shows both at once.
    CHECK_FALSE(session.new_ships_unread.map);
    CHECK(map_now(far).home == sim::NameTone::owner);

    session.game_mode = save::SidecarMode::classic;
    play(far, true);
    REQUIRE(session.new_ships_unread.map);
    Seen seen = map_now(far);
    CHECK(seen.home != sim::NameTone::owner);
    CHECK_FALSE(seen.ship);
    app::finish_turn_windows(session);  // the last window is closed
    CHECK_FALSE(session.new_ships_unread.map);
    seen = map_now(far);
    CHECK(seen.home == sim::NameTone::owner);
    CHECK(seen.ship);

    // release_held_map() shows the game at once. That an answer about settlers calls it: window_chain_data_test.cpp.
    play(far, true);
    const auto revision = session.revision;
    app::release_held_map(session);
    CHECK(session.revision != revision);
    CHECK(map_now(far).home == sim::NameTone::owner);
    CHECK(map_now(far).ship);

    // The ground combat was the last thing shown in the battles, or two people play at this computer: nothing is held.
    play(far, true, [&session] { session.ground_combat_last = true; });
    CHECK_FALSE(session.new_ships_unread.map);
    play(far, true);
    CHECK(session.new_ships_unread.map);  // the mark does not stay for the next turn
    people = 2;
    play(far, true);
    CHECK_FALSE(session.new_ships_unread.map);
}

TEST_CASE("app: which windows of the battles draw the original's map (#1780)", "[app][reports][classic]") {
    using Kind = app::BattleQuestion::Kind;
    for (int kind = 0; kind <= static_cast<int>(Kind::captured); ++kind) {
        INFO("kind " << kind);
        const bool own_screen = kind == static_cast<int>(Kind::speech) || kind == static_cast<int>(Kind::captured);
        CHECK(app::BattleQuestion::draws_the_map(static_cast<Kind>(kind)) == !own_screen);
    }
}
