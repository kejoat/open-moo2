// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The planets list view from a crafted save (no game data): which planets are listed, the names, the restriction flags,
// the gravity penalty and the star map (docs/re/planets-list.md).
#include "openmoo2/save/planets_list.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/fleet_panel.hpp"
#include "openmoo2/save/fleets.hpp"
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

// Writes a little-endian value into the save image.
void put16(save::Bytes& b, std::size_t at, std::uint16_t v) {
    b[at] = static_cast<std::uint8_t>(v & 0xFF);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8);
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

// Stars 0 (visited by empire 0, colonised by it), 1 (visited, near star 0), 2 (not visited, far), 6 (a black hole,
// visited). Planets: 0 and 1 at star 0 (1 holds an outpost of empire 0), 2 a gas giant at star 1, 3 and 4 at star 1
// (4 holds a colony of empire 1), 5 at star 2, 6 at star 6.
save::Bytes crafted_save() {
    save::Bytes b = test::synthetic_galaxy_save_bytes(11);
    b[save::kDifficultyOffset] = 1;
    put16(b, save::kPlanetCountOffset, 7);
    put16(b, save::kPlayerCountOffset, 3);
    for (std::size_t s = 0; s < 72; ++s) {
        for (std::size_t k = 0; k < 5; ++k) {
            put16(b, star_at(s) + 0x4A + 2 * k, 0xFFFF);
        }
        b[star_at(s) + 0x14] = 0xFF;  // no home star mark
        b[star_at(s) + 0x28] = 0;
        b[star_at(s) + 0x29] = 0xFF;
        b[star_at(s) + 0x33] = 0;
        b[star_at(s) + 0x38] = 0;
        for (std::size_t k = 0x1F; k <= 0x27; ++k) {
            b[star_at(s) + k] = 0;
        }
    }
    const auto place = [&](std::size_t p, std::size_t star, std::size_t slot, std::uint8_t kind) {
        const std::size_t at = planet_at(p);
        put16(b, at, 0xFFFF);
        b[at + 2] = static_cast<std::uint8_t>(star);
        b[at + 3] = static_cast<std::uint8_t>(slot);
        b[at + 4] = kind;
        b[at + 5] = 2;    // size
        b[at + 6] = 1;    // gravity
        b[at + 8] = 4;    // type
        b[at + 0xA] = 2;  // richness
        b[at + 0xB] = 1;  // food
        b[at + 0xF] = 0;
        put16(b, star_at(star) + 0x4A + 2 * slot, static_cast<std::uint16_t>(p));
    };
    place(0, 0, 0, 3);
    place(1, 0, 1, 3);
    place(2, 1, 0, 2);
    place(3, 1, 1, 3);
    place(4, 1, 3, 3);
    place(5, 2, 0, 3);
    place(6, 6, 0, 3);
    b[planet_at(3) + 6] = 0;  // light gravity
    b[star_at(0) + 0x33] = 1;
    b[star_at(1) + 0x33] = 3;  // explored by empires 0 and 1
    b[star_at(6) + 0x33] = 1;
    b[star_at(0) + 0x38] = 1;  // empire 0 has a colony at star 0
    b[star_at(1) + 0x38] = 2;  // empire 1 at star 1
    for (std::size_t c = 0; c < save::kColonySlots; ++c) {
        b[colony_at(c)] = 0xFF;
        put16(b, colony_at(c) + 2, 0xFFFF);
    }
    const auto colony = [&](std::size_t slot, std::uint8_t owner, std::uint16_t planet, std::uint8_t outpost) {
        const std::size_t at = colony_at(slot);
        std::fill_n(b.begin() + static_cast<std::ptrdiff_t>(at), save::kColonySize, std::uint8_t{0});
        b[at] = owner;
        put16(b, at + 2, planet);
        b[at + 6] = outpost;
        put16(b, planet_at(planet), static_cast<std::uint16_t>(slot));
    };
    colony(0, 0, 1, 1);
    colony(1, 1, 4, 0);
    put16(b, 0x25B, 2);
    for (std::size_t s = 0; s < save::kShipSlots; ++s) {
        b[save::kShipOffset + s * save::kShipSize + 0x64] = 5;  // free slot
    }
    for (std::size_t p = 0; p < 3; ++p) {
        b[player_at(p) + 0x26] = static_cast<std::uint8_t>(p);
        b[player_at(p) + 0x8A9] = 0;
        b[player_at(p) + 0x8AA] = 0;
        b[player_at(p) + 0x8BA] = 0;
        b[player_at(p) + 0xE75] = 0;
        put16(b, player_at(p) + 0x324, 4);
        b[player_at(p) + 0x15] = 'R';
        b[player_at(p) + 0x16] = static_cast<std::uint8_t>('0' + p);
        b[player_at(p) + 0x17] = 0;
        for (std::size_t o = 0; o < 8; ++o) {
            b[player_at(p) + 0x627 + o] = 0;
        }
    }
    return b;
}

