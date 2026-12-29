// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Sensible ships for the free design slots (#700, docs/design/design-fill.md): which hulls, the computer players'
// design routine, and what makes its result a design the player could have made on the design screen.
#include "openmoo2/sim/design_fill.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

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
constexpr int kBestDesigner = 4;         // the difficulty the routine designs for: its best choice of weapons
constexpr int kWarships = 4;             // warships of so many hull classes, and a scout
constexpr int kDrafts = 8;               // drafts per ship until one is legal
constexpr std::uint32_t kStream = 700;   // start of the routine's own random numbers
constexpr int kStandardRack = 5;         // shots of a missile when the routine names no rack of the screen
constexpr int kSystemWithoutShield = 7;  // rules every shield out (DesignEditor::shield_box_opens)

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

// Whether a weapon can be fired at ships: beams, missiles, torpedoes, fighters and the special weapons that do damage.
// Bombs work against planets only.
bool at_ships(const DesignRules& rules, int weapon) {
    constexpr int kKindFighter = 4, kTopDamage = 5;
    if (weapon <= 0 || weapon >= kDesignWeapons) {
        return false;
    }
    const auto& row = rules.weapon[static_cast<std::size_t>(weapon)];
    return row[1] != kKindBomb && (row[1] <= kKindTorpedo || row[1] == kKindFighter || row[kTopDamage] > 0);
}

// The place of a missile's ammunition in the rack list.
int rack_of(int ammo) {
    const auto at = std::ranges::find(kDesignRacks, ammo);
    return at == kDesignRacks.end() ? 1 : static_cast<int>(at - kDesignRacks.begin());
}

// The weapon of a stack as the box would store it, without its modifications.
DesignWeaponChoice plain_of(const DesignWeaponSpec& w) {
    return {.weapon = w.weapon, .arc = w.arc, .rack = rack_of(w.ammo), .mods = 0};
}

bool overfull(const DesignEditor& ship) {
    const ShipDesignView v = ship.view();
    return !v.can_build || v.space_used > v.hull_space;
}

