// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colonies list view from a crafted save (no game data): which colonies are listed, the planet names, the queue
// head, the turn count, BUY and the readout.
#include "openmoo2/save/colonies_list.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/player_marks.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/movement.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;

namespace {

// The classic rules from data/rules.
sim::EconomyRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::EconomyRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// Writes little-endian values into the save image.
void put16(save::Bytes& b, std::size_t at, std::uint16_t v) {
    b[at] = static_cast<std::uint8_t>(v & 0xFF);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8);
}
void put32(save::Bytes& b, std::size_t at, std::uint32_t v) {
    put16(b, at, static_cast<std::uint16_t>(v & 0xFFFF));
    put16(b, at + 2, static_cast<std::uint16_t>(v >> 16));
}

// Where a record starts in the save image.
std::size_t colony_at(std::size_t slot) {
    return save::kColonyOffset + slot * save::kColonySize;
}
std::size_t planet_at(std::size_t p) {
    return save::kPlanetOffset + p * save::kPlanetSize;
}
std::size_t star_at(std::size_t s) {
    return save::kStarOffset + s * save::kStarSize;
}
std::size_t player_at(std::size_t p) {
    return save::kPlayerOffset + p * save::kPlayerSize;
}

// Star 0 has planets 0, 1, 2 in the orbit slots 0, 2, 4 (so planet 2 is the third planet: "III"); star 1 has planet 3
// in slot 3. Colonies: slot 0 on planet 2 (queue head building 1), slot 1 an outpost, slot 2 of empire 1, slot 3 on
// planet 0 (queue head trade goods), slot 4 on planet 3 with a ship design in the queue.
save::Bytes crafted_save() {
    save::Bytes b = test::synthetic_galaxy_save_bytes(11);
    b[save::kDifficultyOffset] = 1;
    put16(b, 0x25B, 8);
    for (std::size_t c = 0; c < save::kColonySlots; ++c) {
        b[colony_at(c)] = 0xFF;
        put16(b, colony_at(c) + 2, 0xFFFF);
    }
    for (std::size_t p = 0; p < 6; ++p) {
        const std::size_t at = planet_at(p);
        put16(b, at, 0xFFFF);
        b[at + 2] = p < 3 ? 0 : 1;
        b[at + 3] = p == 0 ? 0 : (p == 1 ? 2 : (p == 2 ? 4 : 3));
        b[at + 4] = 3;   // kind: a planet
        b[at + 5] = 2;   // size
        b[at + 6] = 1;   // gravity
        b[at + 8] = 8;   // type
        b[at + 9] = 0;   // scenery
        b[at + 10] = 2;  // richness
    }
    for (std::size_t s = 0; s < 2; ++s) {
        for (std::size_t k = 0; k < 5; ++k) {
            put16(b, star_at(s) + 0x4A + 2 * k, 0xFFFF);
        }
        b[star_at(s) + 0x2A] = 0;
    }
    put16(b, star_at(0) + 0x4A, 0);
    put16(b, star_at(0) + 0x4A + 4, 1);
    put16(b, star_at(0) + 0x4A + 8, 2);
    put16(b, star_at(1) + 0x4A + 6, 3);
    for (std::size_t p = 0; p < 5; ++p) {
        b[player_at(p) + 0x25] = static_cast<std::uint8_t>(p + 1);  // race
        b[player_at(p) + 0x89F] = 0;
    }
    put32(b, player_at(0) + 0x32, 100);     // reserve
    put16(b, player_at(0) + 0xB2, 0xFFFD);  // income -3
    put16(b, player_at(0) + 0xA6, 7);
    put16(b, player_at(0) + 0x38, 2);
    put16(b, player_at(0) + 0xB0, 5);
    put16(b, player_at(0) + 0xAC, 9);
    // a design name at player 0 +0x326 + 99: the second design (queue code -51)
    const std::string design = "Boat";
    for (std::size_t i = 0; i < 99; ++i) {
        b[player_at(0) + 0x326 + 99 + i] = i < design.size() ? static_cast<std::uint8_t>(design[i]) : 0;
    }

    const auto colony = [&](std::size_t slot, std::uint8_t owner, std::uint16_t planet, std::uint8_t outpost,
                            std::int16_t queue) {
        const std::size_t at = colony_at(slot);
        std::fill_n(b.begin() + static_cast<std::ptrdiff_t>(at), save::kColonySize, std::uint8_t{0});
        b[at] = owner;
        put16(b, at + 2, planet);
        b[at + 6] = outpost;
        b[at + 0xA] = 2;
        put32(b, at + 0xC, 0x200);          // farmer, employed
        put32(b, at + 0x10, 0x200 | 0x80);  // worker, employed
        b[at + 0xE2] = 8;
        put16(b, at + 0x115, static_cast<std::uint16_t>(queue));
        put16(b, at + 0xE7, 4);
        put16(b, at + 0xE9, 6);
        b[at + 0xF0] = 1;
        put16(b, at + 0xEB, 3);
        put16(b, at + 0xED, 2);
        put16(b, planet_at(planet), static_cast<std::uint16_t>(slot));
    };
    colony(0, 0, 2, 0, 1);
    colony(1, 0, 1, 1, 1);
    colony(2, 1, 0, 0, 1);
    colony(3, 0, 0, 0, -2);
    colony(4, 0, 3, 0, -51);
    return b;
}

}  // namespace