// The planets list view of that image for one player.
sim::PlanetsListView view_of(const save::Bytes& bytes, sim::PlayerId viewer = 0, const sim::ViewOptions& options = {}) {
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    auto view = save::to_planets_list_view(*file, viewer, classic_rules(), "crafted", options);
    if (!view) {
        FAIL(view.error().message);
    }
    return *view;
}

// The listed entry of a planet, or nullptr.
const sim::PlanetsListPlanet* find(const sim::PlanetsListView& v, std::uint16_t planet) {
    const auto it = std::find_if(v.planets.begin(), v.planets.end(),
                                 [&](const sim::PlanetsListPlanet& p) { return p.planet == planet; });
    return it == v.planets.end() ? nullptr : &*it;
}

}  // namespace

TEST_CASE("planets list: the gravity penalty follows the race's gravity pick", "[save][planets]") {
    // light gravity race, heavy gravity race, gravity: 0 low, 1 normal, 2 heavy
    CHECK(save::gravity_penalty(false, false, 0, false) == 25);
    CHECK(save::gravity_penalty(false, false, 1, false) == 0);
    CHECK(save::gravity_penalty(false, false, 2, false) == 50);
    CHECK(save::gravity_penalty(true, false, 0, false) == 0);
    CHECK(save::gravity_penalty(true, false, 1, false) == 25);
    CHECK(save::gravity_penalty(true, false, 2, false) == 50);
    CHECK(save::gravity_penalty(false, true, 0, false) == 50);
    CHECK(save::gravity_penalty(false, true, 1, false) == 0);
    CHECK(save::gravity_penalty(false, true, 2, false) == 0);
    // The original doubles one penalty; the economy takes 25 (#850).
    for (int gravity = 0; gravity < 3; ++gravity) {
        CHECK(save::gravity_penalty(false, true, gravity, true) == (gravity == 0 ? 25 : 0));
        CHECK(save::gravity_penalty(true, false, gravity, true) == save::gravity_penalty(true, false, gravity, false));
        CHECK(save::gravity_penalty(false, false, gravity, true) ==
              save::gravity_penalty(false, false, gravity, false));
    }
}

TEST_CASE("planets list: only explored planets that are neither the viewer's nor an outpost are listed",
          "[save][planets]") {
    const sim::PlanetsListView v = view_of(crafted_save());
    // 0 listed; 1 is an outpost; 2 a gas giant; 3, 4 listed; 5 at an unexplored star; 6 at a black hole.
    std::vector<std::uint16_t> numbers;
    for (const auto& p : v.planets) {
        numbers.push_back(p.planet);
    }
    CHECK(numbers == std::vector<std::uint16_t>{0, 3, 4});
}

