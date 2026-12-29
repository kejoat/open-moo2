// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The set-up of an advanced start: technologies, colonies, first jobs, explored stars, freighters, leader offers.
#include "openmoo2/sim/advanced_start.hpp"

#include <algorithm>
#include <optional>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/leaders.hpp"

namespace openmoo2::sim {
namespace {

// Player record.
constexpr int kPlControl = 0x28, kPlFreighters = 0x36, kPlFreightersFree = 0x38, kPlFoodBalance = 0xB0,
              kPlFields = 0xC4, kPlApps = 0x117, kPlRange = 0x324, kPlGovernment = 0x89F, kPlGrowth = 0x8A0,
              kPlNoFood = 0x8B1, kPlOneOffer = 0x8B2, kPlRandomResearch = 0x8B4, kPlAllApps = 0x8B5,
              kPlPollutionProof = 0x8B6;
constexpr int kHumanControl = 100;
// Colony record.
constexpr int kCoOwner = 0, kCoPlanet = 2, kCoPops = 0x0A, kCoPopList = 0x0C, kCoFood = 0xDD, kCoFarms = 0xE0,
              kCoClimate = 0xE2, kCoFoodNet = 0xE7, kCoIndustry = 0xE9, kCoResearch = 0xEB, kCoFoodUpkeep = 0xEF,
              kCoIndustryUpkeep = 0xF0, kCoInfantry = 0x130;
// Planet and star record.
constexpr int kPnStar = 2, kPnClimate = 8, kPnFood = 0x0B, kPnFarms = 0x0D;
constexpr int kStSpecial = 0x28, kStExplored = 0x33, kStGuard = 0x35;
// Ship record.
constexpr int kShOwner = 0x63, kShStar = 0x65;
// Leader record.
constexpr int kLeKind = 0x23, kLeStatus = 0x39, kLeEmployer = 0x3A, kLeOffered = 4;

constexpr std::uint32_t kJobMask = 0x180, kJobWorker = 0x80, kJobScientist = 0x100;
constexpr int kFieldDone = 3, kFieldOpen = 2, kFieldLocked = 1;
constexpr int kFoodField = 23;        // a Random-research empire also keeps the apps of this field
constexpr int kGovernmentField = 6;   // its four apps are the next government forms
constexpr int kInvaderApp = 0x34;     // only with the race 13 attacks option
constexpr int kRepairApp = 4;         // repairs ships after a battle and nothing else
constexpr int kPlSelfRepair = 0x8B0;  // the race pick that does the same
constexpr int kStartInfantry = 3;
constexpr int kCapital = 9;
constexpr int kMaxPops = 42;

// The technology rules of the set-up: may this empire know the app at all?
bool start_app_legal(const ResearchState& s, const ResearchRules& r, const NewGameRules& ng, int p, int app,
                     bool no_repair_offer) {
    const auto excluded = [&](std::size_t row) {
        const auto& ids = ng.excluded_apps[row];
        return app != 0 && std::find(ids.begin(), ids.end(), app) != ids.end();
    };
    if ((s.players.u8(p, kPlGovernment) == 6 && excluded(0)) ||
        (s.players.u8(p, kPlPollutionProof) != 0 && excluded(1)) || (s.players.u8(p, kPlNoFood) != 0 && excluded(2))) {
        return false;
    }
    if (no_repair_offer && app == kRepairApp && s.players.u8(p, kPlSelfRepair) != 0) {
        return false;
    }
    if (s.options.tactical_combat_off == 1 && r.app_flag[static_cast<std::size_t>(app)] == 0) {
        return false;
    }
    return app != kInvaderApp || s.options.invader_attacks != 0;
}

// Puts one pop of a colony on a job.
void set_job(EconomyState& s, int c, int pop, std::uint32_t job) {
    const int at = kCoPopList + 4 * pop;
    s.colonies.w32(c, at, (s.colonies.u32(c, at) & ~kJobMask) | job);
}

// What the list of a new colony skips although the colony could build it.
bool start_building_useful(const EconomyState& s, int c, int id, int limit) {
    const int owner = s.colonies.u8(c, kCoOwner);
    const auto& pl = s.players;
    switch (id) {
        case 5:
        case 13:
        case 32:  // against pollution
            return pl.u8(owner, kPlPollutionProof) == 0;
        case 21:
        case 37:
        case 43:  // food
            return pl.u8(owner, kPlNoFood) == 0;
        case 20:
        case 31:  // morale
            return pl.i8(owner, kPlGovernment) / 2 != 3;
        case 10:
        case 25:  // only while the colony has room to grow
            return s.colonies.u8(c, kCoPops) < limit;
        default:
            return true;
    }
}

}  // namespace

// All field and app states of a new empire, then `fields` completed fields.
bool start_technologies(ResearchState& s, const ResearchRules& r, const NewGameRules& ng, int p, int fields,
                        bool no_repair_offer) {
    auto& pl = s.players;
    // Every start field is open, apps without a field are known, the others selectable if the empire may know them.
    const auto field_of = [&](int app) { return r.app_field[static_cast<std::size_t>(app)]; };
    const auto legal = [&](int app) { return start_app_legal(s, r, ng, p, app, no_repair_offer); };
    const auto set_field = [&](int f, int state) { pl.w8(p, kPlFields + f, static_cast<std::uint32_t>(state)); };
    const auto set_app = [&](int app, int state) { pl.w8(p, kPlApps + app, static_cast<std::uint32_t>(state)); };
    for (const std::int32_t f : r.column_chain_start) {
        set_field(f, kFieldOpen);
    }
    set_field(0, kFieldDone);
    const bool random_research = pl.u8(p, kPlRandomResearch) != 0;
    for (int app = 1; app < kResearchApps; ++app) {
        const int f = field_of(app);
        if (f == 0) {
            set_app(app, 3);
        } else if (f != kGovernmentField) {
            const bool listed = !random_research || f < 0 || f >= kResearchFields || f == kFoodField ||
                                r.field_cost[static_cast<std::size_t>(f)] == 50;
            set_app(app, listed && legal(app) ? 1 : 0);
        }
    }
    // Government apps: none but the next form of the empire's government.
    for (const std::int32_t app : r.field_apps[kGovernmentField]) {
        if (app > 0) {
            set_app(app, 0);
        }
    }
    const int government = pl.u8(p, kPlGovernment);
    if (government < static_cast<int>(ng.government_apps.size()) &&
        ng.government_apps[static_cast<std::size_t>(government)] != 0) {
        set_app(ng.government_apps[static_cast<std::size_t>(government)], 1);
    }
    if (government == 6) {
        for (const std::int32_t app : ng.excluded_apps[0]) {
            set_app(app, 0);
        }
    }
    set_app(0, 0);
    // Lock the other fields.
    for (int f = 1; f < kResearchFields; ++f) {
        if (pl.u8(p, kPlFields + f) == 0) {
            set_field(f, kFieldLocked);
        }
        if (f >= kUnreachableField) {
            continue;
        }
        // A field without a selectable app: one of its apps is drawn until it is one the empire may know.
        const auto& apps = r.field_apps[static_cast<std::size_t>(f)];
        std::uint32_t hidden = 0;
        bool selectable = false;
        bool any_legal = false;
        for (const std::int32_t app : apps) {
            if (app <= 0) {
                break;
            }
            selectable = selectable || pl.u8(p, kPlApps + app) != 0;
            any_legal = any_legal || legal(app);
            ++hidden;
        }
        if (selectable || !any_legal) {  // without a legal app the original would draw for ever (no shipped table)
            continue;
        }
        int app = 0;
        do {
            app = apps[s.rng.rnd(hidden) - 1U];
        } while (!legal(app));
        set_app(app, 1);
    }
    set_field(kUnreachableField, 0);

    // Completing a field: its apps are learned, the next one opens.
    const auto learn_all = [&](int f) {
        for (const std::int32_t app : r.field_apps[static_cast<std::size_t>(f)]) {
            if (app <= 0) {
                break;
            }
            if (legal(app)) {
                set_app(app, 3);
            }
        }
    };
    const auto complete = [&](int f) {
        set_field(f, kFieldDone);
        set_field(r.field_next[static_cast<std::size_t>(f)], kFieldOpen);
    };
    // The human's fields are chosen as if a computer player with objective 1 led the empire.
    const int control = pl.u8(p, kPlControl);
    if (control == kHumanControl) {
        pl.w8(p, kPlControl, 1);
    }
    bool ok = true;
    Research research(s, r);
    // The first fields are fixed; the later ones are what the computer player would research next.
    for (int k = 0; k < fields && ok; ++k) {
        if (k < static_cast<int>(ng.start_fields.size())) {
            const int f = ng.start_fields[static_cast<std::size_t>(k)];
            complete(f);
            learn_all(f);
            continue;
        }
        const std::optional<int> app = research.ai_choose_target_app(p);
        const int f = app && *app > 0 && *app < kResearchApps ? field_of(*app) : 0;
        if (f <= 0 || f >= kResearchFields) {
            ok = false;
            break;
        }
        complete(f);
        if (pl.u8(p, kPlAllApps) == 0) {
            set_app(*app, 3);
        } else {
            learn_all(f);
        }
        if (f == kGovernmentField) {
            pl.w8(p, kPlGovernment, pl.u8(p, kPlGovernment) + 1);
        }
    }
    OPENMOO2_LOG_TRACE("sim", "advanced start: empire {}: technologies for {} fields set (complete: {})", p, fields,
                       ok);
    if (control == kHumanControl) {
        pl.w8(p, kPlControl, kHumanControl);
    }
    return ok;
}

// Pops, jobs by turns, capital, buildings in the rule's order and the garrison.
void set_up_start_colony(EconomyState& s, const EconomyRules& economy, const AiRules& ai_rules, const NewGameRules& ng,
                         int c, bool home, int start_level) {
    auto& col = s.colonies;
    const int planet = col.i16(c, kCoPlanet);
    const int owner = col.u8(c, kCoOwner);
    col.w8(c, kCoClimate, s.planets.u8(planet, kPnClimate));
    Ai ai(s, economy, ai_rules);
    const int limit = ai.economy().colony_race_max_pop(c, owner);
    // An advanced start sizes the pops from the colony's maximum.
    int pops = ng.colony_pop_home;
    if (start_level == 2) {
        pops = (ng.colony_pop_base + s.players.i8(owner, kPlGrowth)) * limit * ng.colony_pop_factor /
               ng.colony_pop_divisor;
        if (limit <= ng.colony_pop_small_limit) {
            pops = (pops + limit) / 2;
        }
        pops = std::clamp(pops, home ? ng.colony_pop_home : 1, kMaxPops);
    }
    col.w8(c, kCoPops, static_cast<std::uint32_t>(pops));
    const bool farms = s.planets.u8(planet, kPnFood) != 0 && s.players.u8(owner, kPlNoFood) == 0;
    for (int k = 0; k < pops; ++k) {
        const int job = farms ? k % 3 : k % 2 + 1;
        col.w32(c, kCoPopList + 4 * k,
                0x200U | static_cast<std::uint32_t>(owner & 0xF) | layout_of(s.players).home_bits(owner) |
                    (static_cast<std::uint32_t>(job) << 7));
    }
    if (home && s.players.i8(owner, kPlGovernment) < 6) {
        ai.economy().add_building(c, kCapital);
    }
    int added = 0;
    for (const std::int32_t id : ng.colony_buildings) {
        // At most the cap of the start level and about two buildings per three pops.
        if (added >= ng.colony_building_cap[static_cast<std::size_t>(start_level)] || added * 3 / 2 >= pops) {
            break;
        }
        if (ai.can_build(c, id) != 0 && start_building_useful(s, c, id, limit)) {
            ++added;
            ai.economy().add_building(c, id);
        }
    }
    col.w8(c, kCoFood, s.planets.u8(planet, kPnFood));
    col.w8(c, kCoFarms, s.planets.u8(planet, kPnFarms));
    col.w8(c, kCoClimate, s.planets.u8(planet, kPnClimate));
    col.w16(c, kCoInfantry, kStartInfantry);
    OPENMOO2_LOG_TRACE("sim", "advanced start: colony {} of empire {} set up with {} pops and {} buildings", c, owner,
                       pops, added);
}

// Scientists first, then only as many moved to workers and farmers as the upkeep needs.
void set_first_jobs(EconomyState& s, const EconomyRules& economy, int c) {
    auto& col = s.colonies;
    Economy eco(s, economy);
    const int pops = col.u8(c, kCoPops);
    const int owner = col.i8(c, kCoOwner);
    const int star = s.planets.u8(col.i16(c, kCoPlanet), kPnStar);
    for (int k = 0; k < pops; ++k) {
        set_job(s, c, k, kJobScientist);
    }
    s.stars.add_to_mask(star, kStGuard, layout_of(s.players).bit(owner));
    const auto recalc = [&] {
        eco.colony_pass(c);
        eco.food_shipping(owner);
    };
    recalc();
    int k = 0;
    const auto move = [&](std::uint32_t job) {
        set_job(s, c, k++, job);
        recalc();
    };
    while (k < pops && col.i16(c, kCoIndustry) < col.u8(c, kCoIndustryUpkeep)) {
        move(kJobWorker);
    }
    if (col.u8(c, kCoFood) != 0) {
        while (k < pops && col.i16(c, kCoFoodNet) < col.u8(c, kCoFoodUpkeep)) {
            move(0);
        }
    }
    while (k < pops && col.i16(c, kCoIndustry) < col.i16(c, kCoResearch)) {
        move(kJobWorker);
    }
    // Industry reached research: the last pop moved goes back to research. When none was moved, the original changes
    // the word before the pop list instead (two bytes of the record the calculation does not read).
    if (col.i16(c, kCoResearch) <= col.i16(c, kCoIndustry)) {
        set_job(s, c, k - 1, kJobScientist);
        recalc();
    }
    OPENMOO2_LOG_TRACE("sim", "advanced start: colony {}: {} of {} pops moved off research", c, k, pops);
}

// Marks the stars in supply range as explored.
void explore_start_range(MovementState& s, const Movement& movement, int p) {
    const EmpireLayout& lay = layout_of(s.players);
    const int range = s.players.i16(p, kPlRange);
    OPENMOO2_LOG_TRACE("sim", "advanced start: exploring range {} of empire {}", range, p);
    for (int star = s.num_stars - 1; star >= 0; --star) {
        const int special = s.stars.u8(star, kStSpecial);
        if (special == 7 || special == 8 || !movement.range_ok(star, p, range)) {
            continue;
        }
        s.stars.add_to_mask(star, kStExplored, lay.bit(p));
        if (special != 2 && special != 3) {
            continue;
        }
        bool guarded = false;
        for (int i = 0; i < s.num_ships && !guarded; ++i) {
            guarded = lay.special(s.ships.i8(i, kShOwner)) && s.ships.i16(i, kShStar) == star;
        }
        if (!guarded) {
            s.stars.w8(star, kStSpecial, 0);
        }
    }
}

// Freighters in whole fleets, enough to cover the shortfall.
void set_start_freighters(RecordTable& players, const NewGameRules& ng, int p) {
    int need = ng.freighter_base;
    need -= std::min(players.i16(p, kPlFreightersFree), 0);
    need -= std::min(players.i16(p, kPlFoodBalance), 0);
    const int step = ng.freighter_step;
    players.w16(p, kPlFreighters, static_cast<std::uint32_t>((need + step - 1) / step * step));
    OPENMOO2_LOG_TRACE("sim", "advanced start: empire {} needs {} freighters", p, need);
}

// Returns the draw function the galaxy setup calls for the leader offers.
LeaderOfferDraws start_leader_offers(const LeaderRules& leaders, const std::vector<PlayerSetup>& players,
                                     const std::vector<std::uint8_t>& kinds) {
    std::vector<bool> one_offer;
    for (const PlayerSetup& p : players) {
        one_offer.push_back(p.picks[kPlOneOffer - kPlGovernment] != 0);
    }
    return [rules = leaders, one_offer, kinds](Rng& rng) {
        LeaderState ls;
        ls.num_players = static_cast<int>(one_offer.size());
        if (const EmpireLayout& lay = layout_for_slots(one_offer.size()); lay.slots > ls.players.count()) {
            ls.players = RecordTable(wide::kPlayer, lay.slots);
        }
        for (std::size_t p = 0; p < one_offer.size(); ++p) {
            ls.players.w8(static_cast<int>(p), kPlOneOffer, one_offer[p] ? 1 : 0);
        }
        for (std::size_t i = 0; i < kinds.size() && i < static_cast<std::size_t>(kLeaderSlotCount); ++i) {
            ls.leaders.w8(static_cast<int>(i), kLeKind, kinds[i]);
        }
        ls.rng = rng;
        Leaders(ls, rules).initial_offers();
        rng = ls.rng;
        std::vector<std::pair<std::int32_t, std::int32_t>> out;
        for (int i = 0; i < kLeaderSlotCount; ++i) {
            if (ls.leaders.u8(i, kLeStatus) == kLeOffered) {
                out.emplace_back(i, ls.leaders.u8(i, kLeEmployer));
            }
        }
        return out;
    };
}

// Galaxy settings plus what the advanced start adds.
GalaxySettings new_game_galaxy_settings(const NewGameSettings& settings, const NewGameStart& start,
                                        const LeaderRules& leaders, std::uint32_t seed,
                                        const std::vector<std::uint8_t>& leader_kinds) {
    GalaxySettings g = make_galaxy_settings(settings, start.traits, seed);
    if (settings.tech_level == 2) {
        g.leader_offers = start_leader_offers(leaders, start.players, leader_kinds);
    }
    return g;
}

}  // namespace openmoo2::sim
