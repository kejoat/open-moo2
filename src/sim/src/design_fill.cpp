// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Sensible ships for the free design slots (#700, docs/design/design-fill.md): which hulls, the computer players'
// design routine, and what makes its result a design the player could have made on the design screen.
#include "openmoo2/sim/design_fill.hpp"

#include <algorithm>
#include <format>
#include <optional>
#include <string>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "ship_design_internal.hpp"

namespace openmoo2::sim {
using namespace dsg;

namespace {

constexpr int kDesigns = 0x326;              // the design records in the player record
constexpr int kTechLargeHull = 0xBA;         // hull class 4 (state byte +0x1D1)
constexpr int kTechLargestHull = 0x37;       // hull class 5 (+0x14E)
constexpr int kTechPlainWithMissiles = 100;  // decides between the two plain kinds, as in ai_design_class
constexpr int kKindPlainMissiles = 0, kKindPlain = 3;
constexpr int kBestDesigner = 4;        // the difficulty the routine designs for: its best choice of weapons
constexpr int kWarships = 4;            // warships of so many hull classes, and a scout
constexpr int kDrafts = 8;              // drafts per ship until one is legal
constexpr std::uint32_t kStream = 700;  // start of the routine's own random numbers
constexpr int kStandardRack = 5;        // shots of a missile when the routine names no rack of the screen

// A wanted ship.
struct Wish {
    int hull = 0;
    bool scout = false;
};

// Whether the empire has the technology of a hull class; the first four need none.
bool hull_known(const RecordTable& players, int player, int hull) {
    const auto known = [&](int tech) { return players.u8(player, kPlTechState + tech) == 3; };
    return hull < 4 || (hull == 4 ? known(kTechLargeHull) : known(kTechLargestHull));
}

int slot_byte(const RecordTable& players, int player, int slot, int offset) {
    return players.u8(player, kDesigns + kDesignRecord * slot + offset);
}

bool armed(const RecordTable& players, int player, int slot) {
    for (int j = 0; j < kSlots; ++j) {
        if (slot_byte(players, player, slot, kDWeapons + 8 * j) != 0) {
            return true;
        }
    }
    return false;
}

// The ships for the free slots: the largest hull first, the scout last, without what the other designs cover.
std::vector<Wish> wishes(const RecordTable& players, int player, const DesignSlots& free) {
    std::vector<Wish> out;
    for (int hull = kDesignLargestHull; hull >= 0 && std::ssize(out) < kWarships; --hull) {
        if (hull_known(players, player, hull)) {
            out.push_back({.hull = hull});
        }
    }
    out.push_back({.hull = 0, .scout = true});
    std::ptrdiff_t slots = 0;
    for (int k = 0; k < kDesignScreenSlots; ++k) {
        if (free[static_cast<std::size_t>(k)]) {
            ++slots;
            continue;
        }
        // An unarmed ship of the smallest hull is the player's scout.
        const int hull = slot_byte(players, player, k, kDHull);
        const bool scout = hull == 0 && !armed(players, player, k);
        const auto same = std::ranges::find_if(out, [&](const Wish& w) { return w.hull == hull && w.scout == scout; });
        if (same != out.end()) {
            out.erase(same);
        }
    }
    if (std::ssize(out) > slots) {
        out.resize(static_cast<std::size_t>(slots));
    }
    // In the build list the small ships stand first, the scout before all.
    std::ranges::stable_sort(
        out, [](const Wish& a, const Wish& b) { return std::pair{a.hull, !a.scout} < std::pair{b.hull, !b.scout}; });
    return out;
}

// The tables as the routine shall see them: every empire is the player's own, so nothing the player does not know about
// the others (their shields, drives, technologies) shapes his ships.
DesignState own_view(const DesignState& state, int player) {
    DesignState s = state;
    for (int q = 0; q < s.num_players; ++q) {
        for (int k = 0; q != player && k < s.players.record_size(); ++k) {
            s.players.w8(q, k, s.players.u8(player, k));
        }
    }
    s.current = player;
    s.tactical_off = 0;
    return s;
}

// Takes out of a design record what the design screen does not offer: other arcs, ammunition and modifications.
void make_legal(const DesignRules& rules, const DesignState& state, const ShipDesign& sd, int player, RecordTable& d) {
    int once = 0;
    for (int j = 0; j < kSlots; ++j) {
        const int o = kDWeapons + 8 * j;
        const int id = d.i16(0, o);
        const bool twice = id == kWeaponOncePerDesign && ++once > 1;
        if (id <= 0 || id > kWeaponOncePerDesign || twice || d.u8(0, o + 3) == 0) {
            for (int k = 0; k < 8; ++k) {
                d.w8(0, o + k, 0);
            }
            continue;
        }
        const int kind = rules.weapon[static_cast<std::size_t>(id)][1];
        if (kind != kKindBeam) {
            d.w8(0, o + 4, kArcAllRound);
        }
        const bool rack = std::ranges::find(kDesignRacks, d.u8(0, o + 7)) != kDesignRacks.end();
        d.w8(0, o + 7, kind != kKindMissile ? 0 : rack ? d.u8(0, o + 7) : kStandardRack);
        d.w16(0, o + 5, d.u16(0, o + 5) & offered_mods(rules, sd, state.players, player, id));
    }
}

// Uses the hull up: weapons out while it is too full, then one more of each weapon in turn while one fits.
void use_space(DesignEditor& ship) {
    for (int j = kSlots - 1; j >= 0; --j) {
        while (!ship.view().can_build && ship.remove_weapon(j)) {
        }
    }
    bool more = ship.view().can_build;
    while (more) {
        more = false;
        for (int j = 0; j < kSlots; ++j) {
            more = (ship.weapon_at(j) != 0 && ship.add_weapon(j)) || more;
        }
    }
}

// One ship; nothing when no draft is one the design screen would take.
std::optional<DesignSpec> design_ship(const DesignRules& rules, const CombatRules& combat, const DesignState& own,
                                      int player, int slot, const Wish& wish) {
    // The slot is empty for the check: nothing may be allowed only because an old design had it.
    constexpr int kSlot = 0;
    DesignState blank = own;
    const RecordTable nothing(kDesignRecord, 1);
    ShipDesign(rules, blank).slot_store(player, kSlot, nothing);
    std::string why;
    for (int n = 0; n < kDrafts; ++n) {
        DesignState s = blank;
        s.rng = Rng{kStream + static_cast<std::uint32_t>(16 * wish.hull + n)};
        const bool missiles = s.players.u8(player, kPlTechState + kTechPlainWithMissiles) == 3;
        s.asked_kind = wish.scout ? -1 : missiles ? kKindPlainMissiles : kKindPlain;
        ShipDesign sd(rules, s);
        RecordTable d(kDesignRecord, 1);
        sd.ai_design_ship(player, d, wish.hull, wish.scout ? kScoutDesign : 0, kBestDesigner, {});
        make_legal(rules, s, sd, player, d);
        sd.slot_store(player, kSlot, d);
        DesignEditor ship(rules, combat, s, player, kSlot);
        if (!wish.scout) {
            ship.set_hull(wish.hull);  // the default name of the design screen
        }
        use_space(ship);
        DesignSpec spec = ship.spec();
        if (spec.name.empty()) {
            spec.name = std::format("Design {}", slot + 1);  // the player's data has no name for it
        }
        const auto refused = check_design(rules, blank, player, kSlot, spec);
        if (!refused) {
            return spec;
        }
        why = *refused;
        OPENMOO2_LOG_DEBUG("sim", "empire {}: draft {} of hull {} not used: {}", player, n, wish.hull, why);
    }
    OPENMOO2_LOG_WARN("sim", "empire {}: no legal design of hull {} in {} drafts: {}", player, wish.hull, kDrafts, why);
    return std::nullopt;
}

// Whether the slot holds exactly this ship already, equipment included; only its cost and its date do not count.
bool holds(const DesignRules& rules, const DesignState& state, int player, int slot, const DesignSpec& spec) {
    DesignState after = state;
    store_design(rules, after, player, slot, spec);
    for (int k = 0; k < kDCost; ++k) {
        if (slot_byte(after.players, player, slot, k) != slot_byte(state.players, player, slot, k)) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool design_slot_empty(const RecordTable& players, int player, int slot) {
    bool empty = slot_byte(players, player, slot, 0) == 0 && !armed(players, player, slot);
    for (int k = kDSpecials; k < kDWeapons; ++k) {
        empty = empty && slot_byte(players, player, slot, k) == 0;
    }
    return empty;
}

std::vector<DesignFill> plan_design_fill(const DesignRules& design, const CombatRules& combat, const DesignState& state,
                                         int player, const DesignSlots& free) {
    const std::vector<Wish> list = wishes(state.players, player, free);
    const DesignState own = own_view(state, player);
    std::vector<DesignFill> out;
    std::size_t next = 0;
    for (int k = 0; k < kDesignScreenSlots && next < list.size(); ++k) {
        if (!free[static_cast<std::size_t>(k)]) {
            continue;
        }
        auto spec = design_ship(design, combat, own, player, k, list[next++]);
        if (spec && !holds(design, state, player, k, *spec)) {
            out.push_back({.slot = static_cast<std::uint8_t>(k), .design = std::move(*spec)});
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {}: {} designs planned for the free slots", player, out.size());
    return out;
}

}  // namespace openmoo2::sim
