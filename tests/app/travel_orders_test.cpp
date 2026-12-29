// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Trips that begin or are counted again outside a turn (#1431, #1432, #1433, #1434): what is not in a save, the
// hyperspace flux and the nebulae, counts there as well. Every case goes the way of the player: an order, the last
// answer after a turn, sitting down at the computer. Then the ships fly, and the number shown before must be the turns
// they needed. Made-up game without the player's data.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "../../src/app/src/fleet_handlers.hpp"
#include "../../src/app/src/game_inputs.hpp"
#include "../../src/app/src/job_memory.hpp"
#include "../new_game_input.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/moved_settings.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/running_rules.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/turn.hpp"
#include "through_the_windows.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kX = 0xF, kY = 0x11, kColour = 0x16, kLanes = 0x1F, kWormhole = 0x29, kController = 0x37,
              kRelocation = 0x54;
constexpr int kKind = 0x11, kOwner = 0x63, kMode = 0x64, kTrip = 0x65, kShipX = 0x67, kShipY = 0x69, kFree = 0x6B,
              kSpeed = 0x6C, kLeft = 0x6D, kOfficer = 0x74, kNew = 0x80;
constexpr int kRange = 0x324, kDrive = 0x59F, kPace = 0x5A0, kFastShips = 0x8BC;
constexpr int kBuildings = 0x136, kColonyBase = 11, kSlowsForeigners = 45;
constexpr int kFluxSlot = 9, kFluxRuns = 4;
constexpr int kFromX = 60, kToX = 330, kRow = 200;  // nine parsecs, three turns without a nebula

enum class Way : std::uint8_t { free, nebula, flux };

// The files of the fixture, with nebula pictures large and dense enough to slow a ship down. `thin`: pictures the map
// can draw, but with fewer bytes than cells, which the trip planner cannot use.
fs::path travel_data(bool thin = false) {
    const fs::path dir = test::make_galaxy_data(thin ? "openmoo2-travel-thin" : "openmoo2-travel");
    std::vector<formats::Bytes> pictures(54, thin ? test::make_picture(40, 40, {test::RleFrame(5).run(3, {250}).done()})
                                                  : test::square_picture(40, 250));
    for (std::size_t k = 0; k < 3; ++k) {
        pictures[k] = test::single_pixel_screen(30, 30, 10);
    }
    test::write_galaxy_file(dir / "STARBG.LBX", test::make_lbx(pictures));
    return dir;
}

// A running game: empire 0 has its home at one end of the way, nobody lives at the other end.
struct Trip {
    app::Session s{};
    std::uint16_t home = 0, goal = 0, colony = 0;
    std::uint16_t first = 0, second = 0;  // two own ships at home
    std::uint16_t foreign = 0;            // a ship of empire 1

    [[nodiscard]] sim::TurnState state() const {
        auto out = save::to_turn_state(*s.save, "travel");
        REQUIRE(out.has_value());
        return std::move(*out);
    }
    void edit(const std::function<void(sim::TurnState&)>& change) {
        sim::TurnState now = state();
        change(now);
        auto next = std::make_shared<save::SaveFile>(*s.save);
        REQUIRE_FALSE(save::apply_turn_state(*next, now, "travel").has_value());
        s.save = std::move(next);
    }
    [[nodiscard]] int of(int ship, int offset) const { return state().ships.u8(ship, offset); }
    [[nodiscard]] bool at_goal(int ship) const { return state().ships.u16(ship, kShipX) == kToX; }

    template <class Order>
    void order(const Order& o) {
        const auto r = app::issue_command(s, sim::Command{.player = 0, .order = o});
        INFO(r.message);
        REQUIRE(r.ok());
    }
    // Empire 0 sits down.
    void sit() {
        const auto map = app::take_seat(s, 0, "travel");
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
    }
    void end_turn() {
        const std::string error = app::end_turn(s, {});
        INFO(error);
        REQUIRE(error.empty());
    }
    // Ends turns until the ship is there. The turns left count down to the arrival and never run below 0.
    int fly(int ship) {
        int turns = 0;
        while (!at_goal(ship) && turns < 30) {
            const int left = of(ship, kLeft);
            INFO("turn " << turns << ", turns left shown " << left);
            CHECK(left > 0);
            CHECK(left < 100);
            end_turn();
            ++turns;
        }
        REQUIRE(at_goal(ship));
        return turns;
    }
};

