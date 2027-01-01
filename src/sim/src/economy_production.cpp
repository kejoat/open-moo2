// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Economy: completion of the first queue item at the turn step (docs/re/economy.md "Production"): cost, progress,
// buildings, freighters, spies, special pops and ships (docs/re/build-screen.md "Ships in the queue"), the building
// routine of a completed building and the closing of the queue's gaps (both only with `use_building_routines`). Not
// modelled without the routines of the planner (listed as effects): the automatic builder, the checks after ids 44 and
// 48, repeated buildings.
#include <algorithm>
#include <array>
#include <initializer_list>
#include <string>
#include <string_view>
#include <tuple>

#include "command_support.hpp"
#include "economy_internal.hpp"
#include "leader_service.hpp"
#include "log_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/rule_numbers.hpp"

namespace openmoo2::sim {
using namespace econ;

namespace {
// Bits of a colonist's word.
constexpr std::uint32_t kPopRace = 0xF;
constexpr std::uint32_t kPopWorking = 0x200;
constexpr std::uint32_t kPopFlagged = 0x400;
// Queue codes: 1..48 a building, below -99 the ship in slot -(code + 100), -10 (0xFFF6) "repeat the item before".
constexpr int kQueueNone = 0xFFFF;
constexpr int kHousingWord = 0xFFFD;
constexpr int kPlayerDesign0 = 0x326, kDesignBytes = 99, kPlayerNameCounts = 0x578;
// Fields of the ship record, its modes, fields of the star record.
constexpr int kShipOwner = 0x63, kShipOwnerCopy = 0x5D, kShipMode = 0x64, kShipStar = 0x65, kShipX = 0x67,
              kShipY = 0x69, kShipOfficer = 0x74, kShipHull = 0x10, kShipKind = 0x11, kShipCrewLevel = 0x71,
              kShipCrewExperience = 0x72, kShipBuilt = 0x80;
constexpr int kShipModeRefit = 4, kShipModeFree = 5, kShipModeQueued = 6;
constexpr int kStarArrivals = 0x35, kStarBlockadeMark = 0x36, kStarShipX = 0x0F, kStarShipY = 0x11;
constexpr int kColonyCrewBuilding = 0x15C;  // building 38 (+0x136 + id)
}  // namespace

namespace {
// printf for the two conversions the name formats use.
std::string format_ship_name(std::string_view format, const std::string& text, int number) {
    std::string out;
    for (std::size_t i = 0; i < format.size(); ++i) {
        if (format[i] == '%' && i + 1 < format.size()) {
            const char conv = format[++i];
            if (conv == 's') {
                out += text;
            } else if (conv == 'd') {
                out += std::to_string(number);
            } else {
                out.push_back(conv);
            }
        } else {
            out.push_back(format[i]);
        }
    }
    return out;
}
}  // namespace

// The first slot of the empire that is free (mode 5) or beyond the ship count becomes a new ship of the design.
int Economy::create_ship(int player, int design_slot, int colony, bool count_names) {
    auto& ships = s_.ships;
    const int star = s_.planets.u8(planet_of(colony), 2);
    int i = 0;
    while (i < ships.count()) {
        if (ships.i8(i, kShipOwner) == player && (ships.u8(i, kShipMode) == kShipModeFree || s_.num_ships <= i)) {
            break;
        }
        ++i;
    }
    if (i >= ships.count()) {
        OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {}: no free ship slot for design {}", colony, player,
                           design_slot);
        return -1;
    }
    if (s_.num_ships <= i) {
        s_.num_ships = i + 1;
    }
    // An empty record, the design, then owner and place.
    ships.set_mark(i, 0);
    for (int k = 0; k < kShipRecord; ++k) {
        ships.w8(i, k, 0);
    }
    for (int k = 0; k < kDesignBytes; ++k) {
        ships.w8(i, k, s_.players.u8(player, kPlayerDesign0 + design_slot * kDesignBytes + k));
    }
    ships.w8(i, kShipOwner, player);
    ships.w8(i, kShipOwnerCopy, player);
    ships.w16(i, kShipStar, star);
    ships.w8(i, kShipMode, 0);
    ships.w16(i, kShipX, s_.stars.u16(star, kStarShipX));
    ships.w16(i, kShipY, s_.stars.u16(star, kStarShipY));
    ships.w16(i, kShipOfficer, 0xFFFF);
    if (count_names) {
        // The name: the first format with the design name and the hull class's counter; longer than 14 characters
        // takes the second format, still too long keeps the plain design name. Written as a C string over the name.
        const int h = ships.u8(i, kShipHull);
        const int counter = s_.players.u16(player, kPlayerNameCounts + 2 * h);
        std::string plain;
        for (int k = 0; k < 16 && ships.u8(i, k) != 0; ++k) {
            plain.push_back(static_cast<char>(ships.u8(i, k)));
        }
        std::string name = format_ship_name(name_format_.empty() ? "%s %d" : name_format_, plain, counter);
        if (name.size() > 14) {
            name = format_ship_name(name_format_short_.empty() ? "%s%d" : name_format_short_, plain, counter);
            if (name.size() > 14) {
                name = plain;
            }
        }
        for (std::size_t k = 0; k < name.size(); ++k) {
            ships.w8(i, static_cast<int>(k), static_cast<std::uint8_t>(name[k]));
        }
        ships.w8(i, static_cast<int>(name.size()), 0);
        s_.players.w16(player, kPlayerNameCounts + 2 * h, counter + 1);
    }
    OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {}: ship {} from design {} at star {}", colony, player, i,
                       design_slot, star);
    return i;
}