TEST_CASE("colonies list: the planet's place among the star's planets gives the roman numeral", "[save][colonies]") {
    CHECK(save::roman_planet_number(1) == "I");
    CHECK(save::roman_planet_number(4) == "IV");
    CHECK(save::roman_planet_number(5) == "V");
    CHECK(save::roman_planet_number(6) == "6");
}

TEST_CASE("colonies list: only the viewer's colonies without the outpost byte are listed, in slot order",
          "[save][colonies]") {
    const save::Bytes bytes = crafted_save();
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    const auto view = save::to_colonies_list_view(*file, 0, classic_rules(), "crafted", {});
    REQUIRE(view);
    REQUIRE(view->rows.size() == 3);
    CHECK(view->rows[0].colony == 0);
    CHECK(view->rows[1].colony == 3);
    CHECK(view->rows[2].colony == 4);
    CHECK(view->rows[0].planet_name == "A III");
    CHECK(view->rows[1].planet_name == "A I");
    CHECK(view->rows[2].planet_name == "B I");
    CHECK(view->rows[0].view.pops.size() == 2);
    CHECK(view->rows[0].view.pops[1].job == 1);
    CHECK(view->empire.reserve == 100);
    CHECK(view->empire.income == -3);
    CHECK(view->empire.population == 7);
    CHECK(view->empire.freighters == 2);
    CHECK(view->empire.food == 5);
    CHECK(view->empire.research == 9);
}

TEST_CASE("colonies list: the sort keys, queue items and their names", "[save][colonies]") {
    const save::Bytes bytes = crafted_save();
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    const auto view = save::to_colonies_list_view(*file, 0, classic_rules(), "crafted", {});
    REQUIRE(view);
    const sim::ColoniesListRow& r0 = view->rows[0];
    CHECK(r0.population == 2);
    CHECK(r0.food == 4);
    CHECK(r0.industry == 6);
    CHECK(r0.science == 3);
    CHECK(r0.bc == 2);
    CHECK(r0.item == 1);
    CHECK(r0.item_label.empty());
    CHECK(r0.item_sort_type == static_cast<std::int16_t>(sim::kBuildingRules[1].cost + 10));
    CHECK(view->rows[1].item == -2);
    CHECK(view->rows[1].item_sort_type == -2);
    CHECK(view->rows[2].item == -51);
    CHECK(view->rows[2].item_label == "Boat");
}

