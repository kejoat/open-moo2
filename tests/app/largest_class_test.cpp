// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The largest ship class of a human in a game with simple battles (#834, #1031). A game of the Remake that runs already
// and does not know the switch keeps exactly what it had: opening the build screen changes nothing and draws nothing,
// and the order takes the design as it stands in the sixth slot. Only Classic makes the original's design there.
// Hand-made game without data.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../save/synthetic_save.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"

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

TEST_CASE("largest class: a running game of the Remake without the switch keeps what it had (#834, #1031)",
          "[app][commands]") {
    for (const bool colony_ship : {false, true}) {  // the old fault stays as well: the slot is taken as it is
        INFO("colony ship " << colony_ship);
        app::Session s = game(save::SidecarMode::modern, {}, colony_ship);
        const Made before = slot_of(s);
        const Made after = ordered(s);
        CHECK(after.slot == before.slot);
        CHECK(after.seed == before.seed);
        CHECK(after.ship == behind_name(before.slot));
    }
}

TEST_CASE(
    "largest class: the switch gives the simple design, Classic makes the original's at the opening (#834, #1031)",
    "[app][commands]") {
    app::Session fixed = game(save::SidecarMode::modern, {kSwitch}, true);
    const Made start = slot_of(fixed);
    const Made simple = ordered(fixed);
    CHECK(simple.seed == start.seed);
    CHECK(simple.ship.at(0) == 5);  // hull class
    CHECK(simple.ship.at(1) == 0);  // a warship
    app::Session classic = game(save::SidecarMode::classic, {}, true);
    const Made original = ordered(classic);
    CHECK(original.seed == start.seed);  // it draws from numbers of its own (#1972)
    CHECK(original.ship.at(0) == 5);
    CHECK(original.ship.at(1) == 0);
    CHECK(original.ship == behind_name(original.slot));
    CHECK(original.ship != simple.ship);
}