TEST_CASE("planets list: names, penalty, colony owner and the restriction flags", "[save][planets]") {
    const sim::PlanetsListView v = view_of(crafted_save());
    const auto* p0 = find(v, 0);
    const auto* p3 = find(v, 3);
    const auto* p4 = find(v, 4);
    REQUIRE((p0 && p3 && p4));
    CHECK(p0->name == "A I");
    CHECK(p3->name == "B II");  // the second of the star's planets (orbit slots 0 and 1 are taken)
    CHECK(p4->name == "B III");
    CHECK(p3->gravity_penalty == 25);  // a normal race on a light gravity planet
    CHECK(p0->gravity_penalty == 0);
    CHECK(p4->colony_owner == 1);
    CHECK(p4->colony_label == "R1");
    CHECK(p0->colony_owner == sim::kNoColonyOwner);
    CHECK(p4->enemy_present);  // the other empire's colony is at the star
    CHECK_FALSE(p0->enemy_present);
    CHECK(p0->in_range);       // empire 0 colonised the star
    CHECK(p3->in_range);       // star 1 lies 120 units from star 0: within 6 parsecs (180 units)
    CHECK(p0->minerals == 3);  // richness 2 of the economy table (1 2 3 5 8)
}

TEST_CASE("planets list: the extended range is 3/2 of the ship range, lanes near black holes are blocked",
          "[save][planets]") {
    save::Bytes bytes = crafted_save();
    put16(bytes, player_at(0) + 0x324, 2);  // 3 parsecs = 90 units: star 1 (120 units away) is out of range
    CHECK_FALSE(find(view_of(bytes), 3)->in_range);
    put16(bytes, player_at(0) + 0x324, 4);
    CHECK(find(view_of(bytes), 3)->in_range);
    bytes[star_at(0) + 0x1F] |= 2;  // the lane from star 0 to star 1 is blocked
    CHECK_FALSE(find(view_of(bytes), 3)->in_range);
}

TEST_CASE("planets list: a hired lore officer or the all_seeing pick shows every star except black holes",
          "[save][planets]") {
    save::Bytes bytes = crafted_save();
    bytes[player_at(0) + 0xE75] = 1;
    const sim::PlanetsListView v = view_of(bytes);
    CHECK(find(v, 5) != nullptr);
    CHECK(find(v, 6) == nullptr);
}

TEST_CASE("planets list: the star map marks home stars, brown stars and black holes", "[save][planets]") {
    save::Bytes bytes = crafted_save();
    // The marks come from the colonies, not from the stored byte (#155): a colony of empire 1 at star 1 shows only when
    // the viewer knows empire 1; the stale bytes below (star 0 none, star 2 empire 1) change nothing.
    bytes[star_at(2) + 0x14] = 1;
    bytes[star_at(0) + 0x14] = 0xFF;
    bytes[player_at(0) + 0x584 + 1] = 0;
    sim::PlanetsListView v = view_of(bytes);
    REQUIRE(v.stars.size() == 36);
    CHECK(v.stars[0].marker == 0);  // the viewer's own colony (colour 0)
    CHECK(v.stars[0].home_colour == 0);
    CHECK(v.stars[2].marker != 1);  // stale stored byte ignored
    CHECK(v.stars[2].home_colour == -1);
    CHECK(v.stars[1].home_colour == -1);  // empire 1 not known to the viewer
    bytes[player_at(0) + 0x584 + 1] = 1;  // contact with empire 1
    v = view_of(bytes);
    CHECK(v.stars[1].marker == 1);
    CHECK(v.stars[1].home_colour == 1);
    CHECK(v.stars[6].marker == 10);  // class 6
    CHECK(v.stars[6].black_hole);
    CHECK(v.stars[5].marker == 8);  // class 5
    CHECK(v.stars[0].explored);
    CHECK_FALSE(v.stars[2].explored);
    CHECK(v.map_scale == 15);
}