TEST_CASE("colonies list: a ship in refit at the head of the queue (#273)", "[save][colonies]") {
    save::Bytes bytes = crafted_save();
    put16(bytes, colony_at(4) + 0x115, static_cast<std::uint16_t>(-100));  // ship record 0
    const std::size_t ship = save::kShipOffset;
    const std::string name = "Hull";
    for (std::size_t i = 0; i <= name.size(); ++i) {
        bytes[ship + i] = i < name.size() ? static_cast<std::uint8_t>(name[i]) : 0;
    }
    for (const std::uint8_t mode : {std::uint8_t{4}, std::uint8_t{0}}) {
        CAPTURE(mode);
        bytes[ship + 0x64] = mode;
        bytes[ship + 0x11] = 2;  // the kind: a transport
        const auto file = save::parse_save(bytes, "crafted");
        REQUIRE(file);
        const auto view = save::to_colonies_list_view(*file, 0, classic_rules(), "crafted", {});
        REQUIRE(view);
        CHECK(view->rows[2].item_label == "Hull");
        CHECK(view->rows[2].refit == (mode == 4));
        CHECK(view->rows[2].ship_kind == 2);
        CHECK(view->rows[0].ship_kind == 0);
        CHECK_FALSE(view->rows[0].refit);
    }
}

TEST_CASE("colonies list: turns to completion and the BUY state follow the original's rules", "[save][colonies]") {
    save::Bytes bytes = crafted_save();
    const sim::EconomyRules rules = classic_rules();
    const int cost = rules.building_cost[1];
    REQUIRE(cost > 0);
    const auto turns_of = [&](const save::Bytes& b) {
        const auto file = save::parse_save(b, "crafted");
        REQUIRE(file);
        const auto view = save::to_colonies_list_view(*file, 0, rules, "crafted", {});
        REQUIRE(view);
        return view->rows[0];
    };
    // progress 0, net industry 5 (6 - 1): ceil(cost / 5)
    const sim::ColoniesListRow fresh = turns_of(bytes);
    CHECK(fresh.turns == (cost + 4) / 5);
    CHECK_FALSE(fresh.buyable);  // 100 BC do not pay for the whole item
    // half paid: 2 BC per BC of the rest is affordable
    put16(bytes, colony_at(0) + 0x125, static_cast<std::uint16_t>(cost - 10));
    const sim::ColoniesListRow nearly = turns_of(bytes);
    CHECK(nearly.turns == 2);
    CHECK(nearly.buyable);
    // a blockade at the star ends it
    bytes[star_at(0) + 0x2A] = 1;
    const sim::ColoniesListRow blocked = turns_of(bytes);
    CHECK(blocked.blockaded);
    CHECK_FALSE(blocked.buyable);
    bytes[star_at(0) + 0x2A] = 0;
    // no net industry means never; a finished item needs 1 turn; BC paid this turn show 1 turn and the locked button
    put16(bytes, colony_at(0) + 0xE9, 1);
    put16(bytes, colony_at(0) + 0x125, static_cast<std::uint16_t>(cost - 10));
    CHECK(turns_of(bytes).turns == sim::kNoTurns);
    put16(bytes, colony_at(0) + 0x125, static_cast<std::uint16_t>(cost));
    CHECK(turns_of(bytes).turns == 1);
    put16(bytes, colony_at(0) + 0x125, 0);
    CHECK(turns_of(bytes).turns == sim::kNoTurns);
    put16(bytes, colony_at(0) + 0x12C, 5);
    const sim::ColoniesListRow bought = turns_of(bytes);
    CHECK(bought.turns == 1);
    CHECK(bought.bought);
    CHECK_FALSE(bought.buyable);
    // With the repair these 5 are left over from an item that is gone: they count for this one (#1180).
    put16(bytes, colony_at(0) + 0xE9, 6);
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    const auto options = sim::view_options_from({"fix.colony.bought_item_locked"});
    const auto left = save::to_colonies_list_view(*file, 0, rules, "crafted", options);
    REQUIRE(left);
    CHECK(left->rows[0].turns == (cost - 5 + 4) / 5);
    CHECK_FALSE(left->rows[0].bought);
    // The bought item itself is shown as ever.
    put16(bytes, colony_at(0) + 0x12C, static_cast<std::uint16_t>(cost));
    const auto paid = save::parse_save(bytes, "crafted");
    REQUIRE(paid);
    const auto whole = save::to_colonies_list_view(*paid, 0, rules, "crafted", options);
    REQUIRE(whole);
    CHECK(whole->rows[0].turns == 1);
    CHECK(whole->rows[0].bought);
}

