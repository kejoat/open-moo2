// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The largest ship class of a human in a game with simple battles (#834, #1031, #1818). Classic and a new Remake game
// make the original's design when the build screen opens; a Remake game begun before keeps the design it has, and only
// a support ship in the slot gives way to the simple one. In the Remake a support ship never stays in the slot. The
// screen's own step ends no undo. Hand-made game without data.
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/build_screen_parts.hpp"
#include "../save/synthetic_save.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/undo.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/build_screen_view.hpp"
#include "openmoo2/sim/remembered_rules.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kDesigns = 0x326, kDesign = 99, kLargestSlot = kDesigns + 5 * kDesign;  // player record
constexpr int kHull = 0x10, kShipKind = 0x11;
constexpr std::int16_t kLargestItem = -16;
constexpr const char* kSwitch = "fix.design.largest_class_simple";

// Empire 0, a human who knows every technology, has one colony with every building; its sixth design slot holds a
// recognisable design of hull class 5, or that of a colony ship.
app::Session game(save::SidecarMode mode, std::vector<std::string> options, bool colony_ship) {
    app::Session s;
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    s.rules = std::make_shared<const content::GameRules>(std::move(*rules));
    s.game_mode = mode;
    s.sidecar = save::Sidecar{};
    s.sidecar->mode = mode;
    s.sidecar->options = std::move(options);
    save::Bytes bytes = test::synthetic_galaxy_save_bytes();
    bytes[save::kDifficultyOffset] = 2;
    bytes[save::kTacticalOffOffset] = 1;
    bytes[0x25B] = 1;  // the number of colony slots in use
    bytes[0x25C] = 0;
    for (std::size_t c = 0; c < save::kColonySlots; ++c) {  // random owners would be refused
        bytes[save::kColonyOffset + c * save::kColonySize] = save::kColonyFreeOwner;
    }
    auto parsed = save::parse_save(bytes, "s.gam");
    REQUIRE(parsed.has_value());
    sim::TurnState t;
    for (int c = 0; c < sim::kColonySlotCount; ++c) {
        t.colonies.w8(c, 0, 0xFF);
    }
    for (int l = 0; l < sim::kLeaderSlotCount; ++l) {
        t.leaders.w8(l, 0x3A, 0xFF);
    }
    t.num_players = 2;
    t.num_colonies = 1;
    t.num_stars = 1;
    t.num_planets = 1;
    t.stardate = 35120;
    t.rng.set_seed(0x2468ACE1U);
    t.players.w8(0, 0x28, 100);
    t.players.w8(1, 0x28, 1);
    t.players.w16(0, 0x324, 5);  // ship designs and shipyard
    t.players.w8(0, 0x5A0, 3);
    for (int k = 1; k < 204; ++k) {
        t.players.w8(0, 0x117 + k, 3);
    }
    for (int k = 0; k < kDesign; ++k) {
        t.players.w8(0, kLargestSlot + k, k < 0x10 ? (k < 3 ? 'M' : 0) : 0);
    }
    t.players.w8(0, kLargestSlot + kHull, colony_ship ? 0 : 5);
    t.players.w8(0, kLargestSlot + kShipKind, colony_ship ? 1 : 0);
    t.players.w16(0, kLargestSlot + 0x5E, 777);  // price
    for (int k = 0; k < 5; ++k) {
        t.stars.w16(0, 0x4A + 2 * k, k == 0 ? 0 : 0xFFFF);
    }
    t.stars.set_mask(0, 0x38, 1);
    t.planets.w8(0, 4, 3);
    t.planets.w8(0, 5, 2);
    t.planets.w8(0, 6, 1);
    t.planets.w8(0, 8, 8);
    t.planets.w8(0, 0x0B, 2);
    t.colonies.w8(0, 0, 0);
    t.colonies.w8(0, 0x0A, 2);
    t.colonies.w32(0, 0x0C, 0x200);
    t.colonies.w32(0, 0x10, 0x200);
    for (int k = 0; k < sim::kQueueSlots; ++k) {
        t.colonies.w16(0, 0x115 + 2 * k, 0xFFFF);
    }
    for (int k = 0; k < 0x31; ++k) {
        t.colonies.w8(0, 0x136 + k, 1);
    }
    const auto refused = save::apply_turn_state(*parsed, t, "s.gam");
    INFO((refused ? refused->message : std::string{}));
    REQUIRE_FALSE(refused.has_value());
    s.save = std::make_shared<const save::SaveFile>(std::move(*parsed));
    s.viewer = 0;
    return s;
}