// The ship item at the head of the queue is finished (the part of the production routine for codes below -99): the
// ship goes from "under construction" (6) into orbit (0), or a refit (4) is done; a repeat marker behind it queues a
// fresh copy in a new record; the star's "something arrived" marks are reset and a colony or outpost ship marks its
// star for its empire. Static (docs/re/build-screen.md), the messages the original adds are not modelled.
void Economy::complete_ship(int c, int code) {
    auto& ships = s_.ships;
    auto& col = s_.colonies;
    const int s = -(code + 100);
    const int mode = ships.u8(s, kShipMode);
    OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {}: ship {} is finished (refit={}, repeat={})", c, owner(c), s,
                       mode == kShipModeRefit, col.i16(c, cQueue1) == -10);
    // Building 38 trains the crew one level up.
    if (mode != kShipModeRefit && col.u8(c, kColonyCrewBuilding) != 0) {
        const int level = (ships.u8(s, kShipCrewLevel) + 1) & 0xFF;
        ships.w8(s, kShipCrewLevel, level);
        ships.w16(s, kShipCrewExperience, level < 5 ? crew_experience_[static_cast<std::size_t>(level)] : 0);
    }
    if (mode >= kShipModeRefit && (mode == kShipModeRefit || mode == kShipModeQueued)) {
        ships.w8(s, kShipMode, 0);
        bool repeated = false;
        if (mode == kShipModeRefit) {
            // The refit is done: the cost field becomes the cost of the ship's (new) design again.
            if (design_cost_) {
                std::array<std::uint8_t, 99> design{};
                for (int k = 0; k < 99; ++k) {
                    design[static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(ships.u8(s, k));
                }
                ships.w16(s, 0x5E, static_cast<std::uint16_t>(design_cost_(ships.i8(s, kShipOwner), design) & 0xFFFF));
            }
        } else if (col.i16(c, cQueue1) == -10) {
            const int n = create_ship(owner(c), 0, c, count_names_);
            if (n != -1) {
                for (int k = 0; k < kDesignBytes; ++k) {
                    ships.w8(n, k, ships.u8(s, k));
                }
                ships.w8(n, kShipMode, kShipModeQueued);
                col.w16(c, cQueue0, static_cast<std::uint16_t>(-(n + 100)));
                repeated = true;
            }
        }
        if (!repeated) {
            col.w16(c, cQueue0, 0xFFFF);
        }
    }
    ships.w8(s, kShipBuilt, 1);
    const int star = ships.i16(s, kShipStar);
    s_.stars.set_mask(star, kStarBlockadeMark, 0);
    const int kind = ships.u8(s, kShipKind);
    if (kind == 1 || kind == 4) {
        s_.stars.add_to_mask(star, kStarArrivals, layout_of(s_.players).bit(ships.u8(s, kShipOwner)));
    }
    // Close the gaps, then drop repeat markers that ended up first.
    std::array<int, 7> q{};
    int n = 0;
    for (int k = 0; k < 7; ++k) {
        const int v = col.u16(c, cQueue0 + 2 * k);
        if (v != 0xFFFF) {
            q[static_cast<std::size_t>(n++)] = v;
        }
    }
    int first = 0;
    while (first < n && q[static_cast<std::size_t>(first)] == 0xFFF6) {
        ++first;
    }
    for (int k = 0; k < 7; ++k) {
        const int i = first + k;
        col.w16(c, cQueue0 + 2 * k, i < n ? q[static_cast<std::size_t>(i)] : 0xFFFF);
    }
}

// Governments 0 and 1 pay two thirds / one third (rounded up) of the base cost of some products.
int Economy::govt_cost_reduction(int player, int cost) const {
    const int gov = s_.players.u8(player, pGovernment);
    if (gov == 0) {
        return td(static_cast<std::int64_t>(cost) * 2 + 2, 3);
    }
    if (gov == 1) {
        return td(cost + 2, 3);
    }
    return cost;
}

// BC to buy the rest of an item: buy_rate[0] per missing point down to half the cost, [1] down to a tenth, [2] below
// (docs/re/colonies-list.md "Turns and BUY"; the human's BUY and the AI's buying share the routine).
int Economy::cost_to_buy(int c, int q_in, int progress) const {
    const int q = s16(q_in);
    if (!(q >= 0 || q <= -39 || (q >= -36 && q <= -4))) {
        return 0;
    }
    return price_to_buy(r_, s16(product_cost(c, q)), progress);
}

// The same for the first item of the queue.
int Economy::cost_to_buy(int c) const {
    return cost_to_buy(c, s_.colonies.i16(c, cQueue0), s_.colonies.i16(c, cProgress));
}

// See the header. A building keeps the price it was bought for when what it replaces is sold afterwards: the discounts
// of product_cost count as well.
bool Economy::first_item_bought(int c) const {
    const int carry = s_.colonies.u16(c, cCarry);
    if (carry == 0) {
        return false;
    }
    const int q = s_.colonies.i16(c, cQueue0);
    const int paid = s16(s_.colonies.i16(c, cProgress) + carry);
    if (paid == s16(product_cost(c, q))) {
        return true;
    }
    const auto cheaper_by = [&](std::initializer_list<int> discounts) {
        const int full = r_.building_cost[static_cast<std::size_t>(q)];
        return std::ranges::any_of(discounts, [&](int less) { return paid == full - less; });
    };
    const auto& price = r_.building_cost;  // of what was replaced, as in product_cost
    switch (q) {
        case 8:
            return cheaper_by({price[40]});
        case 0x17:
            return cheaper_by({price[24], price[28]});
        case 0x18:
            return cheaper_by({price[28]});
        case 0x29:
            return cheaper_by({price[8], price[40]});
        default:
            return false;
    }
}

int Economy::left_over_production(int c) const {
    return first_item_bought(c) ? 0 : s_.colonies.u16(c, cCarry);
}