TEST_CASE("colonists put back without a calculation leave the colony's sums without their work (#235)",
          "[save][colonies]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    save::Bytes bytes = crafted_save();
    constexpr std::size_t kSlot = 3, kPeople = 0x0A, kWork = 0x0C;
    constexpr std::uint32_t kWorker = 0x200U | (1U << 7);
    bytes[colony_at(kSlot) + kPeople] = 2;
    for (std::size_t k = 0; k < 2; ++k) {
        put32(bytes, colony_at(kSlot) + kWork + 4 * k, kWorker);
    }
    const auto game = save::parse_save(bytes, "s.gam");
    REQUIRE(game.has_value());
    const auto lifted = save::with_colonists_lifted(*game, *rules, 0, kSlot, 0, "s.gam");
    const auto back = save::with_colonists_put_back(*game, *rules, 0, kSlot, 0, "s.gam");
    REQUIRE(lifted.has_value());
    REQUIRE(back.has_value());
    const auto& people = back->colonies[kSlot].raw;
    CHECK(std::equal(people.begin() + kWork, people.begin() + kWork + 8, game->colonies[kSlot].raw.begin() + kWork));
    // Everything else is what the pick-up left.
    auto rest = people;
    std::copy_n(lifted->colonies[kSlot].raw.begin() + kWork, 8, rest.begin() + kWork);
    CHECK(rest == lifted->colonies[kSlot].raw);
    CHECK(rest != people);
    CHECK_FALSE(save::with_colonists_put_back(*game, *rules, 1, kSlot, 0, "s.gam").has_value());
    // The build screen calculates the colony: as if nobody had been picked up.
    auto stale = *back;
    constexpr std::size_t kIndustry = 0xE9;
    stale.colonies[kSlot].raw[kIndustry] ^= 0x15;
    const auto calculated = save::with_colony_calculated(stale, *rules, 0, kSlot, "s.gam");
    const auto untouched = save::with_colony_calculated(*game, *rules, 0, kSlot, "s.gam");
    REQUIRE(calculated.has_value());
    REQUIRE(untouched.has_value());
    CHECK(calculated->colonies[kSlot].raw == untouched->colonies[kSlot].raw);
    CHECK_FALSE(save::with_colony_calculated(*game, *rules, 1, kSlot, "s.gam").has_value());
}

TEST_CASE("colonies list: half units of food in the planet's note come with their switch only (#1705)",
          "[save][colonies]") {
    const save::Bytes bytes = crafted_save();
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    for (const bool on : {false, true}) {
        sim::ViewOptions options;
        options.planet_numbers = on;
        const auto view = save::to_colonies_list_view(*file, 0, classic_rules(), "crafted", options);
        REQUIRE(view);
        CHECK(view->half_food == on);
    }
}

TEST_CASE("colonies list: the icon rows split by the whole net value with their switch only (#2254)",
          "[save][colonies]") {
    const auto file = save::parse_save(crafted_save(), "crafted");
    REQUIRE(file);
    for (const bool on : {false, true}) {
        const auto options = sim::view_options_from(on ? std::vector<std::string>{"fix.popup.colony_numbers"}
                                                       : std::vector<std::string>{});
        CHECK(options.whole_net == on);
        const auto view = save::to_colonies_list_view(*file, 0, classic_rules(), "crafted", options);
        REQUIRE(view);
        REQUIRE_FALSE(view->rows.empty());
        for (const auto& row : view->rows) {
            CHECK(row.view.whole_net == on);
        }
    }
}