// The design in the sixth slot, the generator, and the design of the ship an order for the largest class makes.
struct Made {
    std::vector<int> slot{};
    std::uint32_t seed = 0;
    std::vector<int> ship{};
};
Made slot_of(const app::Session& s) {
    const auto state = save::to_turn_state(*s.save);
    REQUIRE(state.has_value());
    Made out;
    for (int k = 0; k < kDesign; ++k) {
        out.slot.push_back(state->players.u8(0, kLargestSlot + k));
    }
    out.seed = state->rng.seed();
    return out;
}
Made ordered(app::Session& s) {
    (void)app::open_build_screen(s, 0);  // without pictures it stops after what the game does
    Made out = slot_of(s);
    const auto r = app::issue_command(
        s, {.player = 0, .order = sim::SetBuildQueue{.colony = 0, .items = {kLargestItem, -1, -1, -1, -1, -1, -1}}});
    INFO(r.message);
    REQUIRE(r.ok());
    const auto state = save::to_turn_state(*s.save);
    REQUIRE(state.has_value());
    REQUIRE(state->num_ships == 1);
    for (int k = 0x10; k < kDesign; ++k) {  // behind the name, which gets a number
        out.ship.push_back(state->ships.u8(0, k));
    }
    return out;
}
std::vector<int> behind_name(const std::vector<int>& design) {
    return {design.begin() + 0x10, design.end()};
}

}  // namespace

// The colonies list of the original leaves bytes behind that the computer empires' next turn reads (#2049).
TEST_CASE("colonies list: Classic notes its visit once a turn beside the save, the Remake never", "[app][commands]") {
    for (const bool classic : {true, false}) {
        INFO("classic " << classic);
        app::Session s = game(classic ? save::SidecarMode::classic : save::SidecarMode::modern, {}, false);
        const auto before = save::to_turn_state(*s.save);
        REQUIRE(before.has_value());
        const std::uint32_t today = save::full_stardate(*s.save);
        CHECK_FALSE(save::colonies_list_seen(s.journal, today));
        (void)app::open_colonies_list(s);  // without pictures it stops after what the game does
        (void)app::open_colonies_list(s);
        CHECK(s.journal.size() == (classic ? 1 : 0));
        CHECK(save::colonies_list_seen(s.journal, today) == classic);
        const auto after = save::to_turn_state(*s.save);
        REQUIRE(after.has_value());
        CHECK(after->players.bytes() == before->players.bytes());
        CHECK(after->rng.seed() == before->rng.seed());
    }
    const std::vector<std::string> notes{"35119 colonies-list 0", "35120 colonies-list 1", "35120 tax 0 10"};
    CHECK(save::colonies_list_seen(notes, 35120));        // other orders came after it, another person looked
    CHECK_FALSE(save::colonies_list_seen(notes, 35121));  // the next turn starts anew
    CHECK_FALSE(save::colonies_list_seen(std::span{notes}.first(1), 35120));
    const auto read = sim::parse_command("colonies-list 1");
    REQUIRE(read);
    CHECK(*read == sim::Command{.player = 1, .order = sim::SeeColoniesList{}});
    CHECK(sim::to_text(*read) == "colonies-list 1");
    CHECK_FALSE(sim::parse_command("colonies-list 1 2"));
}

