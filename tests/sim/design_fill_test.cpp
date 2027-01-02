// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Sensible ships for the free design slots (#700, docs/design/design-fill.md) on made-up empires of an early, a middle
// and a late game: which ships, that every one is legal, and that no other slot, empire or draw plays a part.
#include "openmoo2/sim/design_fill.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <tuple>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "openmoo2/sim/log_words.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kTechState = 0x117, kFieldState = 0xC4, kDesigns = 0x326, kRecord = 99, kHuman = 100;
constexpr int kSmallBomb = 21;  // the weapon that takes the least room
constexpr DesignSlots kAll{true, true, true, true, true};

const TurnRules& rules() {
    static const TurnRules r = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto made = TurnRules::from_rule_file(*file);
        REQUIRE(made.has_value());
        return *made;
    }();
    return r;
}

// Made-up names for every race, hull and picture.
const std::vector<std::string>& names() {
    static const std::vector<std::string> list = [] {
        std::vector<std::string> out;
        for (int k = 0; k < 48 * 14; ++k) {
            out.push_back("Q" + std::to_string(k));
        }
        return out;
    }();
    return list;
}

// Two empires; the first knows the technologies of the start and everything up to a tier of research (1 to 18).
DesignState empire(int tier) {
    DesignState s;
    s.num_players = 2;
    s.players = RecordTable(kDesignPlayerRecord, 8);
    s.ships = RecordTable(kDesignShipRecord, 1);
    s.players.w8(0, 0x28, kHuman);
    s.players.w8(1, 0x28, 1);
    s.players.w8(0, 0x205, kHuman);  // no theme of a computer player
    s.players.w8(0, 0x206, kHuman);
    const DesignRules& r = rules().design;
    for (std::size_t app = 1; app < r.app_field.size(); ++app) {
        const int field = r.app_field[app];
        if (field >= 0 && field < 0x4B && r.field_tier[static_cast<std::size_t>(field)] <= tier) {
            s.players.w8(0, kTechState + static_cast<int>(app), 3);
            s.players.w8(0, kFieldState + field, 3);
        }
    }
    s.ship_names = &names();
    s.scout_name = "Qscout";
    return s;
}

std::vector<DesignFill> plan(const DesignState& s, const DesignSlots& free = kAll) {
    return plan_design_fill(rules().design, rules().combat, s, 0, free);
}

// A design of the player in a slot, stored as BUILD does.
void player_design(DesignState& s, int slot, int hull, int weapon) {
    DesignSpec spec;
    spec.name = "Qown";
    spec.hull = static_cast<std::uint8_t>(hull);
    spec.picture = static_cast<std::uint8_t>(hull == 5 ? 43 : 8 * hull);
    if (weapon != 0) {
        spec.weapons[0] = {.weapon = static_cast<std::uint8_t>(weapon), .count = 1, .arc = 1, .mods = 0, .ammo = 0};
    }
    store_design(rules().design, s, 0, slot, spec);
}

std::vector<int> hulls(const std::vector<DesignFill>& fills) {
    std::vector<int> out;
    for (const DesignFill& f : fills) {
        out.push_back(f.design.hull);
    }
    return out;
}

// Filling a hull ends only when the editor refuses at last. Asked first and a fixed number of times, so that a fault
// there fails a test instead of keeping it running for ever.
void require_full_stack_refused(const DesignState& s) {
    DesignState full = s;
    DesignSpec spec;
    spec.name = "Qfull";
    spec.hull = kDesignLargestHull;
    spec.picture = kDesignLargestPicture;
    spec.weapons[0] = {.weapon = kSmallBomb, .count = kDesignWeaponCountMax, .arc = 0x10, .mods = 0, .ammo = 0};
    store_design(rules().design, full, 0, 0, spec);
    DesignEditor ship(rules().design, rules().combat, full, 0, 0);
    REQUIRE(ship.weapon_at(0) == kSmallBomb);
    REQUIRE(ship.view().space_used < ship.view().hull_space);
    REQUIRE_FALSE(ship.add_weapon(0));
}

}  // namespace