// `ship` stands at the home star of empire 0, or flies to the goal from there (`left` = the turns shown).
void place(sim::TurnState& t, int ship, int home) {
    t.ships.w8(ship, kMode, 0);
    t.ships.w16(ship, kTrip, home);
    t.ships.w16(ship, kShipX, kFromX);
    t.ships.w16(ship, kShipY, kRow);
}
void under_way(sim::TurnState& t, int ship, int goal, int left) {
    t.ships.w8(ship, kMode, 1);
    t.ships.w16(ship, kTrip, 500 + goal);
    t.ships.w16(ship, kShipX, kFromX + 30);
    t.ships.w16(ship, kShipY, kRow);
    t.ships.w8(ship, kFree, 0);
    t.ships.w8(ship, kSpeed, 3);
    t.ships.w8(ship, kLeft, left);
}

std::unique_ptr<Trip> trip(Way way, std::size_t humans, save::SidecarMode mode, std::vector<std::string> options = {}) {
    constexpr std::array<sim::HumanSetup, 2> kSeats{{{5, 0}, {2, 3}}};
    sim::NewGameSettings settings;
    settings.players = 3;
    settings.galaxy_size = 0;
    settings.tech_level = 1;
    auto game = save::build_new_game_save(
        test::make_input(settings, 0x1427, test::plain_picks(), std::span{kSeats}.first(humans)), "travel");
    REQUIRE(game.has_value());
    // One nebula in the middle of the way, or none.
    const auto tail = [&game](std::size_t at, int v) {
        game->tail[at - save::kTailOffset] = static_cast<std::uint8_t>(v);
    };
    for (std::size_t k = 0; k < save::kNebulaRecordSize; ++k) {
        tail(save::kNebulaOffset + k, k == 0 ? 120 : k == 2 ? 140 : 0);
    }
    tail(save::kNebulaCountOffset, way == Way::nebula ? 1 : 0);

    auto out = std::make_unique<Trip>();
    Trip& p = *out;
    const bool classic = mode == save::SidecarMode::classic;
    p.s.rules = std::make_shared<const content::GameRules>(test::rules());
    p.s.files = std::make_unique<content::DataFiles>(travel_data());
    REQUIRE(p.s.files->error().empty());
    app::open_assets(p.s);
    p.s.game_mode = mode;
    p.s.program_mode = mode;
    p.s.sidecar = save::Sidecar{};
    p.s.sidecar->mode = mode;
    p.s.sidecar->options = std::move(options);
    p.s.sidecar->moved_settings = classic ? 0 : kMovedSettings;
    p.s.save = std::make_shared<const save::SaveFile>(std::move(*game));
    p.s.save_name = "travel";
    p.s.in_game = true;
    app::apply_settings(p.s, effective_comfort_settings({}, classic));
    p.s.first_of_april = false;
    p.edit([&](sim::TurnState& t) {
        t.stardate = 35011;
        for (int c = t.num_colonies - 1; c >= 0; --c) {
            if (t.colonies.i8(c, 0) == 0) {
                p.colony = static_cast<std::uint16_t>(c);
                p.home = static_cast<std::uint16_t>(t.planets.u8(t.colonies.i16(c, 2), 2));
            }
        }
        for (int s = t.num_stars - 1; s >= 0; --s) {
            if (s != p.home && t.stars.u8(s, 0x38) == 0) {
                p.goal = static_cast<std::uint16_t>(s);
            }
        }
        REQUIRE(p.goal != p.home);
        for (int s = 0; s < t.num_stars; ++s) {  // no black hole and no wormhole, everybody else in a row far below
            const bool end = s == p.home || s == p.goal;
            t.stars.w16(s, kX, s == p.home ? kFromX : s == p.goal ? kToX : 20 + 20 * s);
            t.stars.w16(s, kY, end ? kRow : 390);
            t.stars.w8(s, kColour, t.stars.u8(s, kColour) == 6 ? 1 : t.stars.u8(s, kColour));
            t.stars.w8(s, kWormhole, 0xFF);
            for (int k = 0; k < 9; ++k) {
                t.stars.w8(s, kLanes + k, 0);
            }
        }
        std::vector<std::uint16_t> own;
        std::optional<std::uint16_t> theirs;
        for (int i = 0; i < t.num_ships; ++i) {
            if (t.ships.u8(i, kMode) != 0) {
                continue;
            }
            const int star = t.ships.u16(i, kTrip);
            if (star < t.num_stars) {
                t.ships.w16(i, kShipX, t.stars.u16(star, kX));
                t.ships.w16(i, kShipY, t.stars.u16(star, kY));
            }
            if (t.ships.u8(i, kKind) == 0 && t.ships.u8(i, kOwner) == 0) {
                own.push_back(static_cast<std::uint16_t>(i));
            } else if (t.ships.u8(i, kKind) == 0 && t.ships.u8(i, kOwner) == 1) {
                theirs = static_cast<std::uint16_t>(i);
            }
        }
        REQUIRE(own.size() >= 2);
        REQUIRE(theirs);
        p.first = own[0];
        p.second = own[1];
        p.foreign = *theirs;
        place(t, p.first, p.home);
        place(t, p.second, p.home);
        t.players.w16(0, kRange, 100);
        t.players.w8(0, kDrive, 1);
        t.players.w8(0, kPace, 3);
        t.players.w8(0, kFastShips, 0);
        t.events.w8(kFluxSlot, 1, way == Way::flux ? kFluxRuns : 0);
    });
    return out;
}