const std::string kNew{sim::kOriginalWays};  // the line of a Remake game begun now

TEST_CASE("largest class: a running game of the Remake without the switch keeps its design (#834, #1818)",
          "[app][commands]") {
    app::Session s = game(save::SidecarMode::modern, {}, false);
    const Made before = slot_of(s);
    const Made after = ordered(s);
    CHECK(after.slot == before.slot);
    CHECK(after.seed == before.seed);
    CHECK(after.ship == behind_name(before.slot));
}

TEST_CASE("largest class: an order may bring the slot's own bytes along, whatever they are (#2071)",
          "[app][commands]") {
    for (const bool colony_ship : {false, true}) {  // a running game may hold a colony ship there
        INFO("colony ship " << colony_ship);
        app::Session s = game(save::SidecarMode::modern, {}, colony_ship);
        const Made before = slot_of(s);
        sim::SetBuildQueue behind{
            .colony = 0, .items = {sim::kQueueColonyShip, kLargestItem, -1, -1, -1, -1, -1}, .kept = {}};
        sim::DesignRecordBytes own{};
        for (std::size_t k = 0; k < own.size(); ++k) {
            own[k] = static_cast<std::uint8_t>(before.slot[k]);
        }
        behind.kept = {{.item = 1, .design = own}};
        const auto r = app::issue_command(s, {.player = 0, .order = behind});
        INFO(r.message);
        CHECK(r.ok());
    }
}

TEST_CASE("largest class: a support ship in the slot of a running game gives way to the simple design (#1818)",
          "[app][commands]") {
    app::Session fixed = game(save::SidecarMode::modern, {kSwitch}, true);
    const Made simple = ordered(fixed);
    for (const std::vector<std::string>& options : {std::vector<std::string>{}, std::vector<std::string>{kSwitch}}) {
        app::Session s = game(save::SidecarMode::modern, options, true);
        const Made start = slot_of(s);
        const Made after = ordered(s);
        CHECK(after.seed == start.seed);
        CHECK(after.ship.at(0) == 5);  // hull class
        CHECK(after.ship.at(1) == 0);  // a warship
        CHECK(after.ship == simple.ship);
        CHECK(behind_name(after.slot) == simple.ship);
    }
}

TEST_CASE("largest class: the switch gives the simple design, a new game the original's at the opening (#834, #1818)",
          "[app][commands]") {
    app::Session fixed = game(save::SidecarMode::modern, {kSwitch, kNew}, true);
    const Made start = slot_of(fixed);
    const Made simple = ordered(fixed);
    CHECK(simple.seed == start.seed);
    CHECK(simple.ship.at(0) == 5);
    CHECK(simple.ship.at(1) == 0);
    app::Session classic = game(save::SidecarMode::classic, {}, true);
    const Made original = ordered(classic);
    CHECK(original.seed == start.seed);  // it draws from numbers of its own (#1972)
    CHECK(original.ship.at(0) == 5);
    CHECK(original.ship.at(1) == 0);
    CHECK(original.ship == behind_name(original.slot));
    CHECK(original.ship != simple.ship);
    for (const bool colony_ship : {false, true}) {
        app::Session remake = game(save::SidecarMode::modern, {kNew}, colony_ship);
        const Made made = ordered(remake);
        CHECK(made.seed == original.seed);
        CHECK(made.slot == original.slot);
        CHECK(made.ship == original.ship);
    }
}

// The hull classes and kinds of the ships an order of a colony ship and then the largest class makes, in one visit.
std::vector<std::pair<int, int>> both_in_one_visit(app::Session& s) {
    (void)app::open_build_screen(s, 0);
    const auto r = app::issue_command(
        s,
        {.player = 0,
         .order = sim::SetBuildQueue{.colony = 0, .items = {sim::kQueueColonyShip, kLargestItem, -1, -1, -1, -1, -1}}});
    INFO(r.message);
    REQUIRE(r.ok());
    const auto state = save::to_turn_state(*s.save);
    REQUIRE(state.has_value());
    std::vector<std::pair<int, int>> out;
    for (int k = 0; k < state->num_ships; ++k) {
        out.emplace_back(state->ships.u8(k, kHull), state->ships.u8(k, kShipKind));
    }
    return out;
}