TEST_CASE("colonies list: a planet's note counts the viewer's race as the facts box does, with its switch (#1705)",
          "[save][colonies]") {
    constexpr std::uint16_t kPlanet = 2;  // of colony 0, which has no building
    for (const int pick : {-1, 0, 1, 2}) {
        save::Bytes bytes = crafted_save();
        bytes[planet_at(kPlanet) + 0x0B] = 2;  // food of the planet
        bytes[colony_at(0) + 0xDD] = 4;        // the same in halves; industry and research as the economy writes them
        bytes[colony_at(0) + 0xDE] = 3;
        bytes[colony_at(0) + 0xDF] = 3;
        bytes[player_at(0) + 0x8AB] = 0;  // no water race: this world would count as a better one
        for (std::size_t kind = 0; kind < 3; ++kind) {
            bytes[player_at(0) + save::kPlayerFoodPickOffset + kind] = static_cast<std::uint8_t>(pick);
        }
        const auto file = save::parse_save(bytes, "crafted");
        REQUIRE(file);
        const auto note = [&](const sim::ViewOptions& options) {
            const auto view = save::to_colonies_list_view(*file, 0, classic_rules(), "crafted", options);
            REQUIRE(view);
            return view->rows[0].summary;
        };
        INFO("pick " << pick);
        CHECK(note({}).food_x2 == 4);  // the colony's byte, which knows no race
        sim::ViewOptions options;
        options.planet_numbers = true;
        const sim::PlanetNote fixed = note(options);
        const auto facts = save::to_planet_facts(*file, 0, kPlanet, classic_rules(), "crafted", options);
        REQUIRE(facts);
        CHECK(fixed.food_x2 == 4 + pick);  // odd with half a unit
        CHECK(fixed.food_x2 == facts->prospects.food_x2);
        CHECK(fixed.industry == facts->prospects.industry);
        CHECK(fixed.research == facts->prospects.research);
    }
}

TEST_CASE("colonies list: a viewer outside the players is an error", "[save][colonies]") {
    const save::Bytes bytes = crafted_save();
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    const auto view = save::to_colonies_list_view(*file, 7, classic_rules(), "crafted", {});
    REQUIRE_FALSE(view);
    CHECK(view.error().message.find("viewer 7") != std::string::npos);
}

TEST_CASE("colonies list: the distance of a colony is measured from the capital's star (#436)", "[save][colonies]") {
    const save::Bytes bytes = crafted_save();
    auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    file->stars[0].x = 30;
    file->stars[0].y = 30;
    file->stars[1].x = 330;
    file->stars[1].y = 30;
    const auto distances = [&](std::uint8_t capital) {
        file->players[0].raw[0x29] = capital;  // planet number of the capital
        file->players[0].raw[0x2A] = 0;
        const auto view = save::to_colonies_list_view(*file, 0, classic_rules(), "crafted", {});
        REQUIRE(view);
        std::vector<int> out;
        for (const sim::ColoniesListRow& row : view->rows) {
            out.push_back(row.distance);
        }
        return out;
    };
    // Rows: a colony at star 0, one at star 0, one at star 1.
    const int apart = sim::Movement::parsecs_between(30, 30, 330, 30);
    REQUIRE(apart > 0);
    CHECK(distances(0) == std::vector<int>{0, 0, apart});
    CHECK(distances(3) == std::vector<int>{apart, apart, 0});
    // Without a capital nothing is nearer than anything else.
    file->players[0].raw[0x2A] = 0xFF;
    file->players[0].raw[0x29] = 0xFF;
    const auto view = save::to_colonies_list_view(*file, 0, classic_rules(), "crafted", {});
    REQUIRE(view);
    for (const sim::ColoniesListRow& row : view->rows) {
        CHECK(row.distance == 0);
    }
}