// The first ship was finished in the last turn, and its home sends new ships to the goal.
void new_ship(Trip& p) {
    p.edit([&p](sim::TurnState& t) {
        t.ships.w8(p.first, kNew, 1);
        t.stars.w16(p.home, kRelocation, p.goal);
    });
}

// The two ways to the moment at which new ships leave: a person sits down, or answers the last question of a turn.
void ships_leave(Trip& p, bool seats) {
    if (seats) {
        p.sit();
        return;
    }
    p.edit([&p](sim::TurnState& t) {
        t.colonies.w8(p.colony, kBuildings + kColonyBase, 1);
        t.stars.w8(p.home, kController, 0);
    });
    REQUIRE(sim::next_colonise_question(p.state(), 0).has_value());
    CHECK(p.of(p.first, kNew) == 1);
    p.order(sim::SettleStar{.star = static_cast<std::uint8_t>(p.home), .planet = -1});
}

constexpr std::array kModes{save::SidecarMode::classic, save::SidecarMode::modern};

constexpr int kPilot = 5;

// The two ships fly with a pilot on the first one. `travel`: turns until he is on board.
void pilot(Trip& p, int travel) {
    p.edit([&p, travel](sim::TurnState& t) {
        t.leaders.w8(kPilot, 0x23, 0);         // an officer for ships
        t.leaders.w8(kPilot, 0x2B, 2);         // the better one of the two skills
        t.leaders.w16(kPilot, 0x35, p.first);  // his post
        t.leaders.w8(kPilot, 0x37, travel);
        t.leaders.w8(kPilot, 0x39, 1);  // in service
        t.leaders.w8(kPilot, 0x3A, 0);
        t.ships.w16(p.first, kOfficer, kPilot);
        t.ships.w16(p.second, kOfficer, 0xFFFF);
    });
}

}  // namespace