TEST_CASE("planets list: the ships stand in the order of the original's ship stacks (#1001)", "[save][planets]") {
    save::Bytes b = crafted_save();
    const auto ship = [&](std::size_t slot, std::uint8_t kind, std::uint16_t star, std::uint16_t x) {
        const std::size_t at = save::kShipOffset + slot * save::kShipSize;
        std::fill_n(b.begin() + static_cast<std::ptrdiff_t>(at), save::kShipSize, std::uint8_t{0});
        b[at] = 'S';
        b[at + 0x11] = kind;
        put16(b, at + 0x65, star);
        put16(b, at + 0x67, x);
    };
    ship(0, 0, 0, 10);  // a warship at star 0 makes that place the first one
    ship(1, 4, 1, 50);  // an outpost ship at star 1
    ship(2, 4, 0, 10);  // at star 0 an outpost ship before a colony ship in the table
    ship(3, 1, 0, 10);
    ship(4, 1, 1, 50);
    const auto slots = [&] {
        std::vector<int> out;
        for (const sim::PlanetsListShip& s : view_of(b).ships) {
            out.push_back(s.slot);
        }
        return out;
    };
    CHECK(slots() == std::vector<int>{3, 2, 4, 1});
}

TEST_CASE("planets list: the hyperspace flux stops every trip but those of a race that flies through it (#1003)",
          "[save][planets]") {
    save::Bytes b = crafted_save();
    const std::size_t at = save::kShipOffset;
    std::fill_n(b.begin() + static_cast<std::ptrdiff_t>(at), save::kShipSize, std::uint8_t{0});
    b[at] = 'S';
    b[at + 0x11] = 1;  // a colony ship in orbit of star 0
    b[player_at(0) + 0x8BC] = 1;
    const sim::PlanetsListView fast_quiet = view_of(b);
    b[player_at(0) + 0x8BC] = 0;  // the trait of ships that fly through the flux: not this race
    const sim::PlanetsListView quiet = view_of(b);
    REQUIRE(quiet.ships.size() == 1);
    REQUIRE(quiet.ships[0].eta[0] != 255);
    CHECK_FALSE(quiet.hyperspace_flux);
    b[save::kEventOffset + 9 * 9 + 1] = 4;  // event slot 9 runs
    const sim::PlanetsListView held = view_of(b);
    CHECK(held.hyperspace_flux);
    CHECK(held.ships[0].free);
    CHECK(std::ranges::all_of(held.ships[0].eta, [](std::uint8_t turns) { return turns == 255; }));
    b[player_at(0) + 0x8BC] = 1;
    sim::PlanetsListView fast = view_of(b);
    CHECK(fast.hyperspace_flux);  // the original darkens its buttons all the same
    CHECK(fast.ships[0].eta[0] != 255);
    CHECK(fast.ships[0].eta == fast_quiet.ships[0].eta);
    sim::offer_fast_ships(fast);  // the Remake offers them
    CHECK_FALSE(fast.hyperspace_flux);
    sim::PlanetsListView slow = held;
    sim::offer_fast_ships(slow);
    CHECK(slow.hyperspace_flux);
}

TEST_CASE("planets list: a viewer outside the players is an error", "[save][planets]") {
    const save::Bytes bytes = crafted_save();
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    const auto view = save::to_planets_list_view(*file, 9, classic_rules(), "crafted", {});
    REQUIRE_FALSE(view);
    CHECK(view.error().message.find("viewer 9") != std::string::npos);
}

TEST_CASE("fleets screen: a lore officer shows the owners of stars of empires not met (#675)", "[save][fleets]") {
    save::Bytes b = crafted_save();
    b[player_at(0) + 0x584 + 1] = 0;  // empire 1 lives at star 1 and is not met
    b[player_at(1) + 0x26] = 6;
    const auto colour = [&b](std::uint8_t pick, std::uint8_t lore) {
        b[player_at(0) + 0x8BA] = pick;
        b[player_at(0) + 0xE75] = lore;
        const auto parsed = save::parse_save(b, "crafted");
        REQUIRE(parsed.has_value());
        const auto view = save::to_fleets_view(*parsed, 0, "crafted", {});
        REQUIRE(view.has_value());
        return int{view->stars.at(1).home_colour};
    };
    CHECK(colour(0, 0) == -1);
    CHECK(colour(1, 0) == 6);
    CHECK(colour(0, 1) == 6);
}