TEST_CASE("colonies list: a colony on a planet of a star that does not exist is refused, not read past the stars",
          "[save][colonies]") {
    save::Bytes b = crafted_save();
    b[planet_at(2) + 2] = 200;  // planet 2 holds a colony of the viewer; the table has 72 stars
    const auto damaged = save::parse_save(b, "damaged.gam");
    REQUIRE(damaged.has_value());
    const auto view = save::to_colonies_list_view(*damaged, 0, classic_rules(), "damaged.gam", {});
    REQUIRE_FALSE(view.has_value());
    CHECK(view.error().message.find("star 200") != std::string::npos);
}

TEST_CASE("colonies list: a star of the small map leads to the colony opened last there (#1478)", "[save][colonies]") {
    // Star 0: planet 0 (orbit 0, colony 3), planet 1 (orbit 2, outpost), planet 2 (orbit 4, colony 0). Star 1: planet 3
    // (orbit 3, colony 4). The orbits are numbers of other planets, too.
    const auto colonies = [](const save::SaveFile& file, sim::PlayerId viewer) {
        const auto view = save::to_colonies_list_view(file, viewer, classic_rules(), "crafted", {});
        REQUIRE(view);
        return std::pair{view->stars.at(0).colony, view->stars.at(1).colony};
    };
    auto file = save::parse_save(crafted_save(), "crafted");
    REQUIRE(file);
    for (std::size_t s = 0; s < 2; ++s) {
        for (std::size_t e = 0; e < 8; ++e) {
            sim::set_empire_u8(file->stars[s].raw, 0x17, e, 0xFF);
        }
    }
    CHECK(colonies(*file, 0) == std::pair{0, 4});  // nothing opened yet: the last orbit
    save::note_colony_opened(*file, 3, 0);
    save::note_colony_opened(*file, 4, 0);
    CHECK(colonies(*file, 0) == std::pair{3, 4});
    sim::set_empire_u8(file->stars[1].raw, 0x17, 0, 0);  // no planet there any more: not planet 0 of star 0
    CHECK(colonies(*file, 0) == std::pair{3, 4});
    sim::set_empire_u8(file->stars[0].raw, 0x17, 0, 2);  // the outpost, which has no line in the list
    CHECK(colonies(*file, 0) == std::pair{0, 4});
    // Another empire at the same computer: its own colony, and nothing where it has none.
    for (const std::size_t c : {std::size_t{0}, std::size_t{3}}) {
        file->colonies[c].owner = 1;
        file->colonies[c].raw[0] = 1;
    }
    save::note_colony_opened(*file, 3, 1);
    CHECK(colonies(*file, 1) == std::pair{3, sim::kMapStarKeepsColony});
    CHECK(colonies(*file, 0) == std::pair{sim::kMapStarKeepsColony, 4});
}

TEST_CASE("colonies list: the small map names only the stars the viewer knows (#1475)", "[save][colonies]") {
    auto file = save::parse_save(crafted_save(), "crafted");
    REQUIRE(file);
    constexpr std::size_t kLoreByte = 0xE75;
    for (std::size_t p = 0; p < 2; ++p) {
        file->players[p].raw[kLoreByte] = 0;
        file->players[p].raw[0x8BA] = 0;
    }
    // Star 5 has no colony; only empire 1 has been there.
    save::Star& far = file->stars[5];
    far.orbit.fill(0xFFFF);
    far.raw[save::kStarExploredOffset] = 1U << 1;
    const auto star = [&file](sim::PlayerId viewer) {
        const auto view = save::to_colonies_list_view(*file, viewer, classic_rules(), "crafted", {});
        REQUIRE(view);
        return view->stars.at(5);
    };
    REQUIRE_FALSE(far.name.empty());
    CHECK_FALSE(star(0).known);
    CHECK(star(0).name.empty());
    CHECK(star(1).known);
    CHECK(star(1).name == far.name);
    CHECK_FALSE(star(0).known);           // sitting down again shows nothing of what the other one knows
    file->players[0].raw[kLoreByte] = 1;  // a leader who knows the galaxy
    CHECK(star(0).name == far.name);
}