TEST_CASE("travel: new ships stay at home while the hyperspace flux runs, as after a move order (#1431)",
          "[app][travel][hotseat]") {
    for (const auto mode : kModes) {
        for (const bool seats : {true, false}) {
            INFO("classic " << (mode == save::SidecarMode::classic) << ", sits down " << seats);
            const auto p = trip(Way::flux, seats ? 2 : 1, mode);
            new_ship(*p);
            ships_leave(*p, seats);
            CHECK(p->of(p->first, kNew) == 0);  // counted
            CHECK(p->of(p->first, kMode) == 0);
            CHECK(p->state().ships.u16(p->first, kTrip) == p->home);
            // The same by hand.
            const auto by_hand = app::issue_command(
                p->s, {.player = 0,
                       .order = sim::MoveShips{.ships = {p->second}, .star = static_cast<std::uint8_t>(p->goal)}});
            CHECK(by_hand.refusal == sim::CommandRefusal::trip_refused);
            // A race whose ships fly through the flux sends them.
            const auto fast = trip(Way::flux, seats ? 2 : 1, mode);
            new_ship(*fast);
            fast->edit([](sim::TurnState& t) { t.players.w8(0, kFastShips, 1); });
            ships_leave(*fast, seats);
            CHECK(fast->of(fast->first, kMode) == 2);
        }
    }
}

TEST_CASE("travel: a relocated new ship shows the turns it needs through a nebula (#1432)", "[app][travel][hotseat]") {
    for (const auto mode : kModes) {
        for (const bool seats : {true, false}) {
            for (const Way way : {Way::free, Way::nebula}) {
                INFO("classic " << (mode == save::SidecarMode::classic) << ", sits down " << seats << ", nebula "
                                << (way == Way::nebula));
                const auto p = trip(way, seats ? 2 : 1, mode);
                new_ship(*p);
                const auto by_hand = app::plan_ships(p->s, {p->first}, p->goal);
                REQUIRE(by_hand.has_value());
                CHECK((by_hand->eta > 3) == (way == Way::nebula));
                ships_leave(*p, seats);
                REQUIRE(p->of(p->first, kMode) == 2);
                const int shown = p->of(p->first, kLeft);
                CHECK(shown == by_hand->eta);
                CHECK(p->fly(p->first) == shown);
            }
        }
    }
}

TEST_CASE("travel: after the sale of the building that slows them foreign fleets show the turns they need (#1433)",
          "[app][travel]") {
    for (const auto mode : kModes) {
        for (const Way way : {Way::free, Way::nebula}) {
            INFO("classic " << (mode == save::SidecarMode::classic) << ", nebula " << (way == Way::nebula));
            const auto p = trip(way, 1, mode);
            p->edit([&p](sim::TurnState& t) {
                t.colonies.w8(p->colony, kBuildings + kSlowsForeigners, 1);
                under_way(t, p->foreign, p->goal, 50);
            });
            p->order(sim::SellBuilding{.colony = p->colony, .building = kSlowsForeigners});
            const int shown = p->of(p->foreign, kLeft);
            CHECK(shown < 50);
            CHECK(p->fly(p->foreign) == shown);
        }
    }
}

TEST_CASE("travel: the turns shown follow the navigator at once with the switch (#1434)", "[app][travel][fixes]") {
    for (const bool fixed : {false, true}) {
        const std::vector<std::string> options =
            fixed ? std::vector<std::string>{"fix.leaders.navigator_at_once"} : std::vector<std::string>{};
        const auto start = [&options](int travel) {
            auto p = trip(Way::nebula, 1, save::SidecarMode::modern, options);
            pilot(*p, travel);
            return p;
        };
        const auto send = [](Trip& p, std::vector<std::uint16_t> ships, int star) {
            p.order(sim::MoveShips{.ships = std::move(ships), .star = static_cast<std::uint8_t>(star)});
        };
        INFO("switch " << fixed);
        {
            INFO("his ship is sent elsewhere");
            const auto p = start(0);
            const auto alone = app::plan_ships(p->s, {p->second}, p->goal);
            REQUIRE(alone.has_value());
            send(*p, {p->first, p->second}, p->goal);
            const int together = p->of(p->second, kLeft);
            REQUIRE(together < alone->eta);
            int other = 0;
            while (other == p->goal || other == p->home) {
                ++other;
            }
            send(*p, {p->first}, other);
            CHECK(p->of(p->second, kLeft) == (fixed ? alone->eta : together));
            CHECK(p->fly(p->second) == (fixed ? alone->eta : together));
        }
        for (const auto action : {sim::LeaderAction::pool, sim::LeaderAction::dismiss}) {
            INFO("he leaves his post, dismissed " << (action == sim::LeaderAction::dismiss));
            const auto p = start(0);
            send(*p, {p->first, p->second}, p->goal);
            const int with_him = p->of(p->second, kLeft);
            p->order(sim::LeaderOrders{.steps = {{.action = action, .leader = kPilot}}});
            const int shown = p->of(p->second, kLeft);
            CHECK((shown > with_him) == fixed);
            CHECK(p->of(p->first, kLeft) == shown);
            CHECK(p->fly(p->second) == shown);
        }
        {
            INFO("he comes on board while the ships fly");
            const auto p = start(1);
            send(*p, {p->first, p->second}, p->goal);
            p->end_turn();
            REQUIRE(p->state().leaders.u8(kPilot, 0x37) == 0);
            CHECK((p->of(p->second, kFree) != 0) == fixed);
            const int shown = p->of(p->second, kLeft);
            CHECK(p->fly(p->second) == shown);
        }
    }
}

