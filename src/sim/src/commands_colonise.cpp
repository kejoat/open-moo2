// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Founding colonies and outposts as a player (docs/re/colonise-question.md, issue #255): which star asks after a turn,
// the answers of the question and of the planet choice, and the colonise and outpost buttons of the fleet panel.
#include <algorithm>
#include <format>
#include <optional>
#include <utility>

#include "command_support.hpp"
#include "movement_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
using namespace econ;

namespace {

// Offsets in the player, star, colony and ship records; ship kinds.
constexpr int kEliminated = 0x24;
constexpr int kTreasury = 0x32;
constexpr int kStarMarkOwner = 0x14;
constexpr int kStarDeclined = 0x35;    // bit n: no question for the ships of empire n that wait here
constexpr int kStarController = 0x37;  // the one empire that may settle here now (the turn's controller pass)
constexpr int kColonyOutpost = 6;
constexpr int kColonyQueue = 0x115;
constexpr int kColonyNotice = 0x123;
constexpr int kColonyBase = 0x136 + 11;  // the finished colony base (building 11) waits here for its planet
constexpr int kShipStar = 0x65;
constexpr int kShipOrderPlanet = 0x1C;
constexpr int kShipOrderFlag = 0x24;
constexpr int kShipNew = 0x80;
constexpr int kColonyShip = 1;
constexpr int kOutpostShip = 4;
constexpr int kNone = -1;

// A refused order.
CommandResult refuse(CommandRefusal why, std::string message) {
    OPENMOO2_LOG_DEBUG("sim", "colonise order refused: {}", message);
    return {.refusal = why, .message = std::move(message), .bc = 0, .production = 0};
}

bool plays(const TurnState& ts, PlayerId player) {
    return static_cast<int>(player) < ts.num_players && ts.players.u8(player, kEliminated) == 0;
}

CommandResult not_in_game(const TurnState& ts, PlayerId player) {
    return refuse(CommandRefusal::unknown_player,
                  std::format("empire {} is not in the game ({} empires)", player, ts.num_players));
}

// The planet in an orbit of the star, -1 none.
int star_planet(const RecordTable& stars, int star, int orbit) {
    return stars.i16(star, cmd::kStarOrbits + 2 * orbit);
}

// The last own colony of the star (outermost orbit first) with a finished colony base.
template <class State>
int base_colony(const State& st, int player, int star) {
    for (int k = 4; k >= 0; --k) {
        const int planet = star_planet(st.stars, star, k);
        const int colony = planet < 0 ? kNone : st.planets.i16(planet, 0);
        if (colony >= 0 && st.colonies.i8(colony, 0) == player && st.colonies.u8(colony, kColonyBase) != 0) {
            return colony;
        }
    }
    return kNone;
}

// The last ship of that kind of the empire at the star; ships completed in this turn do not count.
int waiting_ship(const TurnState& ts, int player, int kind, int star) {
    for (int i = ts.num_ships - 1; i >= 0; --i) {
        if (ts.ships.u8(i, mov::kShKind) == kind && ts.ships.i8(i, mov::kShOwner) == player &&
            ts.ships.i16(i, kShipStar) == star && ts.ships.i8(i, mov::kShMode) <= 4 && ts.ships.u8(i, kShipNew) == 0) {
            return i;
        }
    }
    return kNone;
}

// The ordered planet of a ship while it is still free, else -1.
int free_ordered_planet(const TurnState& ts, int ship) {
    if (ts.ships.u16(ship, kShipOrderFlag) != 1) {
        return kNone;
    }
    const int planet = ts.ships.i16(ship, kShipOrderPlanet);
    return planet >= 0 && planet < ts.num_planets && ts.planets.u16(planet, 0) == 0xFFFF ? planet : kNone;
}

// The turn's bit set of stars that need no question any more.
bool star_done(const TurnState& ts, int star) {
    const auto byte = static_cast<std::size_t>(star) / 8;
    return byte < ts.colonise_done.size() && ((ts.colonise_done[byte] >> (star & 7)) & 1) != 0;
}

void set_star_done(TurnState& ts, int star) {
    const auto byte = static_cast<std::size_t>(star) / 8;
    if (byte < ts.colonise_done.size()) {
        ts.colonise_done[byte] = static_cast<std::uint8_t>(ts.colonise_done[byte] | (1U << (star & 7)));
    }
}

// What waits at one star for the answer.
struct Waiting {
    int star = kNone;
    int base = kNone;     // colony with a finished base
    int colony = kNone;   // colony ship
    int outpost = kNone;  // outpost ship
    [[nodiscard]] bool founds_outpost() const { return base == kNone && (colony == kNone || outpost != kNone); }
};

// Planets of kind "planet" at the star that are free or hold an outpost of the empire (0xe60c8).
template <class State>
int colonizable_planets(const State& st, int player, int star) {
    int n = 0;
    for (int k = 0; k < 5; ++k) {
        const int planet = star_planet(st.stars, star, k);
        if (planet < 0 || st.planets.u8(planet, cmd::kPlanetKind) != cmd::kPlanetKindPlanet) {
            continue;
        }
        const int colony = st.planets.i16(planet, 0);
        if (colony < 0 || (st.colonies.u8(colony, kColonyOutpost) != 0 && st.colonies.i8(colony, 0) == player)) {
            ++n;
        }
    }
    return n;
}

// Bodies of any kind at the star where nothing stands.
template <class State>
int free_bodies(const State& st, int star) {
    int n = 0;
    for (int k = 0; k < 5; ++k) {
        const int planet = star_planet(st.stars, star, k);
        n += planet >= 0 && st.planets.i16(planet, 0) == kNone ? 1 : 0;
    }
    return n;
}

// The star that asks next, highest number first; the stars passed on the way are the ones the original marks as done.
template <class Passed>
std::optional<Waiting> next_star(const TurnState& ts, int player, bool together, const Passed& passed) {
    for (int star = ts.num_stars - 1; star >= 0; --star) {
        if (ts.stars.i8(star, kStarController) != player || star_done(ts, star)) {
            continue;
        }
        Waiting w{.star = star,
                  .base = base_colony(ts, player, star),
                  .colony = waiting_ship(ts, player, kColonyShip, star),
                  .outpost = waiting_ship(ts, player, kOutpostShip, star)};
        if (together) {  // fix.fleets.settlers_together: a ship without a place here does not ask for the others
            w.colony = colonizable_planets(ts, player, star) > 0 ? w.colony : kNone;
            w.outpost = free_bodies(ts, star) > 0 ? w.outpost : kNone;
        }
        const bool ships = w.colony != kNone || w.outpost != kNone;
        if (w.base != kNone ||
            (ships && (ts.stars.mask(star, kStarDeclined) & layout_of(ts.players).bit(player)) == 0)) {
            return w;
        }
        passed(star);
    }
    return std::nullopt;
}

// The question the screen shows for that star.
ColoniseQuestion question_of(const TurnState& ts, const Waiting& w) {
    const bool outpost = w.founds_outpost();
    const int ship = w.base != kNone ? kNone : outpost ? w.outpost : w.colony;
    const int planet = ship == kNone ? kNone : free_ordered_planet(ts, ship);
    return {.ship = ship == kNone ? kNoColoniseShip : static_cast<std::uint16_t>(ship),
            .planet = planet == kNone ? kNoColonisePlanet : static_cast<std::uint16_t>(planet),
            .star = static_cast<std::uint8_t>(w.star),
            .outpost = outpost};
}

// Whether the turn kept a free colony record for the empire.
bool has_free_colony(const TurnState& ts, PlayerId player) {
    for (int c = 0; c < ts.colonies.count(); ++c) {
        if (ts.colonies.i8(c, 1) == static_cast<int>(player)) {
            return true;
        }
    }
    return false;
}

// What the box says about a clicked planet: a colony needs a planet without a colony (an outpost may stand there), an
// outpost any body where nothing stands. 1.31 does not ask whose outpost it is, so the colony takes it over;
// `own_only` (fix.colony.foreign_outpost_safe, #897) = an outpost of another empire is no place.
CommandResult check_target(const TurnState& ts, PlayerId player, int star, int planet, bool outpost, bool own_only) {
    bool at_star = false;
    for (int k = 0; k < 5; ++k) {
        at_star = at_star || (planet >= 0 && star_planet(ts.stars, star, k) == planet);
    }
    if (!at_star || planet >= ts.num_planets) {
        return refuse(CommandRefusal::bad_planet, std::format("planet {} is not a planet of star {}", planet, star));
    }
    const int colony = ts.planets.i16(planet, 0);
    if (outpost ? colony != kNone
                : ts.planets.u8(planet, cmd::kPlanetKind) != cmd::kPlanetKindPlanet ||
                      (colony != kNone && ts.colonies.u8(colony, kColonyOutpost) == 0)) {
        return refuse(CommandRefusal::bad_planet, std::format("planet {} cannot take {} now (kind {}, colony {})",
                                                              planet, outpost ? "an outpost" : "a colony",
                                                              ts.planets.u8(planet, cmd::kPlanetKind), colony));
    }
    if (own_only && colony != kNone && ts.colonies.i8(colony, 0) != static_cast<int>(player)) {
        return refuse(CommandRefusal::bad_planet,
                      std::format("planet {} holds an outpost of empire {}", planet, ts.colonies.i8(colony, 0)));
    }
    if (colony == kNone && !has_free_colony(ts, player)) {
        return refuse(CommandRefusal::no_free_colony,
                      std::format("no colony slot is reserved for empire {} (founding needs one)", player));
    }
    return {};
}

// Founds the colony or outpost and recomputes the star's owner byte.
void found(EconomyState& st, const TurnRules& rules, int player, int star, int planet, bool outpost) {
    Ai ai(st, rules.economy, rules.ai);
    if (outpost) {
        ai.found_outpost(planet, player);
    } else {
        ai.found_colony(planet, player);
    }
    // The owner byte of the map's star names is computed again after the founding: the own empire goes first.
    st.stars.w8(star, kStarMarkOwner, player);
}

// Every finished base of the empire at the star is given back for half of its cost.
int refund_bases(EconomyState& st, const EconomyRules& rules, int player, int star) {
    int bc = 0;
    for (int c = base_colony(st, player, star); c != kNone; c = base_colony(st, player, star)) {
        st.colonies.w8(c, kColonyBase, 0);
        if (rules.repeat_settlement_base) {
            end_base_repeat(st.colonies, c);
        }
        bc += rules.base_refund();
    }
    if (bc != 0) {
        st.players.w32(player, kTreasury,
                       static_cast<std::int64_t>(static_cast<std::int32_t>(st.players.u32(player, kTreasury))) + bc);
    }
    return bc;
}

// The base that asks is given back alone (fix.colony.base_needs_place): the question names the price of one.
int refund_base(EconomyState& st, const EconomyRules& rules, int player, int colony) {
    const int bc = rules.base_refund();
    st.colonies.w8(colony, kColonyBase, 0);
    if (rules.repeat_settlement_base) {
        end_base_repeat(st.colonies, colony);
    }
    st.players.w32(player, kTreasury,
                   static_cast<std::int64_t>(static_cast<std::int32_t>(st.players.u32(player, kTreasury))) + bc);
    return bc;
}

// The ship is used up by the founding.
void leave_service(EconomyState& st, int ship) {
    st.ships.w16(ship, kShipStar, 0xFFFF);
    st.ships.w8(ship, mov::kShMode, mov::kModeFree);
}

// fix.ui.points_after_landing: 1.31 makes the sums while the ship still counts (an outpost makes none).
void sums_after_landing(EconomyState& st, const TurnRules& rules, int player) {
    if (rules.small.fix_points_after_landing) {
        Ai(st, rules.economy, rules.ai).player_calculations(player);
    }
}

// The answer for the star that asks (`planet` -1: no colony).
CommandResult answer_star(TurnState& ts, const TurnRules& rules, PlayerId player, const Waiting& w, int planet) {
    const bool outpost = w.founds_outpost();
    if (planet >= 0) {
        if (auto r = check_target(ts, player, w.star, planet, outpost, rules.small.fix_foreign_outpost_safe); !r.ok()) {
            return r;
        }
    }
    int refund = 0;
    bool done = planet < 0;
    {
        cmd::EconomyLoan loan(ts);
        EconomyState& st = ts.economy_shell;
        // The original forgets the planets of both ships at every answer (0xFDB01), so the second one asks with the
        // free choice. With fix.fleets.settlers_together only a ship that founds or a NO loses its order (#2070).
        const int founder = w.base != kNone ? kNone : outpost ? w.outpost : w.colony;
        const bool only_founder = rules.small.fix_settlers_together && planet >= 0;
        for (const int ship : {w.colony, w.outpost}) {
            if (ship != kNone && (!only_founder || ship == founder)) {
                st.ships.w16(ship, kShipOrderPlanet, 0xFFFF);
                st.ships.w16(ship, kShipOrderFlag, 0);
            }
        }
        if (planet < 0 && w.base != kNone && rules.small.fix_base_needs_place) {
            refund = refund_base(st, rules.economy, player, w.base);
            done = base_colony(st, player, w.star) == kNone;  // the next base asks for itself
            if (done) {
                st.stars.add_to_mask(w.star, kStarDeclined, layout_of(st.players).bit(player));
            }
        } else if (planet < 0) {
            refund = refund_bases(st, rules.economy, player, w.star);
            st.stars.add_to_mask(w.star, kStarDeclined, layout_of(st.players).bit(player));
        } else {
            found(st, rules, player, w.star, planet, outpost);
            if (w.base != kNone) {
                st.colonies.w8(w.base, kColonyBase, 0);
            } else {
                leave_service(st, outpost ? w.outpost : w.colony);
                sums_after_landing(st, rules, player);
            }
            if (const int colony = st.planets.i16(planet, 0); !outpost && colony >= 0) {
                // The colony screen opens on the new colony and is closed again: trade goods in the queue, the notice
                // is read. (After the fleet panel's button the map comes back instead and both stay as founded.)
                st.colonies.w16(colony, kColonyQueue, 0xFFFE);
                st.colonies.w16(colony, kColonyNotice, 0xFFFF);
            }
            if (!outpost && colonizable_planets(st, player, w.star) == 0) {
                // With fix.fleets.settlers_together an outpost ship may still have a place.
                done = !rules.small.fix_settlers_together || free_bodies(st, w.star) == 0;
                refund = refund_bases(st, rules.economy, player, w.star);
            }
        }
    }
    if (done) {
        set_star_done(ts, w.star);
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {}: star {} answered: {} on planet {} (base refund {} BC)", player, w.star,
                       planet < 0 ? "nothing"
                       : outpost  ? "outpost"
                                  : "colony",
                       planet, refund);
    finish_turn_reports(ts, rules);
    return {.refusal = CommandRefusal::none,
            .message =
                std::format("star {}: {} (base refund {} BC)", w.star,
                            planet < 0 ? std::string{"nothing founded"}
                                       : std::format("{} founded on planet {}", outpost ? "outpost" : "colony", planet),
                            refund),
            .bc = refund,
            .production = 0};
}

// Refusal of an answer for a star that does not ask.
CommandResult no_question(int star) {
    return refuse(CommandRefusal::bad_star, std::format("star {} has no colonise question to answer now", star));
}

}  // namespace