TEST_CASE("planets list: who knows the galaxy is told of a guard at an unvisited star only with the repair (#846)",
          "[save][planets]") {
    save::Bytes bytes = crafted_save();
    bytes[player_at(0) + 0xE75] = 1;
    const std::size_t ship = save::kShipOffset;
    std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(ship), save::kShipSize, std::uint8_t{0});
    bytes[ship] = 'M';
    bytes[ship + 0x63] = 14;  // a monster in orbit at star 2, which nobody has visited
    put16(bytes, ship + 0x65, 2);
    const sim::PlanetsListView original = view_of(bytes);
    REQUIRE(find(original, 5) != nullptr);
    CHECK_FALSE(find(original, 5)->guarded);
    const sim::PlanetsListView fixed = view_of(bytes, 0, sim::view_options_from({"fix.ui.unseen_guard"}));
    REQUIRE(find(fixed, 5) != nullptr);
    CHECK(find(fixed, 5)->guarded);
    CHECK(find(fixed, 5)->guard_owner == 14);
    // The restriction "no enemies" leaves such a world out; the original keeps it, it knows of no guard there.
    CHECK(find(fixed, 5)->enemy_present);
    CHECK_FALSE(find(original, 5)->enemy_present);
    CHECK_FALSE(find(fixed, 0)->enemy_present);
    CHECK_FALSE(find(fixed, 0)->guarded);
}

TEST_CASE("a guard is known where the map shows it, or with the repair to who knows the galaxy (#1511)",
          "[save][planets][fleets]") {
    save::Bytes bytes = crafted_save();
    const std::size_t ship = save::kShipOffset;
    std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(ship), save::kShipSize, std::uint8_t{0});
    bytes[ship + 0x63] = 14;  // a monster in orbit at star 2, which nobody has visited
    put16(bytes, ship + 0x65, 2);
    const auto known = [&bytes](std::vector<std::string> switches) {
        const auto file = save::parse_save(bytes, "crafted");
        REQUIRE(file);
        CHECK_FALSE(save::known_guard(*file, 0, 0, "crafted", sim::view_options_from(switches)));  // nothing is there
        return save::known_guard(*file, 0, 2, "crafted", sim::view_options_from(switches));
    };
    CHECK_FALSE(known({}));
    CHECK_FALSE(known({"fix.ui.unseen_guard"}));  // nobody knows that star
    bytes[player_at(0) + 0xE75] = 1;              // an officer who knows the galaxy
    CHECK_FALSE(known({}));
    CHECK(known({"fix.ui.unseen_guard"}) == 14);
    bytes[star_at(2) + 0x33] = 1;  // visited: the map shows it
    CHECK(known({}) == 14);
}

TEST_CASE("small maps: a brown star shows its owner only with the repair (#860)", "[save][planets][fleets]") {
    save::Bytes bytes = crafted_save();
    bytes[star_at(0) + 0x16] = 5;  // the viewer's own colony stands at a brown star
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        const auto options = sim::view_options_from(repaired ? std::vector<std::string>{"fix.ui.star_and_planet_icons"}
                                                             : std::vector<std::string>{});
        CHECK(view_of(bytes, 0, options).stars[0].marker == (repaired ? 0 : 8));
        CHECK(view_of(bytes, 0, options).stars[5].marker == 8);  // brown and nobody's
        const auto fleets = save::to_fleets_view(*file, 0, "crafted", options);
        REQUIRE(fleets);
        CHECK(fleets->stars[0].marker == (repaired ? 0 : 8));
        CHECK(fleets->stars[5].marker == 8);
    }
}