TEST_CASE("travel: the switch for the navigator, turned on in a running game, counts for the fleets under way (#1982)",
          "[app][travel][fixes]") {
    const auto p = trip(Way::nebula, 1, save::SidecarMode::modern);
    pilot(*p, 1);
    p->order(sim::MoveShips{.ships = {p->first, p->second}, .star = static_cast<std::uint8_t>(p->goal)});
    p->edit([](sim::TurnState& t) { t.leaders.w8(kPilot, 0x37, 0); });  // he is on board now
    openmoo2::test::through_the_windows(p->s);  // on the map with nothing open, or the rules are fixed
    const int without = p->of(p->second, kLeft);
    const int slow = p->of(p->second, kSpeed);
    const auto seed = p->state().rng.seed();
    p->s.save_dir = test::unique_root("travel-rules") / "saves";
    const std::vector<std::string> with{"fix.leaders.navigator_at_once"};
    const std::string why = app::change_running_rules(p->s, with);
    INFO(why);
    REQUIRE(why.empty());
    CHECK(p->of(p->second, kSpeed) > slow);
    CHECK(p->of(p->second, kLeft) < without);
    CHECK(p->of(p->first, kLeft) == p->of(p->second, kLeft));
    CHECK(p->state().rng.seed() == seed);
    // Off and on again adds nothing a second time.
    const int fast = p->of(p->second, kSpeed);
    REQUIRE(app::change_running_rules(p->s, {}).empty());
    REQUIRE(app::change_running_rules(p->s, with).empty());
    CHECK(p->of(p->second, kSpeed) == fast);
    const int shown = p->of(p->second, kLeft);
    CHECK(p->fly(p->second) == shown);
}

TEST_CASE("travel: the switch for the navigator, turned on after he has left, counts the nebula (#2261)",
          "[app][travel][fixes]") {
    const auto p = trip(Way::nebula, 1, save::SidecarMode::modern);
    pilot(*p, 0);
    p->order(sim::MoveShips{.ships = {p->first, p->second}, .star = static_cast<std::uint8_t>(p->goal)});
    const int with_him = p->of(p->second, kLeft);
    p->order(sim::LeaderOrders{.steps = {{.action = sim::LeaderAction::dismiss, .leader = kPilot}}});
    REQUIRE(p->of(p->second, kFree) != 0);  // without the switch the ships fly on as with him
    const auto alone = trip(Way::nebula, 1, save::SidecarMode::modern);
    const auto slow = app::plan_ships(alone->s, {alone->second}, alone->goal);
    REQUIRE(slow.has_value());
    openmoo2::test::through_the_windows(p->s);
    p->s.save_dir = test::unique_root("travel-left") / "saves";
    const std::string why = app::change_running_rules(p->s, {"fix.leaders.navigator_at_once"});
    INFO(why);
    REQUIRE(why.empty());
    CHECK(p->of(p->second, kFree) == 0);
    const int shown = p->of(p->second, kLeft);
    CHECK(shown > with_him);
    CHECK(shown == slow->eta);
    CHECK(p->fly(p->second) == shown);
}