std::optional<ColoniseQuestion> next_colonise_question(const TurnState& ts, PlayerId player, bool settlers_together) {
    if (!plays(ts, player) || ts.stardate == 35000) {
        return std::nullopt;  // the original reports nothing at the start of a game
    }
    if (((ts.reports_done >> player) & 1) != 0) {
        return std::nullopt;  // the reports of this turn are through: a loaded save asks after the next turn
    }
    const auto w = next_star(ts, player, settlers_together, [](int) {});
    return w ? std::optional{question_of(ts, *w)} : std::nullopt;
}

bool base_holds_list(const TurnState& ts, PlayerId player, int star) {
    for (int k = 0; k < 5; ++k) {
        const int planet = star_planet(ts.stars, star, k);
        const int colony = planet < 0 ? kNone : ts.planets.i16(planet, 0);
        if (colony >= 0 && ts.colonies.i8(colony, 0) == static_cast<int>(player) &&
            ts.colonies.u8(colony, kColonyBase) != 0 && ts.colonies.i16(colony, kColonyQueue) == kColonyBaseBuilding) {
            return true;
        }
    }
    return false;
}

bool colony_ship_has_place(const TurnState& ts, const TurnRules& rules, PlayerId player) {
    for (int ship = 0; ship < ts.num_ships; ++ship) {
        const int star = ts.ships.i16(ship, kShipStar);
        if (ts.ships.u8(ship, mov::kShKind) != kColonyShip || ts.ships.i8(ship, mov::kShOwner) != player ||
            ts.ships.i8(ship, mov::kShMode) > 4 || star < 0 || star >= ts.num_stars ||
            ts.stars.i8(star, kStarController) != player) {
            continue;
        }
        for (int k = 0; k < 5; ++k) {
            const int planet = star_planet(ts.stars, star, k);
            if (planet >= 0 &&
                check_target(ts, player, star, planet, false, rules.small.fix_foreign_outpost_safe).ok()) {
                return true;
            }
        }
    }
    return false;
}

