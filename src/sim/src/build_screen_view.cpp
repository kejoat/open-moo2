// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The build screen's view of a colony: the two item lists as the original builds them (docs/re/build-screen.md "Lists")
// and the costs of every item shown.
#include "openmoo2/sim/build_screen_view.hpp"

#include <algorithm>
#include <format>

#include "command_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/ship_design.hpp"

namespace openmoo2::sim {
using namespace econ;
using namespace cmd;

namespace {

// Offsets in the player, star, colony and planet records, and in a design record.
constexpr int kEliminated = 0x24;
constexpr int kStarBlockade = 0x2A;
constexpr int kPlayerDesignCount = 0x324;  // s16
constexpr int kPlayerShipyardFlag = 0x5A0;
constexpr int kPlayerTechColonyShip = 0x140;
constexpr int kPlayerTechOutpostShip = 0x184;
constexpr int kPlayerTechTransport = 0x1D4;
constexpr int kPlayerTechLargestHull = 0x14E;
constexpr int kPlayerTechTitan = 0x1D1;
constexpr int kPlayerTechFreighter = 0x15C;
constexpr int kPlayerDesignBase = 0x326;
constexpr int kDesignRecordBytes = 99;
constexpr int kDesignHullClass = 0x10;  // inside a design record; docs/re/ship-design.md
constexpr int kDesignNameLength = 0x1E;
constexpr int kColonyTransportBuilding = 0x14C;  // colony byte: the transport's enabling building
constexpr int kColonyPopulation = 0x0A;
constexpr int kPlanetGravity = 6;
constexpr int kPlayerShipNumbers = 0x578;  // 6 u16 by hull class
constexpr int kLargestDesignSlot = 5;
constexpr int kTechDone = 3;

}  // namespace

// The whole view; the state is only lent to the routines, every byte they touch is put back.
Expected<BuildScreenView, std::string> build_screen_view(TurnState& state, const TurnRules& rules, PlayerId viewer,
                                                         std::uint16_t colony, bool tactical_off, BuildParts parts) {
    EconomyLoan loan(state);
    EconomyState& st = state.economy_shell;
    const EmpireLayout& lay = layout_of(st.players);
    const int c = colony;
    if (static_cast<int>(viewer) >= st.num_players || st.players.u8(viewer, kEliminated) != 0) {
        return Unexpected<std::string>{std::format("build screen: empire {} is not in the game", viewer)};
    }
    if (c >= st.num_colonies || st.colonies.u8(c, cOwner) == 0xFF) {
        return Unexpected<std::string>{std::format("build screen: colony slot {} holds no colony", c)};
    }
    const int owner = st.colonies.i8(c, cOwner);
    if (owner != static_cast<int>(viewer)) {
        return Unexpected<std::string>{
            std::format("build screen: colony {} belongs to empire {}, not to empire {}", c, owner, viewer)};
    }
    OPENMOO2_LOG_TRACE("sim", "build screen view of colony {} for empire {}", c, viewer);
    Ai ai(st, rules.economy, rules.ai);
    Economy economy(st, rules.economy);
    BuildScreenView v;
    // Head: the colony's place, queue, money, industry and gravity.
    v.viewer = viewer;
    v.colony = colony;
    const int planet = st.colonies.i16(c, cPlanet);
    v.star = static_cast<std::uint8_t>(st.planets.u8(planet, 2));
    int place = 0;
    for (int k = 0; k < 5; ++k) {
        const int number = st.stars.i16(v.star, kStarOrbits + 2 * k);
        if (number != -1) {
            ++place;
        }
        if (number == planet) {
            break;
        }
    }
    v.planet_place = static_cast<std::uint8_t>(std::max(place, 1));
    for (int k = 0; k < kQueueSlots; ++k) {
        v.queue[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(st.colonies.i16(c, cQueue0 + 2 * k));
    }
    v.autobuild = st.colonies.u8(c, cAutobuild) != 0;
    v.bought = static_cast<std::uint16_t>(st.colonies.u16(c, cCarry));
    v.bought_locked = rules.small.fix_bought_item_locked;
    const bool first_bought = economy.first_item_bought(c);
    v.bought_gone = v.bought_locked && v.bought != 0 && !first_bought;
    v.lone_repeat = !rules.small.fix_lone_repeat;
    v.refit_kept = rules.small.fix_refit_taken_back;
    v.repeat_locked = rules.small.fix_repeat_cancel_after_purchase && first_bought && v.queue[1] == kQueueRepeat;
    v.treasury = static_cast<std::int32_t>(st.players.u32(viewer, pTreasury));
    v.population = static_cast<std::uint8_t>(st.colonies.u8(c, kColonyPopulation));
    v.max_population = Economy(st, rules.economy).max_population(planet, owner);
    v.industry = static_cast<std::int16_t>(st.colonies.i16(c, cIndustry));
    v.industry_upkeep = static_cast<std::int16_t>(st.colonies.u8(c, cIndustryUpkeep));
    v.progress = static_cast<std::int16_t>(st.colonies.i16(c, cProgress));
    v.gravity = static_cast<std::uint8_t>(st.planets.u8(planet, kPlanetGravity));
    v.blockaded = st.stars.mask_has(v.star, kStarBlockade, viewer);
    v.blackout = economy.production_blackout(c);
    v.free_planets = free_planets_at_star(st, c, rules.small.fix_base_needs_place);
    v.free_ship_records = free_ship_records(st, viewer);

    // Building list: every id 1..48 except building 11 for which the check answers "yes" (1).
    for (int id = 1; id <= 0x30; ++id) {
        if (id != kColonyBaseBuilding && ai.can_build(c, id) == 1) {
            v.building_ids.push_back(static_cast<std::int16_t>(id));
        } else if (ai.never_buildable(c, id)) {
            v.never_ids.push_back(static_cast<std::int16_t>(id));
        }
    }
    // "Not now" (2) counts here: only planets with an outpost are left, and a base settles on an own one.
    v.building11_listed = ai.can_build(c, kColonyBaseBuilding) != 0;
    // The separators below count building 11 as listed when it is offered for the queue as it is now.
    const int queued_bases =
        static_cast<int>(std::ranges::count(v.queue, static_cast<std::int16_t>(kColonyBaseBuilding)));
    const bool base_listed = v.building11_listed && v.free_planets > queued_bases;

    // Ship list (docs/re/build-screen.md "Ship list"): freighters, the automatic designs by technology, the design
    // slots with a name, the largest-hull item (code -16), then the special pops and the spy.
    const auto flag = [&](int off) { return st.players.u8(owner, off) == kTechDone; };
    const auto add = [&](int code, bool dim = false) { v.ships.push_back({static_cast<std::int16_t>(code), dim}); };
    if (flag(kPlayerTechFreighter) && ai.can_build(c, kQueueFreighters) != 0) {
        add(kQueueFreighters);
    }
    const bool designs =
        st.players.i16(owner, kPlayerDesignCount) > 0 && st.players.u8(owner, kPlayerShipyardFlag) != 0;
    v.design_buttons = !tactical_off;
    v.titan_known = flag(kPlayerTechTitan);
    v.largest_hull_known = flag(kPlayerTechLargestHull);
    v.refit_known = refit_known(st.players, owner, rules.small.fix_refit_condition);
    if (designs) {
        if (flag(kPlayerTechColonyShip)) {
            add(kQueueColonyShip);
        }
        if (flag(kPlayerTechOutpostShip)) {
            add(kQueueOutpostShip);
        }
        if (flag(kPlayerTechTransport) && st.colonies.u8(c, kColonyTransportBuilding) != 0) {
            add(kQueueTransport);
        }
        if (!v.ships.empty() || base_listed) {
            add(kQueueGap);
        }
        for (int k = 0; k < 5; ++k) {
            const int base = kPlayerDesignBase + kDesignRecordBytes * k;
            // A slot without a name is not listed. (Tactical combat off: the original also hides hull class 4
            // designs until the titan technology is known.)
            if (st.players.u8(owner, base) == 0) {
                continue;
            }
            std::string name;
            for (int i = 0; i < kDesignNameLength && st.players.u8(owner, base + i) != 0; ++i) {
                name.push_back(static_cast<char>(st.players.u8(owner, base + i)));
            }
            v.design_names[static_cast<std::size_t>(k)] = name;
            const int code = -50 - k;
            const bool hidden =
                tactical_off && st.players.u8(owner, base + kDesignHullClass) == 4 && !flag(kPlayerTechTitan);
            if (hidden) {
                continue;
            }
            add(code, ai.can_build(c, code) != 1);
        }
        if (flag(kPlayerTechLargestHull) && tactical_off) {
            add(kQueueLargestHull);
        }
    }
    if (!v.ships.empty() || base_listed) {
        add(kQueueGap);
    }
    for (const int code : {-4, -5, -6, -7}) {
        if (ai.can_build(c, code) != 0) {
            add(code);
        }
    }

    // The ship records the items of the ship list turn into. The support designs go through the empire's sixth design
    // slot, as at the click in the original; its bytes are put back here.
    {
        v.numbered_ships = tactical_off;
        for (std::size_t h = 0; h < v.ship_numbers.size(); ++h) {
            v.ship_numbers[h] =
                static_cast<std::uint16_t>(st.players.u16(owner, kPlayerShipNumbers + 2 * static_cast<int>(h)));
        }
        const auto slot_bytes = [&](int slot) {
            std::array<std::uint8_t, 99> out{};
            for (int i = 0; i < kDesignRecordBytes; ++i) {
                out[static_cast<std::size_t>(i)] =
                    static_cast<std::uint8_t>(st.players.u8(owner, kPlayerDesignBase + kDesignRecordBytes * slot + i));
            }
            return out;
        };
        const auto keep = [&](int code, int slot) {
            QueueShip s;
            s.code = static_cast<std::int16_t>(code);
            s.design = slot_bytes(slot);
            s.picture = s.design[0x5C];
            s.colour = colour_picture(st.players.u8(owner, 0x26));
            v.new_ships.push_back(s);
        };
        for (int k = 0; k < 5; ++k) {
            keep(-50 - k, k);
        }
        const auto before = slot_bytes(kLargestDesignSlot);
        AiDesignEnv tables;
        tables.design = &rules.design;
        tables.crew = &rules.crew;
        tables.hull_names = state.hull_names;
        tables.tactical_off = tactical_off ? 1 : 0;
        ai.set_design_env(&tables);
        ai.load_largest_design(owner);
        keep(kQueueLargestHull, kLargestDesignSlot);
        // Its price is the one of the design in the slot: the item itself has none (0xB3328, #2346).
        v.facts.push_back({.code = kQueueLargestHull, .cost = economy.item_cost(c, -50 - kLargestDesignSlot)});
        for (BuildListEntry& entry : v.ships) {
            entry.dim =
                entry.dim || (entry.code == kQueueLargestHull && ai.can_build(c, -50 - kLargestDesignSlot) != 1);
        }
        v.largest_from_slot = tactical_off && !rules.design.fix_largest_class_simple;
        constexpr std::array<std::pair<int, int>, 3> kSupportKinds{
            {{kQueueColonyShip, 1}, {kQueueTransport, 2}, {kQueueOutpostShip, 4}}};
        for (const auto& [code, kind] : kSupportKinds) {
            if (parts == BuildParts::lists) {
                break;
            }
            ai.load_support_design(owner, kind);
            keep(code, kLargestDesignSlot);
        }
        ai.set_design_env(nullptr);
        for (int i = 0; i < kDesignRecordBytes; ++i) {
            st.players.w8(owner, kPlayerDesignBase + kDesignRecordBytes * kLargestDesignSlot + i,
                          before[static_cast<std::size_t>(i)]);
        }
    }

    if (parts == BuildParts::lists) {
        return v;
    }

    // The REFIT popups: the ships waiting at the star and the design slots they can take.
    {
        DesignState ds;
        ds.players = st.players;
        ds.ships = st.ships;
        ds.num_ships = st.num_ships;
        ds.num_players = st.num_players;
        ds.current = owner;
        ShipDesign sd(rules.design, ds);
        std::array<std::int32_t, 5> cost{};
        for (int k = 0; k < 5; ++k) {
            const int base = kPlayerDesignBase + kDesignRecordBytes * k;
            RefitDesign& d = v.refit_designs[static_cast<std::size_t>(k)];
            d.named = st.players.u8(owner, base) != 0;
            for (int i = 0; i < kDesignRecordBytes; ++i) {
                d.record[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(st.players.u8(owner, base + i));
            }
            for (int i = 0; i < kDesignNameLength && d.record[static_cast<std::size_t>(i)] != 0; ++i) {
                d.name.push_back(static_cast<char>(d.record[static_cast<std::size_t>(i)]));
            }
            d.hull = d.record[static_cast<std::size_t>(kDesignHullClass)];
            if (d.named) {
                cost[static_cast<std::size_t>(k)] =
                    static_cast<std::int32_t>(sd.cost_of_design(owner, sd.slot_copy(owner, k)));
            }
        }
        for (int s = 0; v.design_buttons && s < st.num_ships && s < st.ships.count(); ++s) {
            if (st.ships.i8(s, 0x63) != owner || st.ships.u8(s, 0x64) >= 3 || st.ships.i16(s, 0x65) != v.star ||
                st.ships.u8(s, 0x11) != 0) {
                continue;
            }
            RefitShip r;
            r.ship = static_cast<std::uint16_t>(s);
            for (int i = 0; i < kDesignRecordBytes; ++i) {
                r.design[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(st.ships.u8(s, i));
            }
            for (int i = 0; i < kDesignNameLength && r.design[static_cast<std::size_t>(i)] != 0; ++i) {
                r.name.push_back(static_cast<char>(r.design[static_cast<std::size_t>(i)]));
            }
            r.hull = static_cast<std::uint8_t>(st.ships.u8(s, kDesignHullClass));
            r.picture = static_cast<std::uint8_t>(st.ships.u8(s, 0x5C));
            const int origin = st.ships.i8(s, 0x5D);
            r.colour = static_cast<std::uint8_t>(!lay.empire(origin) ? 8 : colour_picture(st.players.u8(origin, 0x26)));
            r.crew_level = static_cast<std::uint8_t>(st.ships.u8(s, 0x71));
            r.special_unit = r.picture == 0x2C;
            r.captured = origin != owner;
            r.buildable = ai.can_build(c, -(s + 100)) == 1;
            r.officer = static_cast<std::int16_t>(st.ships.i16(s, 0x74));
            if (r.officer >= 0 && r.officer < st.leaders.count()) {
                r.officer_level = static_cast<std::uint8_t>(std::clamp(economy.officer_level(r.officer), 0, 5));
            }
            for (int k = 0; k < 5; ++k) {
                const RefitDesign& d = v.refit_designs[static_cast<std::size_t>(k)];
                r.price[static_cast<std::size_t>(k)] =
                    d.named && d.hull == r.hull ? static_cast<std::int32_t>(sd.refit_price(
                                                      r.hull, cost[static_cast<std::size_t>(k)], st.ships.i16(s, 0x5E)))
                                                : -1;
            }
            v.refit_ships.push_back(std::move(r));
        }
    }
    // The viewer's colour, then the ships already in the queue (queue codes -100 - ship slot).
    {
        const int colour = st.players.u8(owner, 0x26);
        v.viewer_colour = colour_picture(colour);
    }
    for (const std::int16_t q : v.queue) {
        const int s = -(q + 100);
        if (q > -100 || s >= st.ships.count()) {
            continue;
        }
        QueueShip qs;
        qs.code = q;
        for (int i = 0; i < kDesignRecordBytes; ++i) {
            qs.design[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(st.ships.u8(s, i));
        }
        qs.picture = static_cast<std::uint8_t>(st.ships.u8(s, 0x5C));
        const int origin = st.ships.i8(s, 0x5D);
        qs.colour = static_cast<std::uint8_t>(!lay.empire(origin) ? 8 : colour_picture(st.players.u8(origin, 0x26)));
        qs.refit = st.ships.u8(s, 0x64) == 4;
        v.queue_ships.push_back(qs);
    }

    // Facts of every code the lists and the queue show.
    const auto fact = [&](int code) {
        if (v.find_facts(static_cast<std::int16_t>(code)) != nullptr || code == -1 || code == kQueueGap) {
            return;
        }
        BuildItemFacts f;
        f.code = static_cast<std::int16_t>(code);
        f.cost = economy.item_cost(c, code);
        if (code >= 1 && code <= 0x30) {
            f.upkeep = static_cast<std::int32_t>(rules.economy.building_upkeep[static_cast<std::size_t>(code)]);
        }
        v.facts.push_back(f);
    };
    fact(kQueueTradeGoods);
    fact(kQueueHousing);
    for (const std::int16_t id : v.building_ids) {
        fact(id);
    }
    fact(kColonyBaseBuilding);
    for (const BuildListEntry& e : v.ships) {
        fact(e.code);
    }
    for (const std::int16_t q : v.queue) {
        fact(q);
    }
    return v;
}

// What BUY would do, tried on a copy of the state.
CommandResult preview_buy(TurnState& state, const TurnRules& rules, PlayerId viewer, std::uint16_t colony) {
    OPENMOO2_LOG_DEBUG("sim", "empire {}: the purchase at colony {} is tried on a copy (no order)", viewer, colony);
    TurnState copy = state;
    return apply_command(copy, rules, Command{.player = viewer, .order = BuyProduction{.colony = colony}});
}

}  // namespace openmoo2::sim