TEST_CASE("largest class: in the Remake a support ship never stays under its name, Classic keeps that (#1818)",
          "[app][commands]") {
    for (const std::vector<std::string>& options :
         {std::vector<std::string>{}, std::vector<std::string>{kNew}, std::vector<std::string>{kSwitch}}) {
        app::Session s = game(save::SidecarMode::modern, options, false);
        const auto view = app::read_build_view(s, 0);
        REQUIRE(view.has_value());
        CHECK_FALSE(view->largest_from_slot);  // nor does a click on the warship take a colony ship (#2071)
        CHECK_FALSE(view->ships_at_click);     // and new ships get their numbers at OK (#2128)
        const auto ships = both_in_one_visit(s);
        REQUIRE(ships.size() == 2);
        CHECK(ships[1].first == 5);
        CHECK(ships[1].second == 0);
    }
    app::Session classic = game(save::SidecarMode::classic, {}, false);
    const auto view = app::read_build_view(classic, 0);
    REQUIRE(view.has_value());
    CHECK(view->largest_from_slot);
    CHECK(view->ships_at_click);
    const auto ships = both_in_one_visit(classic);
    REQUIRE(ships.size() == 2);
    CHECK(ships[1].second != 0);  // the original builds the colony ship twice
}

// The ships of a Remake game get their numbers as its rules say, but the window is Classic's (docs/design/modes.md).
TEST_CASE(
    "build screen: Classic with a game of the Remake looks and acts as the original, the game keeps its ways (#2128)",
    "[app][commands]") {
    app::Session s = game(save::SidecarMode::modern, {}, false);
    s.program_mode = save::SidecarMode::classic;
    const auto view = app::read_build_view(s, 0);
    REQUIRE(view.has_value());
    CHECK(view->as_original);
    CHECK_FALSE(view->ships_at_click);
    s.program_mode = save::SidecarMode::modern;
    const auto remake = app::read_build_view(s, 0);
    REQUIRE(remake.has_value());
    CHECK_FALSE(remake->as_original);
    const auto classic = app::read_build_view(game(save::SidecarMode::classic, {}, false), 0);
    REQUIRE(classic.has_value());
    CHECK(classic->as_original);
    CHECK(classic->ships_at_click);
}

TEST_CASE("largest class: opening a build screen ends no undo, and an undo makes the design again (#1818)",
          "[app][commands][undo]") {
    app::Session s = game(save::SidecarMode::modern, {kNew}, false);
    s.comforts.undo_orders = true;
    s.undo.observe(s);
    const auto before = s.save;
    const Made start = slot_of(s);
    REQUIRE(app::issue_command(s, {.player = 0, .order = sim::SetTaxRate{.percent = 20}}).ok());
    s.undo.observe(s);
    REQUIRE(s.undo.size() == 1);
    (void)app::open_build_screen(s, 0);
    s.undo.observe(s);
    CHECK(s.undo.size() == 1);
    const Made shown = slot_of(s);
    CHECK(shown.slot != start.slot);  // the screen made the design
    CHECK(shown.seed == start.seed);  // from numbers of its own (#1972)
    REQUIRE(s.undo.take_back(s).has_value());
    const Made again = slot_of(s);
    CHECK(again.slot == shown.slot);  // from the same numbers
    CHECK(again.seed == shown.seed);
    CHECK(s.save != before);
}