TEST_CASE("fleet panel: the icon's number is the map's, also when the game hides ships (#845)", "[save][fleets]") {
    save::Bytes bytes = crafted_save();
    // A foreign ship with a stealth device on its way beside the viewer's star, and behind it in the table his own.
    for (std::size_t slot = 0; slot < 2; ++slot) {
        const std::size_t at = save::kShipOffset + slot * save::kShipSize;
        std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(at), save::kShipSize, std::uint8_t{0});
        bytes[at] = 'S';
        bytes[at + 0x63] = static_cast<std::uint8_t>(slot == 0 ? 1 : 0);  // owner
        bytes[at + 0x64] = 1;                                             // on its way
        put16(bytes, at + 0x65, 501);
        put16(bytes, at + 0x67, static_cast<std::uint16_t>(45 + 5 * slot));
        put16(bytes, at + 0x69, 30);
        put16(bytes, at + 0x74, 0xFFFF);  // no officer
    }
    bytes[save::kShipOffset + 0x17] = 1U << 6;
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    for (const bool hides : {false, true}) {
        CAPTURE(hides);
        const auto options = sim::view_options_from(
            hides ? std::vector<std::string>{"opt.view.cloaked_ships_stay_hidden"} : std::vector<std::string>{});
        const auto fleets = save::to_fleets_view(*file, 0, "crafted", options);
        REQUIRE(fleets);
        REQUIRE(fleets->icons.size() == (hides ? 1U : 2U));
        for (std::size_t icon = 0; icon < fleets->icons.size(); ++icon) {
            const auto panel = save::to_fleet_panel_view(*file, 0, icon, "crafted", options);
            REQUIRE(panel);
            CHECK(panel->owner == fleets->icons[icon].owner);
        }
        const auto own = save::fleet_panel_of_ship(*file, 0, 1, "crafted", options);
        REQUIRE(own);
        REQUIRE(own->has_value());
        CHECK((*own)->owner == 0);
    }
}

TEST_CASE("the box of a star shows the guard the planets list names, only with the repair (#1834)", "[save][planets]") {
    save::Bytes bytes = crafted_save();
    bytes[player_at(0) + 0xE75] = 1;  // an officer who knows the galaxy
    const std::size_t ship = save::kShipOffset;
    std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(ship), save::kShipSize, std::uint8_t{0});
    bytes[ship] = 'M';
    bytes[ship + 0x63] = 14;  // a monster in orbit at star 2, which nobody has visited
    put16(bytes, ship + 0x65, 2);
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    const auto guards = [&](std::vector<std::string> switches) {
        sim::StarSystemView box;
        box.star = 2;
        box.viewer = 0;
        save::add_known_guard(box, *file, 0, "crafted", sim::view_options_from(switches));
        save::add_known_guard(box, *file, 0, "crafted", sim::view_options_from(switches));  // never twice
        return std::ranges::count_if(box.fleets, [](const sim::SystemFleet& f) { return f.owner == 14; });
    };
    CHECK(guards({}) == 0);
    CHECK(guards({"fix.ui.unseen_guard"}) == 1);
}