TEST_CASE("travel: a trip counted without the nebulae of the game is noticed, once (#2261)", "[app][travel]") {
    static int calls;
    calls = 0;
    sim::on_missing_nebulae([] { ++calls; });
    const auto p = trip(Way::nebula, 1, save::SidecarMode::modern);
    sim::TurnState bare = p->state();
    const sim::Command go{.player = 0,
                          .order = sim::MoveShips{.ships = {p->first}, .star = static_cast<std::uint8_t>(p->goal)}};
    REQUIRE(sim::apply_command(bare, *app::play_rules(p->s), go).ok());
    CHECK(calls == 1);
    p->order(std::get<sim::MoveShips>(go.order));  // the player's way fills them in
    CHECK(calls == 1);
}

TEST_CASE("travel: after the colony that slows them is destroyed foreign fleets show the turns they need (#2263)",
          "[app][travel][fixes]") {
    constexpr const char* kSwitch = "fix.fleets.turns_after_lost_colony";
    for (const auto mode : kModes) {
        for (const bool fixed : {false, true}) {
            for (const Way way : {Way::free, Way::nebula}) {
                INFO("classic " << (mode == save::SidecarMode::classic) << ", switch " << fixed << ", nebula "
                                << (way == Way::nebula));
                const auto p =
                    trip(way, 1, mode, fixed ? std::vector<std::string>{kSwitch} : std::vector<std::string>{});
                constexpr int kOrbits = 0x4A, kSlowMask = 0x39;
                int theirs = -1;
                p->edit([&p, &theirs](sim::TurnState& t) {
                    // The home of empire 1 lies at the goal and slows the others. Three ships are on their way there:
                    // an own one, one of empire 1 and one that jumps through a wormhole.
                    for (int c = 0; c < t.num_colonies; ++c) {
                        theirs = t.colonies.i8(c, 0) == 1 ? c : theirs;
                    }
                    REQUIRE(theirs >= 0);
                    const int planet = t.colonies.i16(theirs, 2);
                    const int from = t.planets.u8(planet, 2);
                    for (int k = 0; k < 5; ++k) {
                        if (t.stars.i16(from, kOrbits + 2 * k) == planet) {
                            t.stars.w16(from, kOrbits + 2 * k, 0xFFFF);
                        }
                    }
                    t.stars.w16(p->goal, kOrbits, planet);
                    t.planets.w8(planet, 2, p->goal);
                    t.colonies.w8(theirs, kBuildings + kSlowsForeigners, 1);
                    t.stars.set_mask(p->goal, kSlowMask, 2);
                    under_way(t, p->first, p->goal, 50);
                    under_way(t, p->foreign, p->goal, 40);
                    under_way(t, p->second, p->goal, 1);
                    t.ships.w8(p->second, kSpeed, 0xFF);
                });
                p->edit([&p, theirs](sim::TurnState& t) {
                    REQUIRE(app::fill_nebulae(p->s, t).empty());
                    sim::apply_colony_destruction(t, *app::play_rules(p->s), theirs);
                    CHECK(t.colonies.i8(theirs, 0) == -1);
                    CHECK(t.stars.mask(p->goal, kSlowMask) == 0);
                });
                const int shown = p->of(p->first, kLeft);
                CHECK((shown < 50) == fixed);
                CHECK(p->of(p->foreign, kLeft) == 40);  // his own building never slowed him
                CHECK(p->of(p->second, kLeft) == 1);    // a jump takes one turn, whatever lies on the line
                if (fixed) {
                    CHECK(p->fly(p->first) == shown);
                }
            }
        }
    }
}