TEST_CASE("colonists in hand are found again when the list of the people is mixed (#1473)", "[save][colonies]") {
    auto file = save::parse_save(crafted_save(), "crafted");
    REQUIRE(file);
    save::Colony& home = file->colonies[0];
    constexpr std::uint32_t kFarmer = 0x200, kWorker = 0x280, kScientist = 0x300;
    const auto live = [&home](const std::vector<std::uint32_t>& people) {
        home.raw[0xA] = static_cast<std::uint8_t>(people.size());
        for (std::size_t k = 0; k < people.size(); ++k) {
            home.raw[0xC + 4 * k] = static_cast<std::uint8_t>(people[k] & 0xFF);
            home.raw[0xD + 4 * k] = static_cast<std::uint8_t>(people[k] >> 8);
        }
    };
    live({kWorker, kFarmer, kWorker, kWorker, kScientist});
    CHECK(save::colonists_like(*file, 0, 1, kWorker) == 2);
    CHECK(save::last_colonists_like(*file, 0, kWorker, 2) == 2);  // as picked up at place 2
    CHECK(save::last_colonists_like(*file, 0, kFarmer, 1) == 1);
    live({kFarmer, kWorker, kWorker, kScientist, kWorker});
    CHECK(save::last_colonists_like(*file, 0, kWorker, 2) == 2);
    CHECK(save::last_colonists_like(*file, 0, kFarmer, 1) == 0);  // before its old place
    live({kScientist, kWorker});
    CHECK(save::last_colonists_like(*file, 0, kWorker, 2) == 1);  // one of the two is left
    CHECK_FALSE(save::last_colonists_like(*file, 0, kFarmer, 1));
    CHECK_FALSE(save::last_colonists_like(*file, 0, kWorker, 0));
}

TEST_CASE("colonies list: at a blackout a bought item gets nowhere with fix.ui.build_time (#2204)",
          "[save][colonies]") {
    save::Bytes bytes = crafted_save();
    const sim::EconomyRules rules = classic_rules();
    put16(bytes, colony_at(0) + 0x12C, 5);  // bought this turn
    constexpr std::size_t kBlackout = 25;
    const std::size_t event = save::kEventOffset + kBlackout * 9;
    bytes[event + 1] = 4;        // runs
    put16(bytes, event + 3, 0);  // at star 0, where colony 0 lies
    const auto row_with = [&](const sim::ViewOptions& options) {
        const auto file = save::parse_save(bytes, "crafted");
        REQUIRE(file);
        const auto view = save::to_colonies_list_view(*file, 0, rules, "crafted", options);
        REQUIRE(view);
        return view->rows[0];
    };
    CHECK(row_with({}).turns == 1);  // the original
    sim::ViewOptions fixed = sim::view_options_from({"fix.ui.build_time"});
    CHECK(row_with(fixed).turns == sim::kNoTurns);
    CHECK_FALSE(row_with(fixed).shows_turns());
    CHECK(row_with(fixed).bought);  // the purchase stays
    fixed.long_turns = true;
    CHECK(row_with(fixed).turns == sim::kStalledTurns);
    CHECK_FALSE(row_with(fixed).shows_turns());
    bytes[event + 1] = 0;  // the blackout is over
    CHECK(row_with(fixed).turns == 1);
}

TEST_CASE("colonies list: the Remake marks a stalled colony behind every turn count (#2205)", "[save][colonies]") {
    save::Bytes bytes = crafted_save();
    const sim::EconomyRules rules = classic_rules();
    put16(bytes, colony_at(0) + 0xE9, 1);  // industry 1, upkeep 1: nothing left
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    sim::ViewOptions options;
    const auto original = save::to_colonies_list_view(*file, 0, rules, "crafted", options);
    REQUIRE(original);
    CHECK(original->rows[0].turns == sim::kNoTurns);
    options.long_turns = true;
    const auto remake = save::to_colonies_list_view(*file, 0, rules, "crafted", options);
    REQUIRE(remake);
    CHECK(remake->rows[0].turns == sim::kStalledTurns);
    CHECK_FALSE(remake->rows[0].shows_turns());
}