TEST_CASE("the box of a star tells nobody of a monster he cannot know of, and the officer of all (#1834)",
          "[save][planets]") {
    save::Bytes bytes = crafted_save();
    const auto monster = [&bytes](std::size_t slot, std::uint8_t owner, std::uint16_t x) {
        const std::size_t ship = save::kShipOffset + slot * save::kShipSize;
        std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(ship), save::kShipSize, std::uint8_t{0});
        bytes[ship] = 'M';
        bytes[ship + 0x63] = owner;
        put16(bytes, ship + 0x65, 2);
        put16(bytes, ship + 0x67, x);
    };
    monster(0, 14, 0);
    monster(1, 13, 0);
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    const auto options = sim::view_options_from({"fix.ui.unseen_guard"});
    const auto box_owners = [&](const save::SaveFile& game, std::vector<std::uint8_t> shown) {
        sim::StarSystemView box;
        box.star = 2;
        box.viewer = 0;
        for (const std::uint8_t owner : shown) {
            box.fleets.push_back({.owner = owner});
        }
        save::add_known_guard(box, game, 0, "crafted", options);
        std::vector<int> owners;
        for (const sim::SystemFleet& f : box.fleets) {
            owners.push_back(f.owner);
        }
        std::ranges::sort(owners);
        return owners;
    };
    // Without the officer the box keeps what his own sight gave it.
    CHECK(box_owners(*file, {13}) == std::vector<int>{13});
    bytes[player_at(0) + 0xE75] = 1;
    const auto knows = save::parse_save(bytes, "crafted");
    REQUIRE(knows);
    CHECK(box_owners(*knows, {14}) == std::vector<int>{13, 14});
}

TEST_CASE("the box of a guarded black hole shows its guard to who knows the galaxy (#1834)", "[save][planets]") {
    save::Bytes bytes = crafted_save();
    bytes[player_at(0) + 0xE75] = 1;
    bytes[star_at(2) + 0x16] = 6;  // a black hole
    bytes[star_at(2) + 0x28] = 9;  // with a guard
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    REQUIRE(file->stars[2].color == 6);
    for (const bool repaired : {false, true}) {
        sim::StarSystemView box;
        box.star = 2;
        box.viewer = 0;
        save::add_known_guard(box, *file, 0, "crafted",
                              sim::view_options_from(repaired ? std::vector<std::string>{"fix.ui.unseen_guard"}
                                                              : std::vector<std::string>{}));
        CHECK(box.monster_guard == repaired);
    }
}

TEST_CASE("the planets list and its questions name only a guard in sight, or any to who knows the galaxy (#1911)",
          "[save][planets][fleets]") {
    save::Bytes bytes = crafted_save();
    const auto ship_at = [&bytes](std::size_t slot, std::uint8_t owner, std::uint8_t parsecs) {
        const std::size_t ship = save::kShipOffset + slot * save::kShipSize;
        std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(ship), save::kShipSize, std::uint8_t{0});
        bytes[ship] = 'M';
        bytes[ship + 0x14] = parsecs;
        bytes[ship + 0x63] = owner;
        put16(bytes, ship + 0x65, 2);
        put16(bytes, ship + 0x74, 0xFFFF);
    };
    ship_at(0, 14, 0);  // stands guard at star 2, which nobody has visited: not in sight, and first in the table
    ship_at(1, 13, 1);  // one that moves: the scanners show it
    ship_at(2, 0, 1);   // the viewer's ship on the same spot
    // The list has the world of an unvisited star only for who knows the galaxy; the questions ask for every star.
    const auto check = [&bytes](std::vector<std::string> switches, int owner, int classic, bool listed = false) {
        const auto file = save::parse_save(bytes, "crafted");
        REQUIRE(file);
        for (const bool remake : {false, true}) {
            CAPTURE(remake);
            auto options = sim::view_options_from(switches);
            options.guard_in_sight_only = remake;
            const int named = remake ? owner : classic;
            CHECK(save::known_guard(*file, 0, 2, "crafted", options) == named);
            if (listed) {
                const sim::PlanetsListView view = view_of(bytes, 0, options);
                REQUIRE(find(view, 5) != nullptr);
                CHECK(find(view, 5)->guard_owner == named);
            }
        }
    };
    // Classic: as before, the first of the table as soon as any monster is seen (not looked at in the original).
    check({}, 13, 14);
    check({"fix.ui.unseen_guard"}, 13, 14);
    bytes[player_at(0) + 0xE75] = 1;  // an officer who knows the galaxy
    check({}, 13, 14, true);
    check({"fix.ui.unseen_guard"}, 14, 14, true);
}