TEST_CASE("travel: a recording with such trips is played to its end (#1432, #1433, #1434)", "[app][travel][replay]") {
    for (const bool fixed : {false, true}) {
        INFO("switch " << fixed);
        const auto p =
            trip(Way::nebula, 1, save::SidecarMode::modern,
                 fixed ? std::vector<std::string>{"fix.leaders.navigator_at_once"} : std::vector<std::string>{});
        pilot(*p, 1);
        new_ship(*p);
        p->edit([&p](sim::TurnState& t) {
            t.colonies.w8(p->colony, kBuildings + kSlowsForeigners, 1);
            under_way(t, p->foreign, p->goal, 50);
        });
        p->s.replay.load(p->s, {});
        REQUIRE(p->s.replay.recording());
        ships_leave(*p, false);
        p->order(sim::MoveShips{.ships = {p->second}, .star = static_cast<std::uint8_t>(p->goal)});
        p->order(sim::SellBuilding{.colony = p->colony, .building = kSlowsForeigners});
        (void)p->fly(p->second);
        const auto player = app::ReplayPlayer::open(p->s, *p->s.replay.record());
        REQUIRE(player.has_value());
        while ((*player)->turn() + 1 < (*player)->turns() && (*player)->next_turn()) {
        }
        CHECK((*player)->problem() == std::string{});
        CHECK((*player)->turn() + 1 == (*player)->turns());
    }
}

TEST_CASE("travel: whoever sits down in Classic leaves the job values of the last colony calculated",
          "[app][travel][hotseat][economy]") {
    const auto p = trip(Way::free, 2, save::SidecarMode::classic);
    new_ship(*p);
    const sim::TurnState before = p->state();
    int theirs = -1;
    for (int c = 0; c < before.num_colonies; ++c) {
        theirs = before.colonies.i8(c, 0) == 1 ? c : theirs;
    }
    REQUIRE(theirs >= 0);
    // The other person's colony was calculated last.
    sim::JobMemory memory{};
    memory.on = true;
    for (sim::JobMemory::Set& set : memory.sets) {
        set.colony = theirs;
        set.empire = 1;
    }
    app::remember_jobs(p->s, p->s.save, memory);
    p->sit();  // his new ship is counted, and with it all his colonies are calculated
    CHECK(app::own_jobs(p->s));
    CHECK(p->s.remembered_jobs.memory.sets[1].colony == p->colony);
}

TEST_CASE("travel: the last person left keeps the job values the game remembers (#1440)",
          "[app][travel][hotseat][economy]") {
    const auto p = trip(Way::free, 2, save::SidecarMode::classic);
    p->sit();
    sim::JobMemory memory{};
    memory.on = true;
    memory.sets[1].colony = p->colony;
    memory.sets[1].empire = 0;
    memory.sets[1].value[0] = std::int8_t{77};  // no calculation of a load gives this
    app::remember_jobs(p->s, p->s.save, memory);
    p->edit([](sim::TurnState& t) { t.players.w8(1, 0x24, 1); });  // the other one is out of the game
    app::remember_jobs(p->s, p->s.save, memory);
    const auto screen = app::open_next_player(p->s, "travel");
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen.has_value());
    REQUIRE_FALSE(app::hotseat_game(p->s));
    CHECK(app::own_jobs(p->s));
    CHECK(p->s.remembered_jobs.memory == memory);
}

TEST_CASE("travel: nobody sits down with a nebula picture of no use, and it is said (#1432)",
          "[app][travel][hotseat]") {
    const auto p = trip(Way::nebula, 2, save::SidecarMode::modern);
    p->sit();
    p->s.data_notice.clear();
    p->s.files = std::make_unique<content::DataFiles>(travel_data(true));
    REQUIRE(p->s.files->error().empty());
    app::open_assets(p->s);
    const auto before = p->s.save;
    const auto map = app::take_seat(p->s, 1, "travel");
    REQUIRE_FALSE(map.has_value());
    INFO(map.error());
    CHECK(map.error().find("cells need") != std::string::npos);  // the map itself could be drawn
    CHECK_FALSE(p->s.data_notice.empty());
    CHECK(p->s.viewer == 0);
    CHECK(app::human_at_computer(p->s) == std::uint16_t{0});
    CHECK(p->s.save == before);
    // With a picture that is right again he sits down.
    p->s.files = std::make_unique<content::DataFiles>(travel_data());
    app::open_assets(p->s);
    CHECK(app::take_seat(p->s, 1, "travel").has_value());
}