// BC a queue item costs the colony (q = the s16 queue code): buildings with their discounts, ship and design costs
// from their records, the fixed costs of the special items.
int Economy::product_cost(int c, int q) const {
    const int own = owner(c);
    if (q >= 1 && q <= 0x30) {
        const int cost = r_.building_cost[static_cast<std::size_t>(q)];
        // A mod's price below what is counted against it must not turn into free production (#1764).
        const auto less = [cost](int off) { return std::max(0, cost - off); };
        // What a replaced building costs comes off: the original's fixed amounts are these prices, and a mod's or an
        // own table's price of the replaced one counts here too (#2157).
        const auto& price = r_.building_cost;
        if (q == 8) {
            return has_building(c, 40) ? less(price[40]) : cost;
        }
        if (q == 0x17) {
            if (has_building(c, 24)) {
                return less(price[24]);
            }
        } else if (q != 0x18) {
            if (q == 0x29) {
                if (has_building(c, 8)) {
                    return less(price[8]);
                }
                return has_building(c, 40) ? less(price[40]) : cost;
            }
            return q == 0x2C ? cost + s_.planets.u8(planet_of(c), 0x0C) * 250 : cost;
        }
        return has_building(c, 28) ? less(price[28]) : cost;
    }
    if (q < -99) {
        return s_.ships.i16(-(q + 100), 0x5E);
    }
    if (q > -100 && q < -0x31) {
        return s_.players.i16(own, (q + 0x32) * -99 + 900);
    }
    const int u = q & 0xFFFF;
    if (u < 0xFFF4) {
        if (u < 0xFFEF) {
            return 0;
        }
        if (u < 0xFFF0) {
            return govt_cost_reduction(own, 100);
        }
        return u == 0xFFF1 ? 0x32 : 0;
    }
    if (u < 0xFFF5) {
        return govt_cost_reduction(own, 500);
    }
    if (u < 0xFFF9) {
        return u == 0xFFF5 ? govt_cost_reduction(own, 100) : 0;
    }
    if (u < 0xFFFA) {
        return 100;
    }
    return u <= 0xFFFC ? 0x32 : 0;
}

// Largest population a planet can hold for a player: the racial limit of an empty or uncolonised planet, else the
// largest limit of the races living there.
int Economy::max_pop_for_player(int planet, int player) const {
    const int idx = s_.planets.i16(planet, 0);
    if (idx == -1 || s_.colonies.u8(idx, cInactive) != 0) {
        const int v = s16(race_max_pop(s_.planets.u8(planet, 5), s_.planets.u8(planet, 8), player));
        return std::min(knows(player, techPopPlus5) ? v + 5 : v, kPopPlaces);
    }
    if (s_.colonies.u8(idx, cPops) == 0) {
        return std::min(colony_race_max_pop(idx, player), kPopPlaces);
    }
    std::array<bool, 16> present{};
    for (int k = 0; k < s_.colonies.u8(idx, cPops); ++k) {
        present[pop_word(idx, k) & kPopRace] = true;
    }
    int best = 0;
    for (int r = 0; r < layout_of(s_.players).people_kinds(); ++r) {
        if (present[static_cast<std::size_t>(r)]) {
            best = std::max(best, colony_race_max_pop(idx, r));
        }
    }
    return std::min(best, kPopPlaces);  // a mod's larger limit has no places (#1764)
}