TEST_CASE("largest class: the orders before an opened build screen are all taken back (#1818)",
          "[app][commands][undo]") {
    app::Session s = game(save::SidecarMode::modern, {kNew}, false);
    s.comforts.undo_orders = true;
    s.undo.observe(s);
    for (const std::uint8_t percent : {std::uint8_t{20}, std::uint8_t{30}}) {
        REQUIRE(app::issue_command(s, {.player = 0, .order = sim::SetTaxRate{.percent = percent}}).ok());
        s.undo.observe(s);
    }
    REQUIRE(s.undo.size() == 2);
    (void)app::open_build_screen(s, 0);
    s.undo.observe(s);
    CHECK(s.undo.size() == 2);
    REQUIRE(s.undo.take_back(s).has_value());
    s.undo.observe(s);
    CHECK(s.undo.size() == 1);
    REQUIRE(s.undo.take_back(s).has_value());
    s.undo.observe(s);
    CHECK(s.undo.size() == 0);
}

namespace {

save::Bytes bytes_of_game(const app::Session& s) {
    auto out = save::serialize_save(*s.save, "s.gam");
    REQUIRE(out.has_value());
    return std::move(*out);
}

// Opens the build screen `times` times, each with the numbers of another colony.
void look_through(app::Session& s, int times) {
    for (int n = 0; n < times; ++n) {
        s.shown_colony = static_cast<std::uint16_t>(n);
        (void)app::open_build_screen(s, 0);
        s.undo.observe(s);
    }
}

}  // namespace

TEST_CASE("largest class: looking through many colonies gives one order, and an undo one design (#2137)",
          "[app][commands][undo][replay]") {
    const fs::path data = test::make_galaxy_data("openmoo2-largest-class-many");
    // With and without the switches that keep the screen from calculating the colony at each opening.
    for (const std::vector<std::string>& options :
         {std::vector<std::string>{kNew},
          std::vector<std::string>{kNew, "fix.economy.job_memory", "fix.ui.list_put_back"}}) {
        app::Session s = game(save::SidecarMode::modern, options, false);
        s.comforts.undo_orders = true;
        s.comforts.replays = true;
        s.undo.observe(s);
        const auto tax = [&s](std::uint8_t percent) {
            REQUIRE(app::issue_command(s, {.player = 0, .order = sim::SetTaxRate{.percent = percent}}).ok());
            s.undo.observe(s);
        };
        tax(20);
        const std::size_t lines = s.journal.size();
        look_through(s, 1);
        REQUIRE(s.replay.record() != nullptr);
        const std::size_t entries = s.replay.record()->entries.size();
        const Made first = slot_of(s);
        look_through(s, 100);
        const Made last = slot_of(s);
        CHECK(last.slot != first.slot);  // the numbers count
        CHECK(s.journal.size() == lines + 1);
        CHECK(s.replay.record()->entries.size() <= entries + 1);
        // The same screen once more: the slot holds that design already.
        const auto save = s.save;
        const std::vector<std::string> journal = s.journal;
        s.shown_colony = 99;
        const auto r = app::issue_command(s, {.player = 0, .order = sim::OpenBuildScreen{.seed_colony = 99}});
        CHECK(r.ok());
        CHECK(s.save == save);
        CHECK(s.journal == journal);
        // Another order stands between: both designs stay given.
        tax(30);
        look_through(s, 5);
        CHECK(s.journal.size() == lines + 3);
        const Made now = slot_of(s);
        // One order back is one design more, whatever was looked at.
        for (int n = 0; n < 2; ++n) {
            const std::uint64_t revision = s.revision;
            REQUIRE(s.undo.take_back(s).has_value());
            CHECK(s.revision - revision <= 3);  // the step back, its calculation and the design
            CHECK(slot_of(s).slot == now.slot);
        }
        // The recording gives the same game.
        s.files = std::make_unique<content::DataFiles>(data);
        app::open_assets(s);
        const auto player = app::ReplayPlayer::open(s);
        INFO((player ? std::string{} : player.error()));
        REQUIRE(player.has_value());
        while ((*player)->step()) {
        }
        INFO((*player)->problem());
        CHECK((*player)->problem().empty());
        CHECK(bytes_of_game((*player)->session()) == bytes_of_game(s));
    }
}

