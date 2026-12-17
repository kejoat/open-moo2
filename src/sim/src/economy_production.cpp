// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Economy: completion of the first queue item at the turn step (docs/re/economy.md "Production"): cost, progress,
// buildings, freighters, spies, special pops and ships (docs/re/build-screen.md "Ships in the queue"). Not modelled
// (listed as effects): queue editing, the automatic builder and the building routine's own changes.
#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <tuple>

#include "economy_internal.hpp"
#include "openmoo2/sim/economy.hpp"

namespace openmoo2::sim {
using namespace econ;

namespace {
constexpr std::uint32_t kPopRace = 0xF;
constexpr std::uint32_t kPopWorking = 0x200;
constexpr std::uint32_t kPopFlagged = 0x400;
constexpr int kQueueNone = 0xFFFF;
constexpr int kQueueHousing = 0xFFFD;
constexpr int kPlayerDesign0 = 0x326, kDesignBytes = 99, kPlayerNameCounts = 0x578;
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

// Create_Ship_: the first slot of the empire that is free (mode 5) or beyond the ship count.
int Economy::create_ship(int player, int design_slot, int colony, bool count_names) {
    auto& ships = s_.ships;
    const int star = s_.planets.u8(planet_of(colony), 2);
    int i = 0;
    while (i < kShipSlotCount) {
        if (ships.i8(i, kShipOwner) == player && (ships.u8(i, kShipMode) == kShipModeFree || s_.num_ships <= i)) {
            break;
        }
        ++i;
    }
    if (i >= kShipSlotCount) {
        return -1;
    }
    if (s_.num_ships <= i) {
        s_.num_ships = i + 1;
    }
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
    s_.stars.w8(star, kStarBlockadeMark, 0);
    const int kind = ships.u8(s, kShipKind);
    if (kind == 1 || kind == 4) {
        s_.stars.w8(star, kStarArrivals, s_.stars.u8(star, kStarArrivals) | (1 << (ships.u8(s, kShipOwner) & 7)));
    }
    // Fix_Colony_Queue: close the gaps, then drop repeat markers that ended up first.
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
    const int cost = s16(product_cost(c, q));
    if (progress >= cost) {
        return 0;
    }
    const int half = td(cost, 2);
    const int tenth = td(cost, 10);
    if (progress >= half) {
        return (cost - progress) * r_.buy_rate[0];
    }
    const int total = (cost - half) * r_.buy_rate[0];
    if (progress < tenth) {
        return total + (half - tenth) * r_.buy_rate[1] + (tenth - progress) * r_.buy_rate[2];
    }
    return total + (half - progress) * r_.buy_rate[1];
}

int Economy::cost_to_buy(int c) const {
    return cost_to_buy(c, s_.colonies.i16(c, cQueue0), s_.colonies.i16(c, cProgress));
}

// BC a queue item costs the colony (q = the s16 queue code): buildings with their discounts, ship and design costs
// from their records, the fixed costs of the special items.
int Economy::product_cost(int c, int q) const {
    const int own = owner(c);
    if (q >= 1 && q <= 0x30) {
        const int cost = r_.building_cost[static_cast<std::size_t>(q)];
        if (q == 8) {
            return has_building(c, 40) ? cost - 400 : cost;
        }
        if (q == 0x17) {
            if (has_building(c, 24)) {
                return cost - 200;
            }
        } else if (q != 0x18) {
            if (q == 0x29) {
                if (has_building(c, 8)) {
                    return cost - 1000;
                }
                return has_building(c, 40) ? cost - 400 : cost;
            }
            return q == 0x2C ? cost + s_.planets.u8(planet_of(c), 0x0C) * 250 : cost;
        }
        return has_building(c, 28) ? cost - 80 : cost;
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
        return knows(player, techPopPlus5) ? v + 5 : v;
    }
    if (s_.colonies.u8(idx, cPops) == 0) {
        return colony_race_max_pop(idx, player);
    }
    std::array<bool, 16> present{};
    for (int k = 0; k < s_.colonies.u8(idx, cPops); ++k) {
        present[pop_word(idx, k) & kPopRace] = true;
    }
    int best = 0;
    for (int r = 0; r < 10; ++r) {
        if (present[static_cast<std::size_t>(r)]) {
            best = std::max(best, colony_race_max_pop(idx, r));
        }
    }
    return best;
}

// Whether one more pop of `race` fits: for every population level from the race's limit up, the pops whose race
// limit is at or below that level must stay below the level.
bool Economy::room_for_another(int c, int race) const {
    constexpr int kLevels = 0x2A;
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
            for (int r = 0; r < 10; ++r) {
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
    return !full;
}

// Queue items 0xFFFA..0xFFFC create a special pop of race 8 (job scientist / worker / farmer). Without room it replaces
// another pop (kind 9 first, then a flagged pop, a foreign pop, an own pop); when that cannot be done the item is
// refunded. Returns (refund, replaced): the item was not built; the no-room branch was taken.
std::pair<bool, bool> Economy::complete_troop(int c, int q) {
    auto& col = s_.colonies;
    const int own = owner(c);
    bool ok = true;
    bool replaced = false;
    int have = 0;
    for (int k = 0; k < col.u8(c, cPops); ++k) {
        if ((pop_word(c, k) & kPopRace) == 8) {
            ++have;
        }
    }
    if (colony_race_max_pop(c, 8) > have) {
        if (!room_for_another(c, 8)) {
            replaced = true;
            int cat9 = -1;
            int flagged = -1;
            int foreign = -1;
            int mine = -1;
            for (int k = col.u8(c, cPops) - 1; k >= 0; --k) {  // the lowest index of each kind wins
                const std::uint32_t w = pop_word(c, k);
                const int race = static_cast<int>(w & kPopRace);
                if (race == 9) {
                    cat9 = k;
                } else if (race == 8) {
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
                s_.effects.push_back({EffectKind::pop_replaced, c, 0});
                remove_pop(c, pick_k);
            }
        }
    } else {
        ok = false;
    }
    if (!ok) {
        s_.effects.push_back({EffectKind::no_room, c, 0});
        return {true, replaced};
    }
    const int job = q == 0xFFFA ? 2 : (q == 0xFFFB ? 1 : 0);
    const int n = col.u8(c, cPops);
    set_pop_word(
        c, n, 8U | kPopWorking | (static_cast<std::uint32_t>(own & 7) << 4) | (static_cast<std::uint32_t>(job) << 7));
    col.w8(c, cPops, n + 1);
    return {false, replaced};
}

void Economy::treasury_add(int player, int amount) {
    s_.players.w32(player, pTreasury, static_cast<std::int64_t>(s_.players.u32(player, pTreasury)) + amount);
}

bool Economy::add_spy(int player) {
    const int slot = 0xE57 + player;
    const int count = (s_.players.u8(player, slot) & 0x3F) + 1;
    if (count > 0x3F) {
        return false;
    }
    s_.players.w8(player, slot, count);
    return true;
}

// Turn step 4: the colony adds its production surplus to the stored progress of the first queue item; when the cost is
// reached the item is completed (buildings, freighters, spies, special pops; ships are not modelled) and the cost taken
// off. Queue editing, building effects and messages are listed in the effects only.
void Economy::apply_production(int c, bool spy_added) {
    auto& col = s_.colonies;
    auto& pl = s_.players;
    if (production_blackout(c)) {
        return;
    }
    const int own = owner(c);
    const int q = col.u16(c, cQueue0);
    if (col.u8(c, cAutobuild) != 0 && q >= kQueueHousing) {
        s_.effects.push_back({EffectKind::autobuild, c, 0});
    }
    const int cost = s16(product_cost(c, col.i16(c, cQueue0)));
    col.w16(c, cBuilt, 0xFFFF);
    if (q >= kQueueHousing) {
        if (q > kQueueHousing) {
            return;
        }
        if (col.u8(c, cPops) != (s16(max_pop_for_player(planet_of(c), own)) & 0xFFFF)) {
            return;
        }
        col.w16(c, cBuilt, kQueueHousing);
        col.w16(c, cQueue0, kQueueNone);
        s_.effects.push_back({EffectKind::fix_queue, c, 0});
        return;
    }
    int progress = col.i16(c, cProgress) + col.i16(c, cCarry);
    col.w16(c, cCarry, 0);
    if (col.u8(c, cIndustryUpkeep) < col.i16(c, cIndustry)) {
        progress += col.i16(c, cIndustry) - col.u8(c, cIndustryUpkeep);
    }
    if (cost <= progress) {
        const int qs = col.i16(c, cQueue0);
        if (col.i16(c, cQueue1) == -1) {
            col.w16(c, cBuilt, q);
        }
        bool refund = false;
        if (qs > 0 && qs < 0x31) {
            s_.effects.push_back({EffectKind::add_building, c, qs});
            treasury_add(own, s16(r_.building_upkeep[static_cast<std::size_t>(qs)]));
            if (col.i16(c, cQueue1) == -10) {
                s_.notes.emplace_back("completion of a repeated building is not modelled");
            } else {
                col.w16(c, cQueue0, kQueueNone);
            }
            if (qs == 0x2C) {
                s_.effects.push_back({EffectKind::check_can_build, c, 0x2C});
            } else if (qs == 0x30) {
                s_.effects.push_back({EffectKind::delete_obsolete_planets, c, 0});
            }
        } else if (qs < -99) {
            complete_ship(c, qs);
            s_.effects.push_back({EffectKind::ship_completion, c, 0});
        } else {
            bool replaced = false;
            if (q == 0xFFF1) {
                pl.w16(own, 0x36, pl.u16(own, 0x36) + 5);
                treasury_add(own, 5);
            } else if (q == 0xFFF9) {
                if (!spy_added && !(spy_routine_ && add_spy(own))) {
                    treasury_add(own, 100);
                    s_.effects.push_back({EffectKind::delete_from_queue, c, -7});
                }
                treasury_add(own, 1);
            } else if (q >= 0xFFFA && q <= 0xFFFC) {
                std::tie(refund, replaced) = complete_troop(c, q);
            }
            if (refund) {
                progress += cost;
            }
            if (col.i16(c, cQueue1) != -10) {
                col.w16(c, cQueue0, kQueueNone);
            } else if (replaced) {
                col.w16(c, cQueue0, kQueueNone);
                col.w16(c, cQueue1, kQueueNone);
            }
        }
        progress -= cost;
        s_.effects.push_back({EffectKind::fix_queue, c, 0});
        if (col.i16(c, cQueue0) == -1 && col.u8(c, cAutobuild) != 0) {
            s_.effects.push_back({EffectKind::autobuild, c, 0});
        }
    }
    col.w16(c, cProgress, progress < 0x7FFF ? progress : 0x7FFF);
}

}  // namespace openmoo2::sim