bool mark_settled_stars(TurnState& ts, int player, bool settlers_together) {
    return next_star(ts, player, settlers_together, [&ts](int star) { set_star_done(ts, star); }).has_value();
}

CommandResult settlers_wait(TurnState& ts, const TurnRules& rules, PlayerId player, int star) {
    if (const auto w = next_star(ts, player, rules.small.fix_settlers_together, [](int) {}); !w || w->star != star) {
        return no_question(star);
    }
    if (has_free_colony(ts, player)) {
        return refuse(
            CommandRefusal::not_possible,
            std::format("empire {} has a free colony slot: the settlers of star {} need an answer", player, star));
    }
    set_star_done(ts, star);
    return {.message = std::format("the settlers at star {} wait for a free colony slot", star)};
}

CommandResult apply_colonise_command(TurnState& ts, const TurnRules& rules, PlayerId player, const ColoniseShip& o) {
    if (!plays(ts, player)) {
        return not_in_game(ts, player);
    }
    const auto w = next_star(ts, player, rules.small.fix_settlers_together, [](int) {});
    const ColoniseQuestion q = w ? question_of(ts, *w) : ColoniseQuestion{};
    if (!w || q.ship != o.ship || q.planet == kNoColonisePlanet) {
        return refuse(
            CommandRefusal::bad_ship,
            std::format("ship {} is not the one that asks now (a ship at a star the empire may settle, with a "
                        "colonise order for a free planet)",
                        o.ship));
    }
    return answer_star(ts, rules, player, *w, o.accept ? q.planet : kNone);
}