// Whether one more pop of `race` fits: for every population level from the race's limit up, the pops whose race
// limit is at or below that level must stay below the level.
bool Economy::room_for_another(int c, int race) const {
    constexpr int kLevels = 0x2A;  // a limit of 42 has no level: only the places of the list stop it
    if (s_.colonies.u8(c, cPops) >= kPopPlaces) {
        return false;
    }
    std::array<int, 16> limit{};
    std::array<bool, 16> known{};
    std::array<bool, kLevels> present{};
    std::array<int, 16> count{};
    const auto note = [&](int r) {
        limit[static_cast<std::size_t>(r)] = colony_race_max_pop(c, r);
        known[static_cast<std::size_t>(r)] = true;
        const int l = limit[static_cast<std::size_t>(r)];
        if (l >= 0 && l < kLevels) {
            present[static_cast<std::size_t>(l)] = true;
        }
    };
    note(race);
    for (int k = s_.colonies.u8(c, cPops) - 1; k >= 0; --k) {
        const int r = static_cast<int>(pop_word(c, k) & kPopRace);
        ++count[static_cast<std::size_t>(r)];
        if (!known[static_cast<std::size_t>(r)]) {
            note(r);
        }
    }
    bool full = false;
    for (int level = std::max(limit[static_cast<std::size_t>(race)], 0); level < kLevels; ++level) {
        if (present[static_cast<std::size_t>(level)]) {
            int below = 0;
            for (int r = 0; r < layout_of(s_.players).people_kinds(); ++r) {
                const auto i = static_cast<std::size_t>(r);
                if (count[i] > 0 && (known[i] ? limit[i] : -1) <= level) {
                    below += count[i];
                }
            }
            if (level <= below) {
                full = true;
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "colony {}: room for one more of race {}: {}", c, race, !full);
    return !full;
}

// Queue items 0xFFFA..0xFFFC create a special pop of race 8 (job scientist / worker / farmer). Without room it replaces
// another pop (kind 9 first, then a flagged pop, a foreign pop, an own pop); when that cannot be done the item is
// refunded. Returns (refund, replaced): the item was not built; the no-room branch was taken.
std::pair<bool, bool> Economy::complete_troop(int c, int q) {
    const EmpireLayout& lay = layout_of(s_.players);
    auto& col = s_.colonies;
    const int own = owner(c);
    bool ok = true;
    bool replaced = false;
    int have = 0;
    for (int k = 0; k < col.u8(c, cPops); ++k) {
        if (EmpireLayout::kind_of(pop_word(c, k)) == lay.android()) {
            ++have;
        }
    }
    if (colony_race_max_pop(c, lay.android()) > have) {
        if (!room_for_another(c, lay.android())) {
            replaced = true;
            int cat9 = -1;
            int flagged = -1;
            int foreign = -1;
            int mine = -1;
            for (int k = col.u8(c, cPops) - 1; k >= 0; --k) {  // the lowest index of each kind wins
                const std::uint32_t w = pop_word(c, k);
                const int race = static_cast<int>(w & kPopRace);
                if (race == lay.native()) {
                    cat9 = k;
                } else if (race == lay.android()) {
                    continue;
                } else if ((w & kPopFlagged) != 0) {
                    flagged = k;
                } else if (race == own) {
                    mine = k;
                } else {
                    foreign = k;
                }
            }
            int pick_k = -1;
            for (const int cand : {cat9, flagged, foreign, mine}) {
                if (cand != -1) {
                    pick_k = cand;
                    break;
                }
            }
            if (pick_k == -1) {
                ok = false;
            } else {
                OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {}: colonist {} makes room for the new one", c, own,
                                   pick_k);
                s_.effects.push_back({EffectKind::pop_replaced, c, 0});
                s_.messages.emplace_back(own, colony_message(ColonyNote::pop_replaced, planet_of(c))
                                                  .b(4, static_cast<int>(pop_word(c, pick_k) & kPopRace)));
                remove_pop(c, pick_k);
            }
        }
    } else {
        ok = false;
    }
    OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {}: special colonist (queue code {:#x}): built={} replaced={}", c,
                       own, q, ok, replaced);
    if (!ok) {
        s_.effects.push_back({EffectKind::no_room, c, 0});
        s_.messages.emplace_back(own, colony_message(ColonyNote::no_room, planet_of(c)));
        return {true, replaced};
    }
    const int job = q == 0xFFFA ? 2 : (q == 0xFFFB ? 1 : 0);
    const int n = col.u8(c, cPops);
    set_pop_word(c, n,
                 static_cast<std::uint32_t>(layout_of(s_.players).android()) | kPopWorking | lay.home_bits(own) |
                     (static_cast<std::uint32_t>(job) << 7));
    col.w8(c, cPops, n + 1);
    return {false, replaced};
}

// BC in or out (negative) of the empire's treasury.
void Economy::treasury_add(int player, int amount) {
    s_.players.w32(player, pTreasury, static_cast<std::int64_t>(s_.players.u32(player, pTreasury)) + amount);
    OPENMOO2_LOG_TRACE("sim", "empire {}: treasury {:+} BC = {}", player, amount,
                       static_cast<std::int32_t>(s_.players.u32(player, pTreasury)));
}

// The money 1.31 pays when a new building, freighter fleet or spy is done; none with fix.turn.economy_step_first (the
// refunds of replaced buildings and of a spy without room are paid anyway).
void Economy::completion_money(int player, int amount) {
    if (s_.completion_pays_back) {
        treasury_add(player, amount);
    } else {
        OPENMOO2_LOG_DEBUG("sim", "empire {}: no {} BC back for a completion, the income was booked before it", player,
                           amount);
    }
}

// One more spy at home; the pool holds 63.
bool Economy::add_spy(int player) {
    constexpr int kSpies = 0xE57;
    const int count = (s_.players.u8_of(player, kSpies, player) & 0x3F) + 1;
    OPENMOO2_LOG_DEBUG("sim", "empire {}: spy number {} at home, room={}", player, count, count <= 0x3F);
    if (count > 0x3F) {
        return false;
    }
    s_.players.w8_of(player, kSpies, player, count);
    return true;
}

// Every place of `item` in the queue is closed up, together with the repeat markers behind it.
void queue_delete_item(RecordTable& colonies, int c, int item) {
    for (;;) {
        int k = -1;
        for (int j = 0; j < 7; ++j) {
            if (colonies.i16(c, cQueue0 + 2 * j) == item) {
                k = j;
                break;
            }
        }
        if (k == -1) {
            return;
        }
        OPENMOO2_LOG_TRACE("sim", "colony {}: item {} leaves place {} of the queue", c, item, k);
        for (;;) {
            for (int j = k; j < 6; ++j) {
                colonies.w16(c, cQueue0 + 2 * j, colonies.u16(c, cQueue0 + 2 * (j + 1)));
            }
            colonies.w16(c, cQueue0 + 12, 0xFFFF);
            if (colonies.u16(c, cQueue0 + 2 * k) != 0xFFF6) {
                break;
            }
        }
    }
}

void end_base_repeat(RecordTable& colonies, int c) {
    constexpr int kSlots = 7, kRepeat = -10;
    if (colonies.i16(c, cQueue0) != kColonyBaseBuilding || colonies.i16(c, cQueue1) != kRepeat ||
        colonies.u16(c, cCarry) != 0) {
        return;
    }
    OPENMOO2_LOG_DEBUG("sim", "colony {}: its base found no place, the repeat ends", c);
    for (int k = 0; k < kSlots; ++k) {
        colonies.w16(c, cQueue0 + 2 * k, k + 2 < kSlots ? colonies.u16(c, cQueue0 + 2 * (k + 2)) : 0xFFFF);
    }
}

// One bit per empire in each mask: who has a colony here, and which of them have certain buildings and technologies.
// Not logged: it runs for every star at once, and the values follow from the colonies.
void recalc_star_marks(RecordTable& stars, const RecordTable& planets, const RecordTable& colonies,
                       const RecordTable& players, int star) {
    constexpr int kStarOrbitsAt = 0x4A;
    for (const int off : {0x38, 0x39, 0x3E, 0x3D, 0x3B, 0x3C, 0x3F, 0x40}) {
        stars.set_mask(star, off, 0);
    }
    for (int k = 4; k >= 0; --k) {
        const int planet = stars.i16(star, kStarOrbitsAt + 2 * k);
        if (planet == -1) {
            continue;
        }
        const int colony = planets.i16(planet, 0);
        if (colony == -1) {
            continue;
        }
        const int owner = colonies.i8(colony, 0);
        const int bit = 1 << (owner & 31);
        const auto set_bit = [&](int off) { stars.add_to_mask(star, off, bit); };
        set_bit(0x38);
        if (colonies.u8(colony, 0x163) != 0) {
            set_bit(0x39);
        }
        if (colonies.u8(colony, 0x15E) != 0 || colonies.u8(colony, 0x13E) != 0 || colonies.u8(colony, 0x15F) != 0) {
            if (players.u8(owner, 0x1CB) == 3) {
                set_bit(0x3B);
            }
            if (players.u8(owner, 0x1C7) == 3) {
                set_bit(0x3C);
            }
        }
        if (colonies.u8(colony, 0x139) != 0) {
            set_bit(0x3F);
        }
        if (colonies.u8(colony, 0x144) != 0) {
            set_bit(0x40);
        }
        if (players.u8(owner, 0x17A) == 3) {
            set_bit(0x3E);
        }
        if (players.u8(owner, 0x1C1) == 3) {
            set_bit(0x3D);
        }
    }
}

// Moves the queue up over empty places and drops repeat markers that have become the first item.
void Economy::close_queue_gaps(int c) {
    auto& col = s_.colonies;
    const auto squeeze = [&col, c](int from) {
        for (int j = from; j < 6; ++j) {
            col.w16(c, cQueue0 + 2 * j, col.u16(c, cQueue0 + 2 * (j + 1)));
        }
        col.w16(c, cQueue0 + 12, kQueueNone);
    };
    // One pass over the seven slots: an empty slot is closed once (an empty slot moved into it stays).
    for (int j = 0; j < 7; ++j) {
        if (col.i16(c, cQueue0 + 2 * j) == -1) {
            squeeze(j);
        }
    }
    while (col.i16(c, cQueue0) == -10) {
        squeeze(0);
    }
    OPENMOO2_LOG_TRACE("sim", "colony {}: queue closed up, first item {}, second {}", c, col.i16(c, cQueue0),
                       col.i16(c, cQueue1));
}

// A building is finished: what it replaces, what it does at once (troops, planet, capital), then its presence byte and
// the marks of the star.
void Economy::add_building(int c, int id) {
    auto& col = s_.colonies;
    auto& pl = s_.planets;
    auto& st = s_.stars;
    constexpr int kPlType = 8, kPlFood = 0x0B, kPlTerraformed = 0x0C, kPlFlags = 0x10, kStarOrbit0 = 0x4A;
    const int own = owner(c);
    const int planet = planet_of(c);
    const int star = star_of(c);
    OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {}: building {} is finished (planet {}, star {})", c, own, id,
                       planet, star);
    const auto remove = [&](int other) {
        col.w8(c, cBuildings + other, 0);
        queue_delete_item(col, c, other);
    };
    bool present = true;      // the colony keeps the building
    bool marks = false;       // the star's summary masks are rebuilt
    bool clear_hold = false;  // the star's hold mask (+0x36) is cleared
    switch (id) {
        case 2: {  // tank barracks: at once up to two tanks
            col.w8(c, cTankCounter, 0);
            const int n = col.u8(c, cPops);
            const int limit = std::min(std::max(s_.players.u8(own, pFamous) != 0 ? n / 2 : n / 4, 1), 2);
            if (col.i16(c, cTanks) < limit) {
                col.w16(c, cTanks, limit);
            }
            break;
        }
        case 22: {  // infantry barracks: at once up to four units
            col.w8(c, cInfantryCounter, 0);
            const int n = col.u8(c, cPops);
            const int limit = std::min(std::max(s_.players.u8(own, pFamous) != 0 ? n : n / 2, 1), 4);
            if (col.i16(c, cInfantry) < limit) {
                col.w16(c, cInfantry, limit);
            }
            break;
        }
        case 3:
        case 14:
        case 45:
            marks = true;
            break;
        case 41:
            remove(8);
            remove(40);
            marks = true;
            clear_hold = true;
            break;
        case 8:
            remove(40);
            marks = true;
            clear_hold = true;
            break;
        case 40:
            marks = true;
            clear_hold = true;
            break;
        case 9:  // the new capital: the empire's other colonies drop the item
            s_.players.w16(own, pCapitalPlanet, planet);
            for (int k = s_.num_colonies - 1; k >= 0; --k) {
                if (k != c && col.u8(k, cOwner) == col.u8(c, cOwner)) {
                    queue_delete_item(col, k, 9);
                }
            }
            break;
        case 11:
            st.remove_from_mask(star, kStarArrivals, 1 << (own & 31));
            break;
        case 13:  // replaces ids 32 and 5, each refunded with its full cost
            if (has_building(c, 32)) {
                col.w8(c, cBuildings + 32, 0);
                treasury_add(own, pick(r_.building_cost, 32));
            }
            queue_delete_item(col, c, 32);
            if (has_building(c, 5)) {
                col.w8(c, cBuildings + 5, 0);
                treasury_add(own, pick(r_.building_cost, 5));
            }
            queue_delete_item(col, c, 5);
            break;
        case 17:  // an effective type 8 planet becomes type 9 (food per farmer follows)
            if (col.u8(c, cEffectiveType) == 8) {
                pl.w8(planet, kPlType, 9);
                const int food = pl.u8(planet, kPlFood) + pick(r_.climate_food, 9) - pick(r_.climate_food, 8);
                pl.w8(planet, kPlFood, std::clamp(food, 0, 0xFF));  // a mod may make the new climate poorer (#2258)
            }
            present = false;
            queue_delete_item(col, c, 44);
            break;
        case 23:
            remove(24);
            remove(28);
            clear_hold = true;
            break;
        case 24:
            remove(28);
            clear_hold = true;
            break;
        case 26:
        case 27:
        case 28:
        case 42:
            clear_hold = true;
            break;
        case 37:
            pl.w8(planet, kPlFood, pl.u8(planet, kPlFood) + 1);
            pl.w8(planet, kPlFlags, pl.u8(planet, kPlFlags) | 2);
            present = false;
            break;
        case 44: {  // terraforming by the effective type: 2 by the orbit (inner 3, outer 4, middle a draw)
            const int t = col.u8(c, cEffectiveType);
            // The planet's food byte is of its own climate, which on a shielded radiated planet is not the effective
            // one.
            const int was = pl.u8(planet, kPlType);
            if (t == 2) {
                const auto orbit = [&](int k) { return st.i16(star, kStarOrbit0 + 2 * k); };
                if (orbit(0) == planet || orbit(1) == planet) {
                    pl.w8(planet, kPlType, 3);
                } else if (orbit(3) == planet || orbit(4) == planet) {
                    pl.w8(planet, kPlType, 4);
                } else {
                    pl.w8(planet, kPlType, s_.rng.rnd(2) != 1 ? 4 : 3);
                }
            } else if (t == 3) {
                pl.w8(planet, kPlType, 7);
            } else if (t == 4) {
                pl.w8(planet, kPlType, 6);
            } else if (t >= 5 && t <= 7) {
                pl.w8(planet, kPlType, 8);
            }
            pl.w8(planet, kPlTerraformed, pl.u8(planet, kPlTerraformed) + 1);
            const int food =
                pl.u8(planet, kPlFood) + pick(r_.climate_food, pl.u8(planet, kPlType)) - pick(r_.climate_food, was);
            pl.w8(planet, kPlFood, std::clamp(food, 0, 0xFF));  // one byte; a mod can go below nothing (#2258)
            present = false;
            break;
        }
        case 48: {  // a gas giant (size 4) or else an asteroid field (size 3) of the star becomes a planet
            int target = -1;
            int size = 0;
            for (const int kind : {2, 1}) {
                for (int k = 4; k >= 0 && target == -1; --k) {
                    const int q = st.i16(star, kStarOrbit0 + 2 * k);
                    if (q != -1 && pl.u8(q, 4) == kind) {
                        target = q;
                        size = kind == 2 ? 4 : 3;
                    }
                }
                if (target != -1) {
                    break;
                }
            }
            if (target != -1) {
                pl.w8(target, 4, 3);
                pl.w8(target, 6, 1);
                pl.w8(target, 7, 0);
                pl.w8(target, 5, size);
                pl.w8(target, kPlType, 2);
                const int r = static_cast<int>(s_.rng.rnd(3));
                pl.w8(target, 0x0A, 2);
                pl.w8(target, kPlFood, 0);
                pl.w8(target, 9, r - 1);
                pl.w8(target, kPlTerraformed, 0);
                pl.w8(target, 0x0D, pick(r_.size_farms, size));
                pl.w8(target, kPlFlags, 0);
                pl.w8(target, 0x0E, pick(r_.size_pop_base, size));
            }
            present = false;
            break;
        }
        default:
            break;
    }
    if (present) {
        col.w8(c, cBuildings + id, 1);
    }
    if (marks) {
        recalc_star_marks(st, pl, col, s_.players, star);
        if (id == 45) {
            s_.effects.push_back({EffectKind::fleet_etas, c, own});
        }
    }
    if (clear_hold) {
        st.set_mask(star, kStarBlockadeMark, 0);
    }
}

// See the header.
void Economy::release_queued_ship(int ship) {
    s_.ships.w8(ship, kShipMode, kShipModeFree);
    s_.ships.w16(ship, kShipStar, 0xFFFF);
    const int officer = s_.ships.i16(ship, kShipOfficer);
    if (!r_.fix_lost_refit_officer || officer < 0 || officer >= kLeaderSlotCount) {
        return;
    }
    constexpr int kLeaderPlace = 0x35, kLeaderOnTheWay = 0x37, kLeaderState = 0x39;
    s_.ships.w16(ship, kShipOfficer, 0xFFFF);
    if (s_.leaders.i16(officer, kLeaderPlace) == ship &&
        !(r_.fix_gone_stays_gone && stays_gone(s_.leaders, s_.ships, officer))) {
        s_.leaders.w8(officer, kLeaderState, 0);
        s_.leaders.w8(officer, kLeaderOnTheWay, 0);
        s_.leaders.w16(officer, kLeaderPlace, 0xFFFF);
        OPENMOO2_LOG_DEBUG("sim", "ship {} is lost with its yard: officer {} goes to the pool", ship, officer);
    }
}

// A building is gone (sold, bombed, replaced): the queue items that needed it go too. True: the caller calculates the
// colony again.
bool Economy::remove_building(int c, int id) {
    auto& col = s_.colonies;
    OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {}: building {} is gone", c, owner(c), id);
    col.w8(c, cBuildings + id, 0);
    // Queue slots holding a ship that `drop` matches lose it (0xB1E19: the ship is released, the slot closed up);
    // the slot is looked at again after a removal.
    const auto release_queued = [&](auto drop) {
        for (int k = 0; k < 7; ++k) {
            const int q = col.i16(c, cQueue0 + 2 * k);
            if (q > -100 || !drop(-(q + 100))) {
                continue;
            }
            release_queued_ship(-(q + 100));
            for (;;) {
                for (int j = k; j < 6; ++j) {
                    col.w16(c, cQueue0 + 2 * j, col.u16(c, cQueue0 + 2 * (j + 1)));
                }
                col.w16(c, cQueue0 + 12, kQueueNone);
                if (col.u16(c, cQueue0 + 2 * k) != 0xFFF6) {
                    break;
                }
            }
            --k;
        }
    };
    bool marks = false;
    switch (id) {
        case 8:
        case 40:
        case 41:
            release_queued([this](int s) { return s_.ships.u8(s, kShipHull) >= 2; });
            marks = true;
            break;
        case 3:
        case 14:
        case 45:
            marks = true;
            break;
        case 9:
            s_.notes.emplace_back("colony " + std::to_string(c) +
                                  " lost its capital building: the new capital (0xECB65) is not ported");
            return false;
        case 22:
            release_queued([this](int s) { return s_.ships.u8(s, kShipKind) == 2; });
            return false;
        case 23:
        case 24:
        case 28:
            if (s_.planets.u8(planet_of(c), 8) < 2) {
                queue_delete_item(col, c, 0x2C);
            }
            [[fallthrough]];
        case 15:
            s_.notes.emplace_back("colony " + std::to_string(c) + " lost building " + std::to_string(id) +
                                  ": the pop limit check after it (0xEC97C) is not ported");
            return true;
        default:
            return false;
    }
    if (marks) {
        recalc_star_marks(s_.stars, s_.planets, col, s_.players, star_of(c));
        if (id == 45) {
            s_.effects.push_back({EffectKind::fleet_etas, c, owner(c)});
        }
    }
    return false;
}

// The automatic builder fills the queue; false without the planner.
bool Economy::autobuild(int c) {
    OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {}: automatic builder, available={}", c, owner(c),
                       static_cast<bool>(queue_routines_.autobuild));
    s_.effects.push_back({EffectKind::autobuild, c, 0});
    if (!queue_routines_.autobuild) {
        return false;
    }
    queue_routines_.autobuild(c);
    return true;
}

