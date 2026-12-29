// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sums of the player record that the galaxy map shows (save/map_values.hpp), on a synthetic save.
#include "openmoo2/save/map_values.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;

namespace {

// A synthetic save with few stars.
save::SaveFile small_save() {
    save::Bytes b = test::synthetic_galaxy_save_bytes();
    const auto put16 = [&](std::size_t off, std::uint16_t v) {
        b[off] = static_cast<std::uint8_t>(v & 0xFF);
        b[off + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    const std::size_t p = save::kPlayerOffset + save::kPlayerSize;  // empire 1
    for (std::size_t k = 0; k < save::kPlayerSize; ++k) {
        b[p + k] = 0;
    }
    b[0x102] = 1;  // the difficulty and the colony count of the header
    put16(0x25B, 0);
    b[p + 0x31] = 30;  // the tax rate
    put16(p + 0x32, 0xFB2E);
    put16(p + 0x34, 0xFFFF);  // treasury -1234
    put16(p + 0x36, 12);
    put16(p + 0x38, 0xFFFD);
    put16(p + 0x40, 2);  // settlers on their way, five freighters each
    put16(p + 0x3A, 7);
    put16(p + 0x3C, 9);
    put16(p + 0xAC, 99);
    put16(p + 0xB0, 0xFFF5);
    put16(p + 0xB2, 222);
    auto save = save::parse_save(b);
    REQUIRE(save);
    return *save;
}

}  // namespace

TEST_CASE("map values: the sums of the player record", "[save][galaxy][values]") {
    const auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules);
    save::SaveFile save = small_save();
    const auto v = save::to_map_values(save, 1, rules->research, "t");
    REQUIRE(v);
    CHECK(v->treasury == -1234);
    CHECK(v->income == 222);
    CHECK(v->tax_rate == 30);
    CHECK_FALSE(v->show_tax_rate);  // only the Remake's setting shows it (#701)
    CHECK(v->command_points == 7);
    CHECK(v->command_used == 9);
    CHECK(v->food == -11);
    CHECK(v->freighters == 12);
    CHECK(v->freighters_free == -3);
    CHECK(v->freighters_to_scrap == 2);
    CHECK(v->research == 99);
    CHECK_FALSE(v->has_target);
    CHECK_FALSE(v->research_pending);

    // A target: the estimate and the chance follow the points per turn.
    save.players[1].raw[0x321] = 1;
    const auto target = save::to_map_values(save, 1, rules->research, "t");
    REQUIRE(target);
    CHECK(target->has_target);
    CHECK(target->research_turns > 0);
    save.players[1].raw[0xAC] = 0;
    const auto none = save::to_map_values(save, 1, rules->research, "t");
    REQUIRE(none);
    CHECK(none->research_turns < 0);
    CHECK(none->research_chance == 0);

    const auto bad = save::to_map_values(save, 7, rules->research, "t");
    REQUIRE_FALSE(bad);
    CHECK(bad.error().code == save::SaveErrorCode::count_out_of_range);
}