CommandResult apply_colonise_command(TurnState& ts, const TurnRules& rules, PlayerId player, const SettleStar& o) {
    if (!plays(ts, player)) {
        return not_in_game(ts, player);
    }
    const auto w = next_star(ts, player, rules.small.fix_settlers_together, [](int) {});
    if (!w || w->star != o.star || question_of(ts, *w).planet != kNoColonisePlanet) {
        return no_question(o.star);
    }
    return answer_star(ts, rules, player, *w, o.planet);
}

CommandResult apply_colonise_command(TurnState& ts, const TurnRules& rules, PlayerId player, const FoundByShip& o) {
    if (!plays(ts, player)) {
        return not_in_game(ts, player);
    }
    const int kind = o.ship < ts.num_ships ? ts.ships.u8(o.ship, mov::kShKind) : 0;
    const int star = o.ship < ts.num_ships ? ts.ships.i16(o.ship, kShipStar) : kNone;
    if ((kind != kColonyShip && kind != kOutpostShip) ||
        ts.ships.i8(o.ship, mov::kShOwner) != static_cast<int>(player) || ts.ships.u8(o.ship, mov::kShMode) != 0 ||
        star < 0 || star >= ts.num_stars) {
        return refuse(CommandRefusal::bad_ship,
                      std::format("ship {} is not a colony or outpost ship of empire {} in orbit", o.ship, player));
    }
    if (ts.stars.i8(star, kStarController) != static_cast<int>(player)) {
        return refuse(CommandRefusal::bad_star, std::format("empire {} may not settle at star {} now", player, star));
    }
    const bool outpost = kind == kOutpostShip;
    if (auto r = check_target(ts, player, star, o.planet, outpost, rules.small.fix_foreign_outpost_safe); !r.ok()) {
        return r;
    }
    cmd::EconomyLoan loan(ts);
    EconomyState& st = ts.economy_shell;
    found(st, rules, player, star, o.planet, outpost);
    st.ships.w8(o.ship, mov::kShMode, mov::kModeFree);
    sums_after_landing(st, rules, player);
    OPENMOO2_LOG_DEBUG("sim", "empire {}: ship {} founds {} on planet {}", player, o.ship,
                       outpost ? "an outpost" : "a colony", o.planet);
    return {
        .refusal = CommandRefusal::none,
        .message = std::format("ship {}: {} founded on planet {}", o.ship, outpost ? "outpost" : "colony", o.planet),
        .bc = 0,
        .production = 0};
}