// Building `id` at the head of the queue is done. A repeat marker behind it keeps it there only when the colony can
// build it again: 44 and 48 while they have something left to change. A building that now stands cannot, and 11 stands
// until its base is used; opt.colony.repeat_settlement_base goes on with 11 while the star has a place for another
// base (#2282). 44 leaves the queue when it has nothing left to change, and 48 leaves the queues of the whole star when
// no planet there can be changed any more (0xE116F).
void Economy::building_completed(int c, int id) {
    auto& col = s_.colonies;
    if (col.i16(c, cQueue1) != -10) {
        col.w16(c, cQueue0, kQueueNone);
    } else if (!queue_routines_.can_build) {
        s_.notes.emplace_back("completion of a repeated building is not modelled");
    } else {
        if (col.u8(c, cInactive) == 0) {
            queue_routines_.step_and_shipping(c);
        }
        player_stats(owner(c));
        // The places without those of the bases that are finished, ordered in the star's other own colonies or further
        // back in this queue.
        bool next_base = false;
        if (r_.repeat_settlement_base && id == kColonyBaseBuilding) {
            int ordered = 0;
            for (int k = 2; k < 7; ++k) {
                ordered += col.i16(c, cQueue0 + 2 * k) == kColonyBaseBuilding ? 1 : 0;
            }
            next_base = cmd::free_planets_at_star(s_, c, true) > ordered;
        }
        if (!next_base && queue_routines_.can_build(c, col.i16(c, cQueue0)) == 0) {
            col.w16(c, cQueue0, kQueueNone);
        }
    }
    if (id == 0x2C) {
        s_.effects.push_back({EffectKind::check_can_build, c, id});
        if (queue_routines_.can_build && queue_routines_.can_build(c, id) == 0) {
            queue_delete_item(col, c, id);
        }
    } else if (id == 0x30) {
        s_.effects.push_back({EffectKind::delete_obsolete_planets, c, 0});
        if (!queue_routines_.can_build) {
            return;
        }
        constexpr int kStarOrbit0 = 0x4A, kPlKind = 4;
        const int star = star_of(c);
        std::array<int, 5> planets{};
        for (int o = 0; o < 5; ++o) {
            planets[static_cast<std::size_t>(o)] = s_.stars.i16(star, kStarOrbit0 + 2 * o);
        }
        if (std::ranges::any_of(planets, [this](int p) {
                return p != -1 && (s_.planets.u8(p, kPlKind) == 1 || s_.planets.u8(p, kPlKind) == 2);
            })) {
            return;
        }
        for (const int p : planets) {
            if (const int other = p == -1 ? -1 : s_.planets.i16(p, 0); other != -1) {
                queue_delete_item(col, other, id);
            }
        }
    }
}

