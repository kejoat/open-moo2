// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The original's function keys on the map of Classic (docs/re/galaxy-map.md "Keys"): one goal for all relocations.
// No game data.
#include "../../src/app/src/original_map_keys.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

#include "../save/synthetic_save.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/empire_fields.hpp"

using namespace openmoo2;

namespace {

constexpr std::size_t kClass = 0x16;       // star record: its class
constexpr std::size_t kLanes = 0x1F;       // the stars that lie behind a black hole, a bit each
constexpr std::size_t kVisited = 0x33;     // one bit for each empire
constexpr std::size_t kRelocation = 0x54;  // the goal of each empire's new ships, a word each

// Stars 0 and 1 send the viewer's new ships to star 2; star 3 is unexplored, all others he has seen.
std::shared_ptr<const save::SaveFile> game() {
    save::Bytes b = test::loadable_galaxy_save_bytes();
    for (std::size_t s = 0; s < 4; ++s) {
        const std::size_t at = save::kStarOffset + s * save::kStarSize;
        b[at + kClass] = 1;
        b[at + kVisited] = s == 3 ? 0 : 1;
        std::fill_n(b.begin() + static_cast<std::ptrdiff_t>(at + kLanes), 9, std::uint8_t{0});
        if (s < 2) {
            b[at + kRelocation] = 2;
            b[at + kRelocation + 1] = 0;
        }
    }
    b[save::kDifficultyOffset] = 1;
    b[0x25B] = 0;  // no colonies
    b[0x25C] = 0;
    b[save::kPlayerOffset + 0x24] = 0;   // he is in the game
    b[save::kPlayerOffset + 0x8BA] = 0;  // neither the race nor an officer knows the galaxy
    b[save::kPlayerOffset + 0xE75] = 0;
    auto parsed = save::parse_save(b, "s.gam");
    REQUIRE(parsed.has_value());
    return std::make_shared<const save::SaveFile>(std::move(*parsed));
}

}  // namespace

TEST_CASE("map keys: F4 sends no relocation to an unexplored star with the repair (#867)", "[app][map]") {
    auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto shared = std::make_shared<const content::GameRules>(std::move(*rules));
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        app::Session session;
        session.rules = shared;
        session.save = game();
        session.viewer = 0;
        session.sidecar.emplace();
        if (repaired) {
            session.sidecar->options = {"fix.ui.relocate_unexplored"};
        }
        const auto goal = [&](std::size_t star) {
            return sim::empire_u16(session.save->stars[star].raw, kRelocation, 0);
        };
        const auto taken = app::issue_command(session, {.player = 0, .order = sim::RelocateShips{.from = 0, .to = 2}});
        INFO(taken.message);
        REQUIRE(taken.ok());
        const auto keys = app::original_map_keys(session);
        REQUIRE(keys.relocation_count() == 2);
        REQUIRE(goal(0) == 2);
        keys.relocate_all(3);
        CHECK(goal(0) == (repaired ? 2 : 3));
        CHECK(goal(1) == (repaired ? 2 : 3));
        keys.relocate_all(1);  // a star he knows: both ways take it
        CHECK(goal(0) == 1);
        CHECK(goal(1) == 1);
        CHECK(keys.relocation_count() == 2);
    }
}