// What a colony on the planet would give the empire: the numbers of the planet choice.
ColonyOutlook colony_outlook(const EconomyState& st, const EconomyRules& rules, int planet, int player,
                             bool real_upkeep) {
    constexpr int kFoodTrait = 0x8A1, kIndustryTrait = 0x8A2, kResearchTrait = 0x8A3, kLowGravity = 0x8A9,
                  kHighGravity = 0x8AA, kAquatic = 0x8AB, kTolerant = 0x8B6;
    constexpr int kFarmTech = 0x134, kIndustryTech = 0x183, kResearchTech = 0x16B, kKnown = 3;
    const RecordTable& pp = st.players;
    const int gravity = st.planets.u8(planet, 6);
    const auto climate = static_cast<std::size_t>(std::min<int>(st.planets.u8(planet, 8), 9));
    const int base_food = st.planets.u8(planet, 0xB);
    ColonyOutlook out;
    // The original calls a tolerant race free of the extra upkeep, but the economy takes it (#849).
    out.maintenance_percent = real_upkeep || pp.u8(player, kTolerant) == 0 ? rules.maintenance_percent[climate] : 0;
    if ((gravity == 0 && pp.u8(player, kLowGravity) == 0) || (gravity == 1 && pp.u8(player, kLowGravity) != 0)) {
        out.worker_percent = -25;
    } else if (gravity == 2 && pp.u8(player, kHighGravity) == 0) {
        out.worker_percent = -50;
    }
    out.food_half = base_food == 0 && pp.u8(player, kFarmTech) == kKnown ? rules.tech_barren_food : base_food * 2;
    out.food_half = rules.each(out.food_half);
    if (out.food_half > 0) {
        out.food_half += pp.i8(player, kFoodTrait);
        if (pp.u8(player, kAquatic) != 0) {
            // Tundra and swamp count as terran, ocean and terran as gaia.
            if (climate == 4 || climate == 6) {
                out.food_half += (rules.climate_food[8] - rules.climate_food[climate]) * 2;
            } else if (climate == 5 || climate == 8) {
                out.food_half += (rules.climate_food[9] - rules.climate_food[climate]) * 2;
            }
        }
        out.food_half = std::max(rules.each_of_race(out.food_half), 1);
    }
    const auto richness = static_cast<std::size_t>(std::min<int>(st.planets.u8(planet, 0xA), 4));
    const int worker = rules.each(rules.mineral_industry[richness] +
                                  (pp.u8(player, kIndustryTech) == kKnown ? rules.tech_worker_industry : 0));
    out.industry = std::max(rules.each_of_race(worker + pp.i8(player, kIndustryTrait)), 1);
    // Never less than 1, as in a colony (Economy::pop_base): a mod's smaller basis and the race can ask for less.
    const int scientist = rules.each(rules.scientist_research + rules.research_of_special(st.planets.u8(planet, 0xF)));
    out.research =
        std::max(rules.each_of_race(scientist + pp.i8(player, kResearchTrait) +
                                    (pp.u8(player, kResearchTech) == kKnown ? rules.tech_scientist_research : 0)),
                 1);
    EconomyState copy = st;
    out.max_population = static_cast<std::int16_t>(Economy(copy, rules).max_population(planet, player));
    return out;
}

}  // namespace openmoo2::sim
