// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Fleet orders of the fleets screen and the fleet panel besides the move order (issue #248): scrapping, relocations,
// engaging, unloading transports, the attack through the portal.
#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <utility>

#include "command_support.hpp"
#include "leader_service.hpp"
#include "log_support.hpp"
#include "movement_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/design_spec.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/fleet_orders.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/sees_all.hpp"

namespace openmoo2::sim {
namespace {

using cmd::EconomyLoan;

// Offsets in the player, ship, star and colony records; ship kinds and modes.
constexpr int kEliminated = 0x24;
constexpr int kTreasury = 0x32;
constexpr int kAppState = 0x117;  // u8 per application: 3 = known
constexpr int kKnown = 3;
constexpr int kMarinePick = 0x8BD;
constexpr int kShDrive = 0x13, kShComputer = 0x15, kShArmour = 0x16, kShWeapons = 0x1C, kShBuilder = 0x5D,
              kShCost = 0x5E, kShNew = 0x80;
constexpr int kShipKindCombat = 0, kShipKindTransport = 2;
constexpr int kModeOrbit = 0, kModeSitting = 4, kModeOrdered = 2;
constexpr int kStRelocation = 0x54;  // u16 per empire: the star its new ships go to, 0xFFFF none
constexpr int kCoInfantry = 0x130, kCoPlanet = 2, kPlanetSize = 5;
constexpr int kMarinesPerTransport = 4;
constexpr int kSpecialsFirst = 1, kSpecialsLast = 0x26;

// A refused order: the reason and the message.
CommandResult refuse(CommandRefusal why, std::string message) {
    OPENMOO2_LOG_DEBUG("sim", "fleet order refused ({}): {}", to_string(why), message);
    CommandResult r;
    r.refusal = why;
    r.message = std::move(message);
    return r;
}

// The movement shell borrows the turn state's tables for one order.
class MovementLoan {
public:
    explicit MovementLoan(TurnState& ts) : ts_(ts) {
        MovementState& m = ts.movement_shell;
        m.num_ships = ts.num_ships;
        m.num_stars = ts.num_stars;
        m.num_players = ts.num_players;
        m.num_colonies = ts.num_colonies;
        m.game_mode = ts.game_mode;
        update_flux_state(ts);
        m.restrict_mode = ts.diplomacy.flux_state;
        m.moved = ts.interesting;
        swap_all();
        m.take_stars(ts.stars);
    }
    MovementLoan(const MovementLoan&) = delete;
    MovementLoan& operator=(const MovementLoan&) = delete;
    ~MovementLoan() {
        MovementState& m = ts_.movement_shell;
        m.give_back_stars(ts_.stars);
        swap_all();
        m.effects.clear();
    }

private:
    void swap_all() {
        MovementState& m = ts_.movement_shell;
        std::swap(m.players, ts_.players);
        std::swap(m.ships, ts_.ships);
        std::swap(m.leaders, ts_.leaders);
        std::swap(m.colonies, ts_.colonies);
        std::swap(m.planets, ts_.planets);
    }
    TurnState& ts_;
};

// The empire's bit in one of the star's masks; false for a star that does not exist.
bool star_bit(const TurnState& ts, int star, int offset, int player) {
    return star >= 0 && star < ts.num_stars && (ts.stars.mask(star, offset) & layout_of(ts.players).bit(player)) != 0;
}

// The star at a map position (0x7A3E3 without the free map point, which has no marks), -1 none.
int star_at(const TurnState& ts, int x, int y) {
    for (int s = 0; s < ts.num_stars; ++s) {
        if (ts.stars.u16(s, mov::kStX) == x && ts.stars.u16(s, mov::kStY) == y) {
            return s;
        }
    }
    return -1;
}

// By the ship's map position, so also for a ship already ordered away.
int star_of_ship(const TurnState& ts, int ship) {
    return star_at(ts, ts.ships.u16(ship, mov::kShX), ts.ships.u16(ship, mov::kShY));
}

// A guardian at a star with a colony of the player, who sees everything there.
bool guard_at_own_star(const TurnState& ts, PlayerId player, int star) {
    if (!star_bit(ts, star, mov::kStColonized, static_cast<int>(player))) {
        return false;
    }
    for (int s = 0; s < ts.num_ships; ++s) {
        if (ts.ships.u8(s, mov::kShMode) == kModeOrbit &&
            layout_of(ts.players).special(ts.ships.i8(s, mov::kShOwner)) && ts.ships.u16(s, mov::kShTrip) == star) {
            return true;
        }
    }
    return false;
}

// The empire exists and still plays.
CommandResult check_player(const TurnState& ts, PlayerId player) {
    if (static_cast<int>(player) >= ts.num_players || ts.players.u8(player, kEliminated) != 0) {
        return refuse(CommandRefusal::unknown_player,
                      std::format("empire {} is not in the game ({} empires)", player, ts.num_players));
    }
    return {};
}

// The ships of an order: the empire's own, none twice, all at one place.
CommandResult check_ships(const TurnState& ts, PlayerId player, const std::vector<std::uint16_t>& slots) {
    if (auto r = check_player(ts, player); !r.ok()) {
        return r;
    }
    if (slots.empty()) {
        return refuse(CommandRefusal::no_ships, "the ship list is empty");
    }
    for (std::size_t k = 0; k < slots.size(); ++k) {
        const int slot = slots[k];
        if (slot >= ts.num_ships || ts.ships.u8(slot, mov::kShMode) > kModeOrdered) {
            return refuse(
                CommandRefusal::bad_ship,
                std::format("ship slot {} holds no ship that is on the map ({} slots used)", slot, ts.num_ships));
        }
        if (ts.ships.i8(slot, mov::kShOwner) != static_cast<int>(player)) {
            return refuse(CommandRefusal::bad_ship, std::format("ship {} belongs to empire {}, not to empire {}", slot,
                                                                ts.ships.i8(slot, mov::kShOwner), player));
        }
        const auto here = slots.begin() + static_cast<std::ptrdiff_t>(k);
        if (std::find(slots.begin(), here, slots[k]) != here) {
            return refuse(CommandRefusal::bad_ship, std::format("ship {} is listed twice", slot));
        }
        if (ts.ships.u16(slot, mov::kShX) != ts.ships.u16(slots.front(), mov::kShX) ||
            ts.ships.u16(slot, mov::kShY) != ts.ships.u16(slots.front(), mov::kShY)) {
            return refuse(
                CommandRefusal::bad_ship,
                std::format("ship {} is not where ship {} is: an order goes to one place", slot, slots.front()));
        }
    }
    return {};
}

// 0xEDD73 and 0xEDDD8: a quarter of the cost for a ship in orbit or waiting to leave at a star with a colony of its
// owner, else nothing.
int scrap_value(const TurnState& ts, int ship) {
    const int mode = ts.ships.u8(ship, mov::kShMode);
    int star = -1;
    if (mode == kModeOrbit || mode == kModeSitting) {
        star = ts.ships.i16(ship, mov::kShTrip);
    } else if (mode == kModeOrdered) {
        star = star_of_ship(ts, ship);
    }
    const bool pays = star_bit(ts, star, mov::kStColonized, ts.ships.i8(ship, mov::kShOwner));
    return pays ? ts.ships.i16(ship, kShCost) / 4 : 0;
}

// 0xE2D72: every colony of the empire, then its sums.
void recalc_empire(TurnState& ts, const TurnRules& rules, int player) {
    EconomyLoan loan(ts);
    Ai(ts.economy_shell, rules.economy, rules.ai).player_calculations(player);
}

// A technology gain outside the turn loop (0xE4204) with its side effects.
void gain_technology(TurnState& ts, const TurnRules& rules, int player, int app) {
    ResearchState& rs = ts.research_shell;
    std::vector<ResearchEffect> effects;
    std::swap(rs.players, ts.players);
    std::swap(rs.rng, ts.rng);
    rs.num_players = ts.num_players;
    rs.options = ts.options;
    rs.options.difficulty = ts.difficulty;
    rs.options.stardate_x10 = ts.stardate;
    (void)Research(rs, rules.research).gain_app(player, app);
    std::swap(effects, rs.effects);
    std::swap(rs.rng, ts.rng);
    std::swap(rs.players, ts.players);
    apply_tech_gain_effects(ts, rules, effects);
}

// 0x72B33: what the empire learns from a scrapped ship another empire built: one of the technologies in it that the
// empire does not know, and each further one with a chance that falls from 25 % by 5 % per technology taken.
// Technology 0 ("nothing" in the component tables) counts as unknown, so it takes part in the draw and gives nothing; a
// technology in two parts of the ship can be drawn twice. The list keeps both: the original's message shows them.
std::vector<int> plunder_ship(TurnState& ts, const TurnRules& rules, int ship, int player) {
    const DesignRules& d = rules.design;
    const RecordTable& sh = ts.ships;
    const auto at = [](const auto& matrix, int row, int column) {
        return row >= 0 && row < static_cast<int>(matrix.size())
                   ? static_cast<int>(matrix[static_cast<std::size_t>(row)][static_cast<std::size_t>(column)])
                   : 0;
    };
    std::vector<int> found;
    const auto look = [&](int app) {
        // What a campaign has locked nobody learns, not even from a ship (#2502).
        if (ts.players.u8(player, kAppState + app) != kKnown && !technology_locked(ts.players, player, app)) {
            found.push_back(app);
        }
    };
    // The best fuel cell of the ship's present owner, so never a new one while the empire has any.
    int fuel = 0;
    for (int k = 0; k < kDesignFuels; ++k) {
        if (ts.players.u8(sh.i8(ship, mov::kShOwner), kAppState + at(d.fuel, k, 0)) == kKnown &&
            at(d.fuel, fuel, 1) < at(d.fuel, k, 1)) {
            fuel = k;
        }
    }
    look(at(d.fuel, fuel, 0));
    look(at(d.drive, sh.u8(ship, kShDrive), 0));
    look(at(d.computer, sh.u8(ship, kShComputer), 0));
    look(at(d.armour, sh.u8(ship, kShArmour), 0));
    for (int k = 0; k < 8; ++k) {
        if (const int weapon = sh.i16(ship, kShWeapons + 8 * k); weapon > 0) {
            look(at(d.weapon, weapon, 0));
        }
    }
    for (int s = kSpecialsFirst; s <= kSpecialsLast; ++s) {
        if (mov::bit_test(sh, ship, mov::kShSpecials, s) != 0) {
            look(at(d.special, s, 0));
        }
    }
    std::vector<int> taken;
    if (found.empty()) {
        OPENMOO2_LOG_DEBUG("sim", "empire {} learns nothing from ship {}", player, ship);
        return taken;
    }
    const auto draw = [&ts](int n) { return static_cast<int>(ts.rng.rnd(static_cast<std::uint32_t>(n))); };
    const auto first = static_cast<std::size_t>(draw(static_cast<int>(found.size())) - 1);
    taken.push_back(found[first]);
    for (std::size_t k = 0; k < found.size(); ++k) {
        if (k != first && draw(100) - 1 < 25 - 5 * (static_cast<int>(taken.size()) - 1)) {
            taken.push_back(found[k]);
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {} learns from ship {}: technologies [{}] of {} unknown", player, ship,
                       joined(taken), found.size());
    for (const int app : taken) {
        if (app != 0) {
            gain_technology(ts, rules, player, app);
        }
    }
    return taken;
}

// Refund (at an own colony, with what captured ships teach), officers to the pool, ships removed.
CommandResult scrap_ships(TurnState& ts, const TurnRules& rules, PlayerId player, const ScrapShips& o) {
    if (auto r = check_ships(ts, player, o.ships); !r.ok()) {
        return r;
    }
    const ScrapFacts facts = scrap_facts(ts, player, o.ships);
    CommandResult out;
    if (facts.value > 0 && facts.at_own_colony) {
        ts.players.w32(player, kTreasury, static_cast<std::int64_t>(ts.players.u32(player, kTreasury)) + facts.value);
        for (const std::uint16_t ship : o.ships) {
            if (ts.ships.u8(ship, kShBuilder) != ts.ships.u8(ship, mov::kShOwner)) {
                for (const int app : plunder_ship(ts, rules, ship, static_cast<int>(player))) {
                    out.technologies.push_back({.ship = ship, .app = app});
                }
            }
        }
        out.bc = facts.value;
    }
    for (const std::uint16_t ship : facts.officers_on) {
        const int officer = ts.ships.i16(ship, mov::kShOfficer);
        if (officer < ts.leaders.count() &&
            !(rules.leaders.fix_gone_stays_gone && stays_gone(ts.leaders, ts.ships, officer))) {
            ts.leaders.w8(officer, mov::kLdState, 0);
            ts.leaders.w16(officer, mov::kLdLoc, 0xFFFF);
            ts.leaders.w8(officer, mov::kLdTimer, 0);
        }
        ts.ships.w16(ship, mov::kShOfficer, 0xFFFF);
    }
    {
        MovementLoan loan(ts);
        Movement mv(ts.movement_shell, rules.movement, rules.leaders);
        for (const std::uint16_t ship : o.ships) {
            mv.remove_ship(ship);
        }
    }
    recalc_empire(ts, rules, static_cast<int>(player));
    OPENMOO2_LOG_DEBUG("sim", "empire {} scraps {} ships (first {}) for {} BC, {} officers, {} technologies", player,
                       o.ships.size(), o.ships.front(), out.bc, facts.officers_on.size(), out.technologies.size());
    out.message = std::format("{} ship(s) scrapped for {} BC, {} officer(s) back in the pool, {} technologies",
                              o.ships.size(), out.bc, facts.officers_on.size(), out.technologies.size());
    return out;
}

// The end of the refusal message of a relocation.
std::string_view relocation_text(RelocationIssue issue) {
    switch (issue) {
        case RelocationIssue::black_hole:
            return "is a black hole";
        case RelocationIssue::unexplored:
            return "is not explored";
        case RelocationIssue::monster:
            return "has a guardian";
        case RelocationIssue::no_colony:
            return "has no colony of the empire";
        case RelocationIssue::lane_blocked:
            return "lies behind a black hole";
        case RelocationIssue::none:
            break;
    }
    return "is fine";
}

// New ships of star `from` go to star `to`; from -1 = all relocations at once, to -1 = end them.
CommandResult relocate(TurnState& ts, const TurnRules& rules, PlayerId player, const RelocateShips& o) {
    if (auto r = check_player(ts, player); !r.ok()) {
        return r;
    }
    if (o.from >= ts.num_stars || o.to >= ts.num_stars || o.from < -1 || o.to < -1) {
        return refuse(CommandRefusal::bad_star,
                      std::format("a relocation from star {} to star {} names a star that does not exist ({} stars)",
                                  o.from, o.to, ts.num_stars));
    }
    const int me = static_cast<int>(player);
    CommandResult out;
    if (o.from < 0) {
        // Every relocation at once: the original checks nothing here (0x785EC, 0x77BB1).
        if (o.to >= 0 && rules.small.fix_relocate_all) {
            const auto issue = relocation_goal_issue(ts, rules, player, -1, o.to, false);
            if (issue == RelocationIssue::unexplored || issue == RelocationIssue::black_hole) {
                return refuse(CommandRefusal::bad_star,
                              std::format("star {} {}: no relocation to it", o.to, relocation_text(issue)));
            }
        }
        int n = 0;
        for (int s = 0; s < ts.num_stars; ++s) {
            if (ts.stars.u16_of(s, kStRelocation, me) != 0xFFFF) {
                ts.stars.w16_of(s, kStRelocation, me, o.to);
                ++n;
            }
        }
        OPENMOO2_LOG_DEBUG("sim", "empire {}: {} relocations changed to star {}", player, n, o.to);
        out.message = std::format("{} relocation(s) {}", n,
                                  o.to < 0 ? std::string{"ended"} : std::format("now go to star {}", o.to));
        return out;
    }
    if (o.to >= 0 && o.to != o.from) {
        if (const auto issue = relocation_start_issue(ts, player, o.from, guard_at_own_star(ts, player, o.from));
            issue != RelocationIssue::none) {
            return refuse(CommandRefusal::bad_star,
                          std::format("star {} {}: no relocation from there", o.from, relocation_text(issue)));
        }
        // A guardian at the goal is a question of the screen, not a refusal.
        const auto issue = relocation_goal_issue(ts, rules, player, o.from, o.to, false);
        if (issue != RelocationIssue::none) {
            return refuse(
                issue == RelocationIssue::lane_blocked ? CommandRefusal::trip_refused : CommandRefusal::bad_star,
                std::format("star {} {}: no relocation to it", o.to, relocation_text(issue)));
        }
    }
    const int to = o.to == o.from ? -1 : o.to;  // the same star twice ends it
    ts.stars.w16_of(o.from, kStRelocation, me, to);
    OPENMOO2_LOG_DEBUG("sim", "empire {}: relocation of star {} set to star {}", player, o.from, to);
    out.message =
        std::format("star {}: new ships {}", o.from, to < 0 ? std::string{"stay"} : std::format("go to star {}", to));
    return out;
}

// The fleet that held its fire at the star attacks after all.
CommandResult engage(TurnState& ts, PlayerId player, const EngageStar& o) {
    if (auto r = check_player(ts, player); !r.ok()) {
        return r;
    }
    if (o.star >= ts.num_stars) {
        return refuse(CommandRefusal::bad_star, std::format("star {} does not exist ({} stars)", o.star, ts.num_stars));
    }
    bool warship = false;
    for (int s = 0; s < ts.num_ships && !warship; ++s) {
        warship = ts.ships.i8(s, mov::kShOwner) == static_cast<int>(player) &&
                  ts.ships.u8(s, mov::kShMode) <= kModeOrdered && ts.ships.u8(s, mov::kShKind) == kShipKindCombat &&
                  star_of_ship(ts, s) == o.star;
    }
    if (!warship || !star_bit(ts, o.star, mov::kStHold, static_cast<int>(player))) {
        return refuse(CommandRefusal::not_possible,
                      std::format("empire {} has {} at star {}: nothing to engage", player,
                                  warship ? "only warships that do not hold their fire" : "no warship", o.star));
    }
    ts.stars.remove_from_mask(o.star, mov::kStHold, layout_of(ts.players).bit(player));
    OPENMOO2_LOG_DEBUG("sim", "empire {} engages at star {}", player, o.star);
    CommandResult out;
    out.message = std::format("empire {} engages at star {}", player, o.star);
    return out;
}

// Transports in orbit become infantry of the colony while its barracks have room.
CommandResult unload(TurnState& ts, const TurnRules& rules, PlayerId player, const UnloadTransports& o) {
    if (auto r = check_ships(ts, player, o.ships); !r.ok()) {
        return r;
    }
    if (o.colony >= ts.num_colonies || ts.colonies.i8(o.colony, 0) != static_cast<int>(player)) {
        return refuse(CommandRefusal::unknown_colony,
                      std::format("colony {} is not one of empire {}", o.colony, player));
    }
    const int star = ts.planets.u8(ts.colonies.i16(o.colony, kCoPlanet), 2);
    for (const std::uint16_t ship : o.ships) {
        if (ts.ships.u8(ship, mov::kShKind) != kShipKindTransport || ts.ships.u8(ship, mov::kShMode) != kModeOrbit ||
            ts.ships.u16(ship, mov::kShTrip) != star) {
            return refuse(CommandRefusal::bad_ship,
                          std::format("ship {} (kind {}, mode {}) is no transport in orbit at star {}", ship,
                                      ts.ships.u8(ship, mov::kShKind), ts.ships.u8(ship, mov::kShMode), star));
        }
    }
    const int room = barracks_room(ts, rules, o.colony);
    int landed = 0;
    {
        MovementLoan loan(ts);
        MovementState& m = ts.movement_shell;
        Movement mv(m, rules.movement, rules.leaders);
        while (m.colonies.i16(o.colony, kCoInfantry) < room && landed < static_cast<int>(o.ships.size())) {
            mv.remove_ship(o.ships[static_cast<std::size_t>(landed)]);
            m.colonies.w16(o.colony, kCoInfantry, m.colonies.i16(o.colony, kCoInfantry) + kMarinesPerTransport);
            ++landed;
        }
    }
    {
        EconomyLoan loan(ts);
        Economy(ts.economy_shell, rules.economy).player_stats(static_cast<int>(player));
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {}: {} of {} transports unloaded at colony {}", player, landed, o.ships.size(),
                       o.colony);
    CommandResult out;
    out.message = std::format("{} of {} transport(s) unloaded at colony {} (infantry {} of {})", landed, o.ships.size(),
                              o.colony, ts.colonies.i16(o.colony, kCoInfantry), room);
    return out;
}

// Ships at a star with a portal go to the extra star behind the last one (number `num_stars`).
CommandResult portal_attack(TurnState& ts, const TurnRules& rules, PlayerId player, const PortalAttack& o) {
    if (auto r = check_ships(ts, player, o.ships); !r.ok()) {
        return r;
    }
    const int star = star_of_ship(ts, o.ships.front());
    if (ts.ships.u8(o.ships.front(), mov::kShMode) == 1 ||
        !star_bit(ts, star, mov::kStJumpMask, static_cast<int>(player))) {
        return refuse(CommandRefusal::not_possible,
                      std::format("ship {} is not at a star with a portal of empire {}", o.ships.front(), player));
    }
    const std::vector<int> ships(o.ships.begin(), o.ships.end());
    const MovementLoan loan(ts);
    Movement mv(ts.movement_shell, rules.movement, rules.leaders);
    const auto trip = mv.plan_trip(ships, ts.num_stars);
    if (!trip || (*trip)[mov::kTrOk] == 0) {
        return refuse(CommandRefusal::trip_refused, "the trip planner finds no trip to the extra star");
    }
    mv.set_destination(ships, ts.num_stars, *trip);
    cmd::clear_colonise_orders(ts.movement_shell, ships);
    OPENMOO2_LOG_DEBUG("sim", "empire {}: {} ships ordered through the portal of star {}, {} turns", player,
                       ships.size(), star, (*trip)[mov::kTrEta]);
    CommandResult out;
    out.message = std::format("{} ship(s) ordered through the portal of star {}, {} turn(s)", ships.size(), star,
                              (*trip)[mov::kTrEta]);
    out.production = (*trip)[mov::kTrEta];
    return out;
}

// The order text with its ship slots appended.
std::string with_ships(std::string head, const std::vector<std::uint16_t>& ships) {
    for (const std::uint16_t ship : ships) {
        head += std::format(" {}", ship);
    }
    return head;
}

// What forbids a relocation from or to the star (without the colony and lane checks).
RelocationIssue star_issue(const TurnState& ts, PlayerId player, int star, bool guard) {
    if (ts.stars.u8(star, mov::kStColor) == mov::kBlackHoleClass) {
        return RelocationIssue::black_hole;
    }
    if (!star_bit(ts, star, mov::kStVisited, static_cast<int>(player)) && !empire_sees_all(ts.players.record(player))) {
        return RelocationIssue::unexplored;
    }
    return guard ? RelocationIssue::monster : RelocationIssue::none;
}

}  // namespace

ScrapFacts scrap_facts(const TurnState& ts, PlayerId player, const std::vector<std::uint16_t>& ships) {
    ScrapFacts out;
    if (ships.empty()) {
        return out;
    }
    out.at_own_colony = star_bit(ts, star_of_ship(ts, ships.front()), mov::kStColonized, static_cast<int>(player));
    int value = 0;
    for (const std::uint16_t ship : ships) {
        value += scrap_value(ts, ship);
        if (ts.ships.i16(ship, mov::kShOfficer) >= 0) {
            out.officers_on.push_back(ship);
        }
    }
    // The original adds the low word, enough for its 500 ships in play; in a longer table the whole sum counts (#1382).
    out.value = ts.ships.count() > kShipSlotCount ? value : mov::s16(value);
    return out;
}

RelocationIssue relocation_start_issue(const TurnState& ts, PlayerId player, int from, bool guard) {
    const RelocationIssue issue = star_issue(ts, player, from, guard);
    if (issue == RelocationIssue::none && !star_bit(ts, from, mov::kStColonized, static_cast<int>(player))) {
        return RelocationIssue::no_colony;
    }
    return issue;
}

RelocationIssue relocation_goal_issue(const TurnState& ts, const TurnRules& rules, PlayerId player, int from, int to,
                                      bool guard) {
    const RelocationIssue issue = star_issue(ts, player, to, guard);
    if (issue != RelocationIssue::none && issue != RelocationIssue::monster) {
        return issue;
    }
    if (from >= 0 && mov::lane_blocked(ts.stars, ts.num_stars, from, to, rules.movement.black_hole_radius) != 0) {
        return RelocationIssue::lane_blocked;
    }
    return issue;
}

int relocation_of(const TurnState& ts, PlayerId player, int from) {
    return from >= 0 && from < ts.num_stars ? ts.stars.i16_of(from, kStRelocation, static_cast<int>(player)) : -1;
}

int barracks_room(const TurnState& ts, const TurnRules& rules, int colony) {
    const int size = ts.planets.u8(ts.colonies.i16(colony, kCoPlanet), kPlanetSize);
    const auto& base = rules.economy.ground_force_base;
    int v = size < static_cast<int>(base.size()) ? static_cast<int>(base[static_cast<std::size_t>(size)]) : 0;
    if (ts.players.u8(ts.colonies.i8(colony, 0), kMarinePick) == 0) {
        v /= 2;
    }
    return v == 0 ? 1 : v;
}

int send_new_ships(TurnState& ts, const TurnRules& rules, PlayerId player) {
    OPENMOO2_LOG_TRACE("sim", "empire {}: new ships are sent along their relocations", player);
    bool any = false;
    int sent = 0;
    {
        const MovementLoan loan(ts);
        MovementState& m = ts.movement_shell;
        Movement mv(m, rules.movement, rules.leaders);
        for (int s = m.num_ships - 1; s >= 0; --s) {
            if (m.ships.i8(s, mov::kShOwner) != static_cast<int>(player) || m.ships.u8(s, kShNew) == 0) {
                continue;
            }
            m.ships.w8(s, kShNew, 0);
            any = true;
            // Won or taken over in the turn it was built, it is no new ship of this empire and waits where it is.
            if (rules.small.fix_captured_not_relocated && m.ships.i8(s, kShBuilder) != static_cast<int>(player)) {
                OPENMOO2_LOG_DEBUG("sim", "empire {}: ship {} was built by empire {} and stays", player, s,
                                   m.ships.i8(s, kShBuilder));
                continue;
            }
            const int star = m.ships.i16(s, mov::kShTrip);
            if (m.ships.u8(s, mov::kShMode) != kModeOrbit || star < 0 || star >= m.num_stars) {
                continue;
            }
            const int to = m.stars.i16_of(star, kStRelocation, static_cast<int>(player));
            if (to < 0 || to >= m.num_stars) {
                continue;
            }
            const auto trip = mv.plan_trip({s}, to);
            if (trip && (*trip)[mov::kTrOk] != 0) {
                OPENMOO2_LOG_DEBUG("sim", "empire {}: new ship {} is relocated from star {} to star {}", player, s,
                                   star, to);
                mv.set_destination({s}, to, *trip);
                cmd::clear_colonise_orders(m, {s});
                ++sent;
            }
        }
    }
    if (any) {
        recalc_empire(ts, rules, static_cast<int>(player));
    }
    return sent;
}

namespace {

// Stores the trimmed name in the ship record (the name itself is not logged).
CommandResult rename_ship(TurnState& ts, PlayerId player, const RenameShip& o) {
    if (auto r = check_ships(ts, player, {o.ship}); !r.ok()) {
        return r;
    }
    const std::size_t first = o.name.find_first_not_of(' ');
    const std::size_t last = o.name.find_last_not_of(' ');
    const std::string name = first == std::string::npos ? std::string{} : o.name.substr(first, last - first + 1);
    if (name.empty() || name.size() > kShipNameMax) {
        return refuse(CommandRefusal::not_allowed,
                      std::format("a ship name has 1 to {} characters, not {}", kShipNameMax, name.size()));
    }
    // Code 21 ends a text on the screen, the others are not drawn. No field takes one, but an order may name it.
    const auto control = std::ranges::find_if(name, [](unsigned char c) { return c < 0x20 || c == 0x7F; });
    if (control != name.end()) {
        return refuse(CommandRefusal::bad_name,
                      std::format("the ship name holds the control character {} at place {}",
                                  static_cast<int>(static_cast<unsigned char>(*control)), control - name.begin() + 1));
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {}: ship {} renamed ({} characters)", player, o.ship, name.size());
    for (std::size_t k = 0; k <= kShipNameMax; ++k) {
        ts.ships.w8(o.ship, static_cast<int>(k), k < name.size() ? static_cast<unsigned char>(name[k]) : 0);
    }
    return {};
}

// "rename-ship player ship name".
Expected<Command, std::string> parse_rename(const std::vector<std::string_view>& words) {
    const auto number = [](std::string_view w, int high) -> std::optional<int> {
        int v = 0;
        const auto [end, ec] = std::from_chars(w.data(), w.data() + w.size(), v);
        return ec == std::errc{} && end == w.data() + w.size() && v >= 0 && v <= high ? std::optional{v} : std::nullopt;
    };
    const auto player = words.size() == 4 ? number(words[1], kMostEmpires - 1) : std::nullopt;
    const auto ship = words.size() == 4 ? number(words[2], kMostShipSlots - 1) : std::nullopt;
    auto name = words.size() == 4 ? name_from_text(words[3]) : std::nullopt;
    if (!player || !ship || !name) {
        return Unexpected<std::string>{std::format(
            "command \"rename-ship\" needs a player 0..{}, a ship 0..{} and a name (other characters than letters "
            "and digits as %XX)",
            kMostEmpires - 1, kMostShipSlots - 1)};
    }
    Command out;
    out.player = static_cast<PlayerId>(*player);
    out.order = RenameShip{.ship = static_cast<std::uint16_t>(*ship), .name = std::move(*name)};
    return out;
}

}  // namespace

// ---- the glue of commands.cpp ----

bool is_fleet_order(const Command& command) {
    return std::holds_alternative<ScrapShips>(command.order) || std::holds_alternative<RelocateShips>(command.order) ||
           std::holds_alternative<EngageStar>(command.order) ||
           std::holds_alternative<UnloadTransports>(command.order) ||
           std::holds_alternative<PortalAttack>(command.order) || std::holds_alternative<RenameShip>(command.order);
}

CommandResult apply_fleet_command(TurnState& ts, const TurnRules& rules, const Command& command) {
    if (const auto* scrap = std::get_if<ScrapShips>(&command.order)) {
        return scrap_ships(ts, rules, command.player, *scrap);
    }
    if (const auto* relocation = std::get_if<RelocateShips>(&command.order)) {
        return relocate(ts, rules, command.player, *relocation);
    }
    if (const auto* fight = std::get_if<EngageStar>(&command.order)) {
        return engage(ts, command.player, *fight);
    }
    if (const auto* landing = std::get_if<UnloadTransports>(&command.order)) {
        return unload(ts, rules, command.player, *landing);
    }
    if (const auto* attack = std::get_if<PortalAttack>(&command.order)) {
        return portal_attack(ts, rules, command.player, *attack);
    }
    if (const auto* naming = std::get_if<RenameShip>(&command.order)) {
        return rename_ship(ts, command.player, *naming);
    }
    return refuse(CommandRefusal::unsupported, "not a fleet order");
}

std::string fleet_order_text(const Command& command) {
    if (const auto* scrap = std::get_if<ScrapShips>(&command.order)) {
        return with_ships(std::format("scrap {}", command.player), scrap->ships);
    }
    if (const auto* relocation = std::get_if<RelocateShips>(&command.order)) {
        return std::format("relocate {} {} {}", command.player, relocation->from, relocation->to);
    }
    if (const auto* fight = std::get_if<EngageStar>(&command.order)) {
        return std::format("engage {} {}", command.player, fight->star);
    }
    if (const auto* landing = std::get_if<UnloadTransports>(&command.order)) {
        return with_ships(std::format("unload {} {}", command.player, landing->colony), landing->ships);
    }
    if (const auto* attack = std::get_if<PortalAttack>(&command.order)) {
        return with_ships(std::format("portal-attack {}", command.player), attack->ships);
    }
    if (const auto* naming = std::get_if<RenameShip>(&command.order)) {
        return std::format("rename-ship {} {} {}", command.player, naming->ship, name_to_text(naming->name));
    }
    return {};
}

std::optional<Expected<Command, std::string>> parse_fleet_order(const std::vector<std::string_view>& words) {
    if (!words.empty() && words[0] == "rename-ship") {
        return parse_rename(words);
    }
    // The other orders: the player, some numbers, then possibly a list of ships.
    struct Form {
        std::string_view name;
        std::size_t numbers;  // after the player
        bool ships;
    };
    static constexpr std::array<Form, 5> kForms{{{.name = "scrap", .numbers = 0, .ships = true},
                                                 {.name = "relocate", .numbers = 2, .ships = false},
                                                 {.name = "engage", .numbers = 1, .ships = false},
                                                 {.name = "unload", .numbers = 1, .ships = true},
                                                 {.name = "portal-attack", .numbers = 0, .ships = true}}};
    const auto form = std::ranges::find_if(kForms, [&](const Form& f) { return !words.empty() && f.name == words[0]; });
    if (form == kForms.end()) {
        return std::nullopt;
    }
    using Result = Expected<Command, std::string>;
    const std::size_t fixed = 2 + form->numbers;  // the name, the player and the numbers
    if (words.size() < fixed + (form->ships ? 1 : 0) || (!form->ships && words.size() != fixed)) {
        return Result{Unexpected<std::string>{std::format("command \"{}\" needs {}{} words after the name, found {}",
                                                          form->name, form->ships ? "at least " : "",
                                                          fixed - (form->ships ? 0 : 1), words.size() - 1)}};
    }
    std::vector<int> v;
    for (std::size_t k = 1; k < words.size(); ++k) {
        const std::string_view w = words[k];
        int value = 0;
        const auto [end, ec] = std::from_chars(w.data(), w.data() + w.size(), value);
        const int low = form->name == "relocate" && k > 1 ? -1 : 0;
        // The number behind the player is a colony for the transports, else a star.
        const int place = form->name == "unload" ? kMostColonySlots - 1 : 254;
        const int high = k == 1 ? kMostEmpires - 1 : (k < fixed ? place : kMostShipSlots - 1);
        if (ec != std::errc{} || end != w.data() + w.size() || value < low || value > high) {
            return Result{Unexpected<std::string>{
                std::format("{}: word {} \"{}\" is not a number in {}..{}", form->name, k, w, low, high)}};
        }
        v.push_back(value);
    }
    Command out;
    out.player = static_cast<PlayerId>(v[0]);
    std::vector<std::uint16_t> ships;
    for (std::size_t k = fixed - 1; k < v.size(); ++k) {
        ships.push_back(static_cast<std::uint16_t>(v[k]));
    }
    if (form->name == "scrap") {
        out.order = ScrapShips{.ships = std::move(ships)};
    } else if (form->name == "relocate") {
        out.order = RelocateShips{.from = static_cast<std::int16_t>(v[1]), .to = static_cast<std::int16_t>(v[2])};
    } else if (form->name == "engage") {
        out.order = EngageStar{.star = static_cast<std::uint8_t>(v[1])};
    } else if (form->name == "unload") {
        out.order = UnloadTransports{.colony = static_cast<std::uint16_t>(v[1]), .ships = std::move(ships)};
    } else {
        out.order = PortalAttack{.ships = std::move(ships)};
    }
    return Result{std::move(out)};
}

}  // namespace openmoo2::sim