// A round of the program that fails after one design has taken the place of another: the save made of the game before
// it holds a recording that gives that game (LastSave, #2137).
TEST_CASE("largest class: a mark behind a design that was replaced still gives its game (#2137)", "[app][replay]") {
    const fs::path data = test::make_galaxy_data("openmoo2-largest-class-mark");
    app::Session s = game(save::SidecarMode::modern, {kNew, "fix.economy.job_memory"}, false);
    s.comforts.replays = true;
    REQUIRE(app::issue_command(s, {.player = 0, .order = sim::SetTaxRate{.percent = 20}}).ok());
    look_through(s, 1);
    const auto first = s.save;
    const app::ReplayRecorder::Mark mark = s.replay.mark();
    look_through(s, 5);
    REQUIRE(bytes_of_game(s) != save::serialize_save(*first, "s.gam").value());
    const auto until_mark = app::parse_replay(s.replay.encode(s, *first, &mark));
    REQUIRE(until_mark.has_value());
    // The same by going back, as an undo does.
    s.save = first;
    s.replay.back_to(mark);
    const auto gone_back = app::parse_replay(s.replay.encode(s, *first));
    REQUIRE(gone_back.has_value());
    s.files = std::make_unique<content::DataFiles>(data);
    app::open_assets(s);
    for (const app::ReplayRecord& record : {until_mark->record, gone_back->record}) {
        const auto player = app::ReplayPlayer::open(s, record);
        INFO((player ? std::string{} : player.error()));
        REQUIRE(player.has_value());
        while ((*player)->step()) {
        }
        INFO((*player)->problem());
        CHECK((*player)->problem().empty());
        CHECK(bytes_of_game((*player)->session()) == bytes_of_game(s));
    }
}

// The design of a screen follows from the technologies and the numbers alone, never from what the slot held: only so
// may one take the place of the one before.
TEST_CASE("largest class: a design leaves nothing of the one before it (#2137)", "[app][commands]") {
    for (int seed = 0; seed < 60; ++seed) {
        const auto made = [seed](std::initializer_list<int> before) {
            app::Session s = game(save::SidecarMode::modern, {kNew}, false);
            for (const int n : before) {
                const auto colony = static_cast<std::uint16_t>(n);
                REQUIRE(
                    app::issue_command(s, {.player = 0, .order = sim::OpenBuildScreen{.seed_colony = colony}}).ok());
            }
            const auto colony = static_cast<std::uint16_t>(seed);
            REQUIRE(app::issue_command(s, {.player = 0, .order = sim::OpenBuildScreen{.seed_colony = colony}}).ok());
            return bytes_of_game(s);
        };
        CAPTURE(seed);
        CHECK(made({}) == made({seed + 1, 3 * seed + 7}));
    }
}

// How long an order back takes after a look at many colonies: openmoo2_tests "[.undo-perf]" (#2137).
TEST_CASE("largest class: an order back after 100 build screens, measured", "[.undo-perf]") {
    app::Session s = game(save::SidecarMode::modern, {kNew, "fix.economy.job_memory", "fix.ui.list_put_back"}, false);
    s.comforts.undo_orders = true;
    s.comforts.replays = true;
    s.undo.observe(s);
    REQUIRE(app::issue_command(s, {.player = 0, .order = sim::SetTaxRate{.percent = 20}}).ok());
    s.undo.observe(s);
    look_through(s, 100);
    const auto begin = std::chrono::steady_clock::now();
    REQUIRE(s.undo.take_back(s).has_value());
    const auto took = std::chrono::steady_clock::now() - begin;
    WARN("order back after 100 build screens: " << std::chrono::duration_cast<std::chrono::microseconds>(took).count()
                                                << " us, journal " << s.journal.size() << " lines");
}