TEST_CASE("design fill: every ship of an early, middle and late game is legal and uses its hull",
          "[sim][design_fill]") {
    for (int tier = 1; tier <= 18; ++tier) {
        INFO("technology up to tier " << tier);
        const DesignState s = empire(tier);
        const auto fills = plan(s);
        REQUIRE(fills.size() == 5);
        for (std::size_t k = 0; k < fills.size(); ++k) {
            const DesignSpec& d = fills[k].design;
            INFO("slot " << k << ": " << design_to_text(d));
            CHECK(fills[k].slot == k);
            // Known technology, arcs, ammunition, modifications, space: the check of the player's own BUILD, on an
            // empty slot, so that nothing passes because it stood there before.
            CHECK_FALSE(check_design(rules().design, s, 0, static_cast<int>(k), d).has_value());
            CHECK(d.weapons[0].weapon != 0);
            // The hull is used: no further weapon of the ship fits.
            DesignState stored = s;
            store_design(rules().design, stored, 0, static_cast<int>(k), d);
            DesignEditor ship(rules().design, rules().combat, stored, 0, static_cast<int>(k));
            CHECK(ship.view().can_build);
            CHECK(ship.view().cost > 0);
            for (int j = 0; j < kDesignPartSlots; ++j) {
                CHECK_FALSE((ship.weapon_at(j) != 0 && ship.add_weapon(j)));
            }
        }
        // The best shield and computer the empire knows are in every ship.
        DesignState copy = s;
        const ShipDesign best(rules().design, copy);
        for (const DesignFill& f : fills) {
            CHECK(f.design.computer == best.look_computer(0));
        }
    }
}

TEST_CASE("design fill: a weapon so small that all stacks are full ends the filling", "[sim][design_fill]") {
    // One tiny bomb and the largest hull, nothing else: eight stacks of 99 leave room over.
    DesignState s = empire(0);
    for (std::size_t app = 1; app < rules().design.app_field.size(); ++app) {
        s.players.w8(0, kTechState + static_cast<int>(app), 0);
    }
    s.players.w8(0, kTechState + 0x37, 3);
    s.players.w8(0, kTechState + rules().design.weapon[kSmallBomb][0], 3);
    for (const int field : {5, 13, 23, 41, 46, 55}) {
        s.players.w8(0, kFieldState + field, 3);
    }
    for (int slot = 0; slot < 4; ++slot) {
        player_design(s, slot, 0, 0);
    }
    require_full_stack_refused(s);
    const auto fills = plan(s, {false, false, false, false, true});
    REQUIRE(fills.size() == 1);
    const DesignSpec& d = fills[0].design;
    INFO(design_to_text(d));
    CHECK(fills[0].slot == 4);
    CHECK(d.hull == kDesignLargestHull);
    CHECK(std::ranges::all_of(d.weapons, [](const DesignWeaponSpec& w) {
        return w.weapon == kSmallBomb && w.count == kDesignWeaponCountMax;
    }));
    CHECK_FALSE(check_design(rules().design, s, 0, 4, d).has_value());
}

TEST_CASE("design fill: empires that left shields and armour behind get legal ships too", "[sim][design_fill]") {
    require_full_stack_refused(empire(18));
    const DesignRules& r = rules().design;
    for (int tier = 1; tier <= 18; ++tier) {
        DesignState s = empire(tier);
        for (std::size_t k = 1; k < r.shield.size(); ++k) {
            s.players.w8(0, kTechState + r.shield[k][0], 0);
        }
        for (std::size_t k = 1; k < r.armour.size(); ++k) {
            s.players.w8(0, kTechState + r.armour[k][0], 0);
        }
        INFO("technology up to tier " << tier);
        const auto fills = plan(s);
        CHECK(fills.size() == 5);
        for (const DesignFill& f : fills) {
            INFO(design_to_text(f.design));
            CHECK_FALSE(check_design(r, s, 0, f.slot, f.design).has_value());
        }
    }
}