// See the header. The progress is set to what the item costs, so the turn's own step finishes it.
bool Economy::finish_first_item(int c) {
    auto& col = s_.colonies;
    const int q = col.i16(c, cQueue0);
    if ((q & 0xFFFF) >= kHousingWord || production_blackout(c)) {
        return false;
    }
    col.w16(c, cProgress, std::max(s16(product_cost(c, q)), 0));
    col.w16(c, cCarry, 0);
    apply_production(c, false);
    return true;
}

// Turn step 4: the colony adds its production surplus to the stored progress of the first queue item; when the cost is
// reached the item is completed (buildings, freighters, spies, special pops; ships are not modelled) and the cost taken
// off. Queue editing, building effects and messages are listed in the effects only.
void Economy::apply_production(int c, bool spy_added) {
    auto& col = s_.colonies;
    auto& pl = s_.players;
    if (production_blackout(c)) {
        OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {}: no production in a blackout", c, owner(c));
        return;
    }
    const int own = owner(c);
    if (col.u8(c, cAutobuild) != 0 && col.u16(c, cQueue0) >= kHousingWord) {
        autobuild(c);
    }
    const int q = col.u16(c, cQueue0);
    const int cost = s16(product_cost(c, col.i16(c, cQueue0)));
    col.w16(c, cBuilt, 0xFFFF);
    // Nothing to build, trade goods or housing; housing ends when the planet is full.
    if (q >= kHousingWord) {
        if (q > kHousingWord) {
            return;
        }
        if (col.u8(c, cPops) != (s16(max_pop_for_player(planet_of(c), own)) & 0xFFFF)) {
            return;
        }
        OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {}: full, housing ends", c, own);
        col.w16(c, cBuilt, kHousingWord);
        col.w16(c, cQueue0, kQueueNone);
        s_.effects.push_back({EffectKind::fix_queue, c, 0});
        if (building_routines_) {
            close_queue_gaps(c);
        }
        return;
    }
    int progress = col.i16(c, cProgress) + col.i16(c, cCarry);
    col.w16(c, cCarry, 0);
    if (col.u8(c, cIndustryUpkeep) < col.i16(c, cIndustry)) {
        progress += col.i16(c, cIndustry) - col.u8(c, cIndustryUpkeep);
    }
    OPENMOO2_LOG_TRACE("sim", "colony {} of empire {}: item {} has {} of {} production", c, own, col.i16(c, cQueue0),
                       progress, cost);
    // A finished settlement base still waits for its planet: the next one would be built over it and lost, so it waits
    // with its production (#2474). Computer empires keep the original's way.
    constexpr int kBaseReady = 0x136 + kColonyBaseBuilding;
    if (r_.repeat_settlement_base && cost <= progress && q == kColonyBaseBuilding && col.u8(c, kBaseReady) != 0 &&
        !is_ai(own)) {
        OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {}: its next base waits for the one that is finished", c, own);
        col.w16(c, cProgress, progress < 0x7FFF ? progress : 0x7FFF);
        return;
    }
    if (cost <= progress) {
        const int qs = col.i16(c, cQueue0);
        Message done = colony_message(ColonyNote::produced, planet_of(c)).w(4, qs);
        if (qs < -99 && s_.ships.u8(-(qs + 100), kShipMode) == kShipModeRefit) {
            done = refit_message(done);
        }
        if (col.i16(c, cQueue1) == -1) {
            col.w16(c, cBuilt, q);
        }
        // The item takes effect: a building, a ship, or one of the special items.
        bool refund = false;
        if (qs > 0 && qs < 0x31) {
            s_.effects.push_back({EffectKind::add_building, c, qs});
            if (building_routines_) {
                add_building(c, qs);
            }
            completion_money(own, s16(r_.building_upkeep[static_cast<std::size_t>(qs)]));
            building_completed(c, qs);
        } else if (qs < -99) {
            complete_ship(c, qs);
            s_.effects.push_back({EffectKind::ship_completion, c, 0});
        } else {
            bool replaced = false;
            bool next_moved_up = false;  // the queue's first place holds the next item already
            if (q == 0xFFF1) {
                pl.w16(own, 0x36, sum_held(s_.ships, pl.u16(own, 0x36) + 5));  // #1764
                completion_money(own, 5);
            } else if (q == 0xFFF9) {
                const bool room = spy_added || (spy_routine_ && add_spy(own));
                if (!room) {
                    // 1.31 pays 100 BC for 100 production and loses the item that moves up; trade goods pay one BC for
                    // two, or for one to a race with the trading trait (money_breakdown).
                    const int as_goods = pl.u8(own, pTradePick) != 0 ? cost : cost / 2;
                    treasury_add(own, r_.fix_spy_without_room ? as_goods : 100);
                    s_.effects.push_back({EffectKind::delete_from_queue, c, -7});
                    if (building_routines_) {  // no room: every spy leaves the queue, and the item that moves up is
                                               // lost
                        queue_delete_item(col, c, -7);
                        next_moved_up = r_.fix_spy_without_room;
                    }
                    if (r_.fix_spy_without_room) {
                        done.w(4, kQueueTradeGoods);     // the summary says that it was sold, not that a spy is ready
                        col.w16(c, cBuilt, kQueueNone);  // and so does the colony when it is opened (#2891)
                    }
                }
                if (room || !r_.fix_spy_without_room) {
                    completion_money(own, 1);
                }
            } else if (q >= 0xFFFA && q <= 0xFFFC) {
                std::tie(refund, replaced) = complete_troop(c, q);
            }
            if (refund) {
                progress += cost;
            }
            if (next_moved_up) {
                OPENMOO2_LOG_DEBUG("sim", "colony {}: no room for a spy, item {} is next", c, col.i16(c, cQueue0));
            } else if (col.i16(c, cQueue1) != -10) {
                col.w16(c, cQueue0, kQueueNone);
            } else if (replaced) {
                col.w16(c, cQueue0, kQueueNone);
                col.w16(c, cQueue1, kQueueNone);
            }
        }
        // What is left over counts for the next item.
        progress -= cost;
        s_.effects.push_back({EffectKind::fix_queue, c, 0});
        if (building_routines_) {
            close_queue_gaps(c);
        }
        if (col.i16(c, cQueue0) == -1 && col.u8(c, cAutobuild) != 0) {
            autobuild(c);
            done.b(9, 1);
        }
        OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {}: item {} done for {}, refund={}, {} left, next item {}", c,
                           own, qs, cost, refund, progress, col.i16(c, cQueue0));
        s_.messages.emplace_back(own, done.w(6, col.i16(c, cQueue0)));
    }
    col.w16(c, cProgress, progress < 0x7FFF ? progress : 0x7FFF);
}

}  // namespace openmoo2::sim