bool fires_at_ships(const DesignEditor& ship) {
    for (int j = 0; j < kSlots; ++j) {
        if (at_ships(ship.design_rules(), ship.weapon_at(j))) {
            return true;
        }
    }
    return false;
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

// A weapon whose modifications make it too large for the hull is tried without them before the ship is lost, or the
// weapon with it: the routine counts at least one of a weapon, whether it fits or not (#1607).
void plain_if_too_large(DesignEditor& ship) {
    const DesignSpec spec = ship.spec();
    for (int j = 0; j < kSlots && overfull(ship); ++j) {
        const DesignWeaponSpec& w = spec.weapons[static_cast<std::size_t>(j)];
        if (w.mods != 0 && at_ships(ship.design_rules(), w.weapon)) {
            ship.store_weapon(j, plain_of(w));
            use_space(ship);
        }
    }
}

// A filled ship keeps a weapon that can be fired at ships when one fits (#1607): those the drafts wanted first, without
// modifications, then the best of the weapon box. The other weapons make room and come back as far as they fit.
void keep_ship_weapon(DesignEditor& ship, const std::vector<DesignWeaponSpec>& wanted) {
    if (fires_at_ships(ship) && !overfull(ship)) {
        return;
    }
    DesignEditor bare = ship;
    const DesignSpec had = ship.spec();
    for (int k = 0; k < kSlots && bare.weapon_at(0) != 0; ++k) {
        bare.store_weapon(0, {});
    }
    std::vector<DesignWeaponChoice> choices;
    std::ranges::transform(wanted, std::back_inserter(choices), plain_of);
    for (const DesignWeaponOption& o :
         bare.weapon_options(0, {.beams = true, .missiles = true, .bombs = false, .specials = false})) {
        if (o.weapon > 0 && o.fits) {
            choices.push_back(bare.weapon_choice(0, o.weapon));
        }
    }
    for (DesignWeaponChoice choice : choices) {
        DesignEditor trial = bare;
        trial.store_weapon(0, choice);
        if (overfull(trial)) {  // a missile may fit with its smallest rack only
            choice.rack = 0;
            trial = bare;
            trial.store_weapon(0, choice);
        }
        if (trial.weapon_at(0) != choice.weapon || overfull(trial)) {
            continue;
        }
        for (const DesignWeaponSpec& w : had.weapons) {
            if (w.weapon == 0 || w.weapon == choice.weapon) {
                continue;
            }
            const int slot = trial.slot_for_weapon_row(kSlots - 1);
            if (trial.weapon_at(slot) != 0) {
                break;
            }
            DesignEditor with = trial;
            with.store_weapon(slot, {.weapon = w.weapon, .arc = w.arc, .rack = rack_of(w.ammo), .mods = w.mods});
            if (with.weapon_at(slot) == w.weapon && !overfull(with)) {
                trial = std::move(with);
            }
        }
        use_space(trial);
        ship = std::move(trial);
        return;
    }
}

// The routine's draft number `n` of a ship, with what the design screen does not offer taken out. `blank`: the empire
// with an empty slot kDraftSlot.
constexpr int kDraftSlot = 0;
DesignEditor draft_ship(const DesignRules& rules, const CombatRules& combat, const DesignState& blank, int player,
                        const Wish& wish, int n) {
    DesignState s = blank;
    s.rng = Rng{kStream + static_cast<std::uint32_t>(16 * wish.hull + n)};
    const bool missiles = s.players.u8(player, kPlTechState + kTechPlainWithMissiles) == 3;
    s.asked_kind = wish.scout ? -1 : missiles ? kKindPlainMissiles : kKindPlain;
    ShipDesign sd(rules, s);
    RecordTable d(kDesignRecord, 1);
    sd.ai_design_ship(player, d, wish.hull, wish.scout ? kScoutDesign : 0, kBestDesigner, {});
    make_legal(rules, s, sd, player, d);
    sd.slot_store(player, kDraftSlot, d);
    return DesignEditor(rules, combat, s, player, kDraftSlot);
}

// The empire with that slot empty: nothing may be allowed only because an old design had it.
DesignState with_draft_slot(const DesignRules& rules, const DesignState& own, int player) {
    DesignState blank = own;
    const RecordTable nothing(kDesignRecord, 1);
    ShipDesign(rules, blank).slot_store(player, kDraftSlot, nothing);
    return blank;
}

// One ship; nothing when no draft is one the design screen would take.
std::optional<DesignSpec> design_ship(const DesignRules& rules, const CombatRules& combat, const DesignState& own,
                                      int player, int slot, const Wish& wish) {
    const DesignState blank = with_draft_slot(rules, own, player);
    std::string why;
    std::vector<DesignWeaponSpec> wanted;  // the weapons against ships that the drafts so far had
    for (int n = 0; n < kDrafts; ++n) {
        DesignEditor ship = draft_ship(rules, combat, blank, player, wish, n);
        if (!wish.scout) {
            ship.set_hull(wish.hull);  // the default name of the design screen
        }
        for (const DesignWeaponSpec& w : ship.spec().weapons) {
            if (at_ships(rules, w.weapon)) {
                wanted.push_back(w);
            }
        }
        use_space(ship);
        plain_if_too_large(ship);
        keep_ship_weapon(ship, wanted);
        DesignSpec spec = ship.spec();
        if (spec.name.empty()) {
            spec.name = std::format("Design {}", slot + 1);  // the player's data has no name for it
        }
        const auto refused = check_design(rules, blank, player, kDraftSlot, spec);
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

// The filling of one ship: the parts are tried on a copy, so what the player chose never moves.
class Filler {
public:
    Filler(DesignEditor& ship, int most_cost) : ship_(ship) {
        // Priced as a ship of its own: a government's reduction is on the whole ship, not on the price of a part.
        DesignEditor empty = ship;
        for (int k = kSlots - 1; k >= 0; --k) {
            empty.store_weapon(k, {});
            empty.pick_special(k, 0);
        }
        const int bare = empty.price();
        limit_ = std::max(most_cost, bare + bare / 2);
    }

    ShipFill run() {
        if (room(ship_) <= 0) {
            return done_;
        }
        if (ship_.price() >= limit_) {
            done_.money = true;
            return done_;
        }
        const DesignSpec plan = plan_for(ship_);
        std::vector<DesignWeaponSpec> weapons;
        std::ranges::copy_if(plan.weapons, std::back_inserter(weapons), [](const auto& w) { return w.weapon != 0; });
        // A ship without a weapon gets its first one before the systems take their share.
        std::size_t next = 0;
        while (!armed() && next < weapons.size()) {
            add_stack(weapons[next++]);
        }
        if (!armed()) {  // the systems would take room the only weapon needs
            add_any_weapon();
        }
        add_systems(plan);
        for (; next < weapons.size(); ++next) {
            add_stack(weapons[next]);
        }
        if (stacks_.empty()) {
            add_any_weapon();
        }
        add_more();
        OPENMOO2_LOG_DEBUG("sim", "empire {}: ship of hull {} filled: {} weapons, {} systems, cost {} of {}, room {}",
                           ship_.player(), plan.hull, done_.weapons, done_.systems, ship_.price(), limit_, room(ship_));
        return done_;
    }

private:
    // A new weapon slot: how many the plan has and how many there are.
    struct Stack {
        int slot = 0;
        int wanted = 1;
        int count = 1;
        bool open = true;
    };

    static int room(const DesignEditor& ship) {
        const ShipDesignView v = ship.view();
        return v.hull_space - v.space_used;
    }
    [[nodiscard]] bool armed() const {
        for (int k = 0; k < kSlots; ++k) {
            if (ship_.weapon_at(k) != 0) {
                return true;
            }
        }
        return false;
    }

    // What the routine would build on this hull with the player's own technology.
    static DesignSpec plan_for(const DesignEditor& ship) {
        const DesignState blank =
            with_draft_slot(ship.design_rules(), own_view(ship.state(), ship.player()), ship.player());
        const Wish wish{.hull = ship.spec().hull};
        DesignSpec plan;
        for (int n = 0; n < kDrafts && plan.weapons[0].weapon == 0; ++n) {
            plan = draft_ship(ship.design_rules(), ship.combat_rules(), blank, ship.player(), wish, n).spec();
        }
        plan.hull = static_cast<std::uint8_t>(wish.hull);
        return plan;
    }

    // Takes the ship with the new part when hull and money hold it.
    bool take(DesignEditor&& trial) {
        if (room(trial) < 0) {
            return false;
        }
        if (trial.price() > limit_) {
            done_.money = true;
            return false;
        }
        ship_ = std::move(trial);
        return true;
    }

    // One weapon of a kind in a free slot.
    bool add_weapon(const DesignWeaponChoice& choice, int wanted) {
        const int slot = ship_.slot_for_weapon_row(kSlots - 1);
        if (ship_.weapon_at(slot) != 0) {
            done_.rows_full = true;
            return false;
        }
        for (int k = 0; choice.weapon == kWeaponOncePerDesign && k < kSlots; ++k) {
            if (ship_.weapon_at(k) == choice.weapon) {
                return false;
            }
        }
        DesignEditor trial = ship_;
        trial.store_weapon(slot, choice);
        if (trial.weapon_at(slot) != choice.weapon || !take(std::move(trial))) {
            return false;
        }
        stacks_.push_back({.slot = slot, .wanted = std::max(wanted, 1)});
        ++done_.weapons;
        return true;
    }
    void add_stack(const DesignWeaponSpec& w) {
        add_weapon({.weapon = w.weapon, .arc = w.arc, .rack = rack_of(w.ammo), .mods = w.mods}, w.count);
    }
    // Nothing of the plan fits the space that is left: the best weapon that does.
    void add_any_weapon() {
        const int slot = ship_.slot_for_weapon_row(kSlots - 1);
        for (const DesignWeaponOption& o : ship_.weapon_options(slot, {})) {
            if (o.weapon > 0 && o.fits && add_weapon(ship_.weapon_choice(slot, o.weapon), 1)) {
                return;
            }
        }
    }

    // The special systems of the plan, which may take half of what is free.
    void add_systems(const DesignSpec& plan) {
        const int space = room(ship_);
        const int money = limit_ - ship_.price();
        const int shield = ship_.view().shield;
        for (const int id : plan.specials) {
            const int slot = ship_.slot_for_special_row(kSlots - 1);
            if (ship_.special_at(slot) != 0) {
                return;
            }
            // The plan has the best shield: what it chose for a shield does not go into a ship without one.
            const bool wants_shield = std::ranges::find(kShieldOnly, id) != kShieldOnly.end();
            if (id == 0 || (id == kSystemWithoutShield && shield != 0) || (wants_shield && shield == 0)) {
                continue;
            }
            DesignEditor trial = ship_;
            if (trial.pick_special(slot, id) != DesignPick::done || 2 * room(trial) < space) {
                continue;
            }
            if (2 * (limit_ - trial.price()) < money) {
                done_.money = true;
                continue;
            }
            if (take(std::move(trial))) {
                ++done_.systems;
            }
        }
    }

    // One more weapon at a time, always of the new kind that is furthest behind the plan, until nothing fits.
    void add_more() {
        while (true) {
            Stack* next = nullptr;
            for (Stack& s : stacks_) {
                if (s.open && (next == nullptr || s.count * next->wanted < next->count * s.wanted)) {
                    next = &s;
                }
            }
            if (next == nullptr) {
                return;
            }
            if (!ship_.add_weapon(next->slot)) {
                next->open = false;
            } else if (ship_.price() > limit_) {
                ship_.remove_weapon(next->slot);
                next->open = false;
                done_.money = true;
            } else {
                ++next->count;
                ++done_.weapons;
            }
        }
    }

    DesignEditor& ship_;
    int limit_ = 0;
    std::vector<Stack> stacks_{};
    ShipFill done_{};
};

}  // namespace

ShipFill fill_ship(DesignEditor& ship, int most_cost) {
    return Filler(ship, most_cost).run();
}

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