TEST_CASE("design fill: a scout and the four largest hulls the empire can build", "[sim][design_fill]") {
    DesignState s = empire(3);
    s.players.w8(0, kTechState + 0xBA, 0);
    s.players.w8(0, kTechState + 0x37, 0);
    CHECK(hulls(plan(s)) == std::vector<int>{0, 0, 1, 2, 3});
    CHECK(plan(s)[0].design.name == "Qscout");
    s.players.w8(0, kTechState + 0xBA, 3);
    CHECK(hulls(plan(s)) == std::vector<int>{0, 1, 2, 3, 4});
    s.players.w8(0, kTechState + 0x37, 3);
    CHECK(hulls(plan(s)) == std::vector<int>{0, 2, 3, 4, 5});
    CHECK(plan(s)[4].design.picture == 43);
}

TEST_CASE("design fill: only free slots, and what the player's own designs cover is left out", "[sim][design_fill]") {
    DesignState s = empire(2);
    s.players.w8(0, kTechState + 0xBA, 0);
    s.players.w8(0, kTechState + 0x37, 0);
    player_design(s, 1, 3, 3);  // his own ship of the largest hull
    player_design(s, 4, 0, 0);  // his own scout
    const auto fills = plan(s, {true, false, true, true, false});
    REQUIRE(fills.size() == 3);
    CHECK(fills[0].slot == 0);
    CHECK(fills[1].slot == 2);
    CHECK(fills[2].slot == 3);
    CHECK(hulls(fills) == std::vector<int>{0, 1, 2});
    CHECK(fills[0].design.name != "Qscout");
    // One free slot: the largest hull without a design of his own.
    player_design(s, 0, 1, 3);
    player_design(s, 2, 1, 3);
    CHECK(hulls(plan(s, {false, false, false, true, false})) == std::vector<int>{2});
    CHECK(plan(s, {}).empty());
}

TEST_CASE("design fill: the same technology gives the same ships, whatever the others know", "[sim][design_fill]") {
    DesignState s = empire(5);
    const auto first = plan(s);
    s.rng = Rng{12345};
    for (int t = 1; t < 210; ++t) {
        s.players.w8(1, kTechState + t, 3);
    }
    s.players.w8(1, 0x8A5, 40);
    CHECK(plan(s) == first);
    // As empire 1 with the other at 0: its own technology counts, not that of empire 0.
    DesignState turned = s;
    for (int k = 0; k < kDesignPlayerRecord; ++k) {
        turned.players.w8(0, k, s.players.u8(1, k));
        turned.players.w8(1, k, s.players.u8(0, k));
    }
    CHECK(plan_design_fill(rules().design, rules().combat, turned, 1, kAll) == first);
    // Stored once, there is nothing left to do until the empire learns something.
    for (const DesignFill& f : first) {
        store_design(rules().design, s, 0, f.slot, f.design);
    }
    CHECK(plan(s).empty());
    s.players.w8(0, kTechState + 0x37, 3);
    CHECK_FALSE(plan(s).empty());
}

// The first designs of a game are the computer players' routine's. A ship put into the build list with one of them
// keeps it when the slot gets another design; the check of that order has to let every one of them pass (#1258).
TEST_CASE("kept designs: whatever the design routine makes is accepted (#1258)", "[sim][design_fill][commands]") {
    for (int tier = 1; tier <= 18; ++tier) {
        const DesignState known = empire(tier);
        bool fighters = false;
        for (const std::size_t weapon : {29U, 30U, 31U}) {
            fighters = fighters || known.players.u8(0, kTechState + rules().design.weapon[weapon][0]) == 3;
        }
        for (int kind = 0; kind <= 6; ++kind) {
            if ((kind == 1 || kind == 4) && !fighters) {
                continue;  // the kinds with fighters are only drawn when there is one
            }
            for (int hull = 0; hull <= 5; ++hull) {
                DesignState s = known;
                s.asked_kind = kind;
                s.current = 0;
                s.rng = Rng{static_cast<std::uint32_t>(100 * tier + 10 * kind + hull)};
                RecordTable d(kRecord, 1);
                ShipDesign(rules().design, s).ai_design_ship(0, d, hull, 0, tier % 5, {});
                TurnState ts;
                ts.num_players = 2;
                ts.num_colonies = 1;
                ts.players = s.players;
                ts.colonies.w8(0, 0, 0);
                SetBuildQueue order{.colony = 0, .items = {-50, -1, -1, -1, -1, -1, -1}};
                order.kept.push_back({.item = 0});
                for (int k = 0; k < kRecord; ++k) {
                    order.kept[0].design[static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(d.u8(0, k));
                }
                order.kept[0].design[0] = 'Q';  // the largest hull has no name here
                const CommandResult r = apply_command(ts, rules(), {.player = 0, .order = order});
                INFO("tier " << tier << ", kind " << kind << ", hull " << hull << ": " << r.message);
                CHECK(r.refusal != CommandRefusal::bad_design);
            }
        }
    }
}

TEST_CASE("review 2948 again: a kept fast design can still be built after lowering the bonus", "[sim][design_fill]") {
    DesignState s = empire(2);
    s.players.w8(0, 0x8BC, 1);
    RecordTable d(kRecord, 1);
    ShipDesign(rules().design, s).ai_design_ship(0, d, 0, 0, 0, {});
    const int drive = d.u8(0, 0x13);
    const auto base = rules().design.drive[static_cast<std::size_t>(drive)][25];
    REQUIRE(d.u8(0, 0x14) == base + 2);

    TurnState ts;
    ts.num_players = 2;
    ts.num_colonies = 1;
    ts.players = s.players;
    ts.colonies.w8(0, 0, 0);
    TurnRules modded = rules();
    modded.design.fast_ships_parsecs = 0;
    SetBuildQueue order{.colony = 0, .items = {-50, -1, -1, -1, -1, -1, -1}};
    order.kept.push_back({.item = 0});
    for (int k = 0; k < kRecord; ++k) {
        order.kept[0].design[static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(d.u8(0, k));
    }
    order.kept[0].design[0] = 'Q';
    const CommandResult accepted = apply_command(ts, modded, {.player = 0, .order = order});
    INFO(accepted.message);
    CHECK(accepted.refusal != CommandRefusal::bad_design);
    order.kept[0].design[0x14] = static_cast<std::uint8_t>(base + 3);
    CHECK(apply_command(ts, modded, {.player = 0, .order = order}).refusal == CommandRefusal::bad_design);
}

TEST_CASE("design fill: an empty slot has no name, weapon or special system", "[sim][design_fill]") {
    DesignState s = empire(1);
    CHECK(design_slot_empty(s.players, 0, 2));
    s.players.w8(0, kDesigns + 2 * kRecord + 0x17, 1);
    CHECK_FALSE(design_slot_empty(s.players, 0, 2));
    player_design(s, 3, 0, 0);  // an unarmed hull with a name is a design
    CHECK_FALSE(design_slot_empty(s.players, 0, 3));
}

TEST_CASE("design fill: the order has its own word and is checked like the player's", "[sim][design_fill][commands]") {
    TurnState ts;
    ts.num_players = 2;
    const DesignState s = empire(2);
    ts.players = s.players;
    const auto fills = plan(s);
    const Command order{.player = 0,
                        .order = StoreDesign{.slot = fills[2].slot, .design = fills[2].design, .filled = true}};
    const std::string text = to_text(order);
    CHECK(text.starts_with("design-fill 0 2 "));
    const auto parsed = parse_command(text);
    REQUIRE(parsed.has_value());
    CHECK(*parsed == order);
    CHECK(command_log_text(order).starts_with("design-fill by 0, slot 2"));
    CHECK(apply_command(ts, rules(), order).ok());
    // Only the 99 bytes of that slot differ.
    for (int k = 0; k < kDesignPlayerRecord; ++k) {
        const bool slot = k >= kDesigns + 2 * kRecord && k < kDesigns + 3 * kRecord;
        CHECK((slot || ts.players.u8(0, k) == s.players.u8(0, k)));
    }
    Command wrong = order;
    std::get<StoreDesign>(wrong.order).design.computer = 5;
    ts.players.w8(0, kTechState + rules().design.computer[5][0], 0);
    CHECK_FALSE(apply_command(ts, rules(), wrong).ok());
}

namespace {

// The ship of a slot as the design screen opens it, on a hull class.
DesignEditor ship_on(const DesignState& s, int hull) {
    DesignEditor ship(rules().design, rules().combat, s, 0, 0);
    ship.set_hull(hull);
    ship.clear();
    return ship;
}
constexpr int kRich = 1'000'000;

}  // namespace

TEST_CASE("fill a ship: every hull of every age is legal and full, and the same technology gives the same (#1053)",
          "[sim][design_fill]") {
    for (const int tier : {1, 2, 4, 8, 12, 15, 18}) {
        const DesignState s = empire(tier);
        for (int hull = 0; hull < 4; ++hull) {
            INFO("technology up to tier " << tier << ", hull " << hull);
            DesignEditor ship = ship_on(s, hull);
            const DesignSpec bare = ship.spec();
            const ShipFill done = fill_ship(ship, kRich);
            const DesignSpec d = ship.spec();
            INFO(design_to_text(d));
            CHECK(done.weapons > 0);
            CHECK_FALSE(done.money);
            CHECK(d.weapons[0].weapon != 0);
            CHECK_FALSE(check_design(rules().design, s, 0, 0, d).has_value());
            // Hull, picture, name, shield and computer are the player's.
            CHECK(std::tie(d.name, d.hull, d.picture, d.shield, d.computer) ==
                  std::tie(bare.name, bare.hull, bare.picture, bare.shield, bare.computer));
            CHECK(std::ranges::count_if(d.specials, [](int id) { return id != 0; }) == done.systems);
            DesignEditor again = ship_on(s, hull);
            fill_ship(again, kRich);
            CHECK(again.spec() == d);
            // No further weapon of the ship fits.
            for (int k = 0; k < kDesignPartSlots; ++k) {
                if (ship.weapon_at(k) != 0) {
                    DesignEditor more = ship;
                    CHECK_FALSE(more.add_weapon(k));
                }
            }
        }
    }
}

TEST_CASE("fill a ship: what the player chose stays, in its place and its number (#1053)", "[sim][design_fill]") {
    const DesignState s = empire(12);
    DesignEditor ship = ship_on(s, 3);
    ship.store_weapon(0, ship.weapon_choice(0, kSmallBomb));
    REQUIRE(ship.weapon_at(0) == kSmallBomb);
    REQUIRE(ship.add_weapon(0));
    int special = 0;
    for (const DesignSpecialOption& o : ship.special_options(0)) {
        if (o.special != 0 && o.fits && ship.pick_special(0, o.special) == DesignPick::done) {
            special = o.special;
            break;
        }
    }
    REQUIRE(special != 0);
    REQUIRE(ship.view().can_build);
    const DesignSpec before = ship.spec();
    const ShipFill done = fill_ship(ship, kRich);
    CHECK(done.weapons > 0);
    CHECK(ship.spec().weapons[0] == before.weapons[0]);
    CHECK(ship.spec().specials[0] == special);
    CHECK(ship.view().can_build);
    // All weapon slots taken by the player: nothing is added to his stacks.
    DesignEditor full = ship_on(s, 3);
    for (int k = 0; k < kDesignPartSlots; ++k) {
        full.store_weapon(k, full.weapon_choice(k, kSmallBomb));
    }
    REQUIRE(full.weapon_at(kDesignPartSlots - 1) == kSmallBomb);
    const auto stacks = full.spec().weapons;
    const ShipFill rows = fill_ship(full, kRich);
    CHECK(rows.weapons == 0);
    CHECK(rows.rows_full);
    CHECK(full.spec().weapons == stacks);
}

// The review of #1053: the systems came before the plain weapon that would have fitted, and took its room.
TEST_CASE("fill a ship: with little room left it still gets a weapon before a system (#1053)", "[sim][design_fill]") {
    int tight = 0;
    for (const int tier : {4, 8, 12, 15}) {
        const DesignState s = empire(tier);
        for (int hull = 0; hull < 4; ++hull) {
            for (int parts = 1; parts <= 4; ++parts) {
                // The player's own systems leave less and less room.
                DesignEditor ship = ship_on(s, hull);
                int slot = 0;
                for (const DesignSpecialOption& o : ship.special_options(0)) {
                    DesignEditor trial = ship;
                    if (slot < parts && o.special != 0 && o.space > 0 &&
                        trial.pick_special(slot, o.special) == DesignPick::done && trial.view().can_build) {
                        ship = trial;
                        ++slot;
                    }
                }
                if (!ship.any_weapon_fits()) {
                    continue;
                }
                INFO("tier " << tier << ", hull " << hull << ", own systems " << slot);
                ++tight;
                for (const int most : {0, kRich}) {
                    DesignEditor filled = ship;
                    const ShipFill done = fill_ship(filled, most);
                    INFO("may cost " << most << ": " << design_to_text(filled.spec()));
                    CHECK((done.weapons > 0 || (done.money && done.systems == 0)));
                    CHECK(filled.view().can_build);
                }
            }
        }
    }
    CHECK(tight > 20);
}

TEST_CASE("fill a ship: it costs no more than it may, but a dear hull gets weapons too (#1053)", "[sim][design_fill]") {
    const DesignState s = empire(12);
    DesignEditor rich = ship_on(s, 3);
    const int bare = rich.price();
    fill_ship(rich, kRich);
    const int most = bare + (rich.price() - bare) * 3 / 4;
    REQUIRE(most > bare + bare / 2);
    DesignEditor ship = ship_on(s, 3);
    const ShipFill held = fill_ship(ship, most);
    CHECK(held.money);
    CHECK(held.weapons > 0);
    CHECK(ship.price() <= most);
    // No colony that builds anything: half the price of the bare ship again.
    DesignEditor poor = ship_on(s, 3);
    CHECK(fill_ship(poor, 0).weapons > 0);
    CHECK(poor.price() <= bare + bare / 2);
    // The ship costs more already: nothing is added, and it says why.
    DesignEditor own = rich;
    REQUIRE(own.remove_weapon(0));
    REQUIRE(own.price() >= bare + bare / 2);
    const DesignSpec before = own.spec();
    const ShipFill none = fill_ship(own, 0);
    CHECK(none.money);
    CHECK(none.weapons == 0);
    CHECK(own.spec() == before);
}

namespace {

// Whether a weapon can be fired at ships: everything but bombs and special weapons without damage.
bool fires(int weapon) {
    const auto& row = rules().design.weapon[static_cast<std::size_t>(weapon)];
    return weapon != 0 && row[1] != 3 && (row[1] <= 2 || row[1] == 4 || row[5] > 0);
}

// Whether a beam or missile fits the ship of a design beside its systems, with all weapons taken out.
bool room_for_a_weapon(const DesignState& s, int slot, const DesignSpec& d) {
    DesignState stored = s;
    store_design(rules().design, stored, 0, slot, d);
    DesignEditor ship(rules().design, rules().combat, stored, 0, slot);
    for (int k = 0; k < kDesignPartSlots && ship.weapon_at(0) != 0; ++k) {
        ship.store_weapon(0, {});
    }
    const auto options = ship.weapon_options(0, {.beams = true, .missiles = true, .bombs = false, .specials = false});
    return std::ranges::any_of(options, [](const DesignWeaponOption& o) { return o.weapon > 0 && o.fits; });
}

}  // namespace

TEST_CASE("design fill: every filled ship keeps a weapon against ships when one fits (#1607)", "[sim][design_fill]") {
    int ships = 0;
    std::vector<std::string> unarmed;
    for (int tier = 1; tier <= 18; ++tier) {
        for (std::uint32_t seed = 0; seed < 60; ++seed) {
            // Technology of every age with holes in it, as the races and their picks leave it, and every theme.
            DesignState s = empire(tier);
            std::uint32_t x = (static_cast<std::uint32_t>(tier) * 977U) + seed + 1U;
            const auto draw = [&x] {
                x ^= x << 13U;
                x ^= x >> 17U;
                x ^= x << 5U;
                return x;
            };
            for (std::size_t app = 1; app < rules().design.app_field.size(); ++app) {
                if (draw() % 100 < seed % 4 * 20) {
                    s.players.w8(0, kTechState + static_cast<int>(app), 0);
                }
            }
            s.players.w8(0, 0x205, seed % 7);
            s.players.w8(0, 0x206, seed / 7 % 7);
            for (const DesignFill& f : plan(s)) {
                ++ships;
                const bool armed =
                    std::ranges::any_of(f.design.weapons, [](const DesignWeaponSpec& w) { return fires(w.weapon); });
                CHECK_FALSE(check_design(rules().design, s, 0, f.slot, f.design).has_value());
                if (!armed && room_for_a_weapon(s, f.slot, f.design)) {
                    unarmed.push_back(std::format("tier {} seed {}: {}", tier, seed, design_to_text(f.design)));
                }
            }
        }
    }
    INFO(ships << " ships, " << unarmed.size() << " without a weapon against ships although one fits, the first: "
               << (unarmed.empty() ? std::string{} : unarmed.front()));
    CHECK(unarmed.empty());
}

// A government makes the whole ship cheaper: the limit of a dear hull is half as much again as the ship without
// weapons and systems costs, whatever the parts of the player cost at the full price.
TEST_CASE("fill a ship: a government's reduction does not lower what the ship may cost (#2311)", "[sim][design_fill]") {
    constexpr int kGovernment = 0x89F;
    for (const auto& [government, hundredths] : {std::pair{0, 130}, std::pair{1, 125}, std::pair{2, 125}}) {
        INFO("government " << government);
        DesignState s = empire(12);
        s.players.w8(0, kGovernment, government);
        DesignEditor ship = ship_on(s, 3);
        ship.pick_shield(0);  // its room is needed for enough bombs
        const int bare = ship.price();
        for (int k = 0; k < kDesignPartSlots && ship.price() * 100 < bare * hundredths; ++k) {
            ship.store_weapon(k, ship.weapon_choice(k, kSmallBomb));
            while (ship.price() * 100 < bare * hundredths && ship.add_weapon(k)) {
            }
        }
        REQUIRE(ship.price() * 100 >= bare * hundredths);
        REQUIRE(ship.price() < bare + bare / 2);
        REQUIRE(ship.any_weapon_fits());
        const ShipFill done = fill_ship(ship, 0);
        INFO(design_to_text(ship.spec()) << " costs " << ship.price() << ", bare " << bare);
        CHECK(done.weapons > 0);
        CHECK(ship.price() <= bare + bare / 2);
    }
}

// The plan of a hull is drafted with the best shield; the player's ship may have none.
TEST_CASE("fill a ship: without a shield it gets no system that only works with one (#2312)", "[sim][design_fill]") {
    const auto of_shield = [](int id) { return id == 13 || id == 20 || id == 30; };
    DesignState s = empire(18);
    for (std::size_t id = 1; id < rules().design.special.size(); ++id) {
        s.players.w8(0, kTechState + rules().design.special[id][0], 0);
    }
    for (const std::size_t id : {13U, 20U, 30U}) {
        s.players.w8(0, kTechState + rules().design.special[id][0], 3);
    }
    int with = 0;
    for (int theme = 0; theme < 7; ++theme) {
        s.players.w8(0, 0x205, theme);
        s.players.w8(0, 0x206, theme);
        for (int hull = 2; hull <= kDesignLargestHull; ++hull) {
            INFO("theme " << theme << ", hull " << hull);
            DesignEditor bare = ship_on(s, hull);
            bare.pick_shield(0);
            fill_ship(bare, kRich);
            CHECK(std::ranges::none_of(bare.spec().specials, of_shield));
            DesignEditor shielded = ship_on(s, hull);
            REQUIRE(shielded.shield_options().size() > 1);
            shielded.pick_shield(shielded.shield_options().back().type);
            fill_ship(shielded, kRich);
            with += static_cast<int>(std::ranges::count_if(shielded.spec().specials, of_shield));
        }
    }
    CHECK(with > 0);  // else the empire or the plan would not show the fault
}
