// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Sending colonists from colony to colony (colonist_transport.hpp): the checks, what each colonist meets on the way,
// the list of colonists under way and the preview on a copy of the state. An order goes through whole or not at all.
#include "openmoo2/sim/colonist_transport.hpp"

#include <algorithm>
#include <format>
#include <string_view>

#include "command_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/turn_small.hpp"
#include "pop_words.hpp"

namespace openmoo2::sim {
using namespace econ;
using namespace cmd;

namespace {

// Offsets in the player, star and event records, and the limits of the transports.
constexpr int kEliminated = 0x24;
constexpr int kStarX = 0x0F, kStarY = 0x11, kStarBlockade = 0x2A;
constexpr int kFreighters = 0x36, kTransportCount = 0x40, kTransportList = 0x42;
constexpr int kTransportSpeed = 0x5A0;  // parsecs per turn of the best drive
constexpr int kMaxTransports = 25;
constexpr int kFreightersPerColonist = 5;
constexpr int kMaxTurns = 15;                            // the turn count has four bits
constexpr int kClosedStarEvent = 25, kPlagueEvent = 16;  // event records
constexpr int kEventState = 1, kEventTarget = 3;

// A running event of this record aims at the star or colony.
bool event_at(const TurnState& ts, int event, int target) {
    const int state = ts.events.u8(event, kEventState);
    return (state == 2 || state == 4 || state == 6) && ts.events.i16(event, kEventTarget) == target;
}

// The colony's population limit for the race.
int race_limit(TurnState& ts, const TurnRules& rules, int colony, int race) {
    EconomyLoan loan(ts);
    return Economy(ts.economy_shell, rules.economy).colony_race_max_pop(colony, race);
}

// Whether one more colonist of `race` fits: the inhabitants and the colonists on their way there that need at least as
// good a planet count.
bool room_for_settler(TurnState& ts, const TurnRules& rules, PlayerId player, int colony, int race) {
    const int limit = race_limit(ts, rules, colony, race);
    int same = 0;
    int all = ts.colonies.u8(colony, cPops);  // of every race, with those on their way
    for (int k = ts.colonies.u8(colony, cPops) - 1; k >= 0; --k) {
        const int r = static_cast<int>(ts.colonies.u32(colony, cPopList + 4 * k) & 0xFU);
        same += race_limit(ts, rules, colony, r) <= limit ? 1 : 0;
    }
    for (int k = ts.players.i16(player, kTransportCount) - 1; k >= 0; --k) {
        const std::uint32_t w = ts.players.u32(player, kTransportList + 4 * k);
        if (ts.planets.i16(transport_planet(w, ts.planets.count()), 0) == colony) {
            ++all;
            same += race_limit(ts, rules, colony, static_cast<int>((w >> 16) & 0xFU)) <= limit ? 1 : 0;
        }
    }
    return same < limit && all < kPopPlaces;
}

// The colony's star, the blockade bit and the flight time between two stars.
int star_of(const TurnState& ts, int colony) {
    return ts.planets.u8(ts.colonies.i16(colony, cPlanet), 2);
}

bool blockaded(const TurnState& ts, int star, int empire) {
    return ts.stars.mask_has(star, kStarBlockade, empire);
}

std::uint8_t travel_turns(const TurnState& ts, PlayerId player, int from, int to) {
    if (from == to) {
        return 0;
    }
    const int d = Movement::parsecs_between(ts.stars.i16(from, kStarX), ts.stars.i16(from, kStarY),
                                            ts.stars.i16(to, kStarX), ts.stars.i16(to, kStarY));
    const int speed = std::max(2, static_cast<int>(ts.players.u8(player, kTransportSpeed)));
    return static_cast<std::uint8_t>(std::min(kMaxTurns, (d + speed - 1) / speed));
}

// What one colonist meets: the refusal reasons in the order the game reports them, then the warnings and the turns.
SettleStep check_step(TurnState& ts, const TurnRules& rules, PlayerId player, int from, int pop, int to) {
    SettleStep s;
    const int star = star_of(ts, from);
    const int target_star = star_of(ts, to);
    const std::uint32_t word = ts.colonies.u32(from, cPopList + 4 * pop);
    const auto stop = [&s](SettleRefusal why) {
        s.refusal = why;
        return s;
    };
    if (ts.colonies.i8(from, cOwner) != ts.colonies.i8(to, cOwner)) {
        return stop(SettleRefusal::other_owner);
    }
    if (blockaded(ts, star, player)) {
        return stop(SettleRefusal::source_blockaded);
    }
    if (event_at(ts, kClosedStarEvent, star)) {
        return stop(SettleRefusal::source_closed);
    }
    if (event_at(ts, kPlagueEvent, from)) {
        return stop(SettleRefusal::source_plague);
    }
    if (ts.colonies.u8(to, cInactive) != 0) {
        return stop(SettleRefusal::target_outpost);
    }
    if (ts.colonies.u8(from, cPops) == 1) {
        return stop(SettleRefusal::last_colonist);
    }
    if ((word & kPopConquered) != 0) {
        return stop(SettleRefusal::conquered);
    }
    if (star != target_star) {
        const int under_way = ts.players.i16(player, kTransportCount);
        if (ts.players.i16(player, kFreighters) < (under_way + 1) * kFreightersPerColonist) {
            return stop(SettleRefusal::no_freighters);
        }
        if (under_way == kMaxTransports) {
            return stop(SettleRefusal::too_many);
        }
    }
    s.no_room = !room_for_settler(ts, rules, player, to, static_cast<int>(word & 0xFU));
    s.target_blockaded = blockaded(ts, target_star, player);
    s.turns = travel_turns(ts, player, star, target_star);
    return s;
}

// The colonist leaves: to a colony of the same star at once, else into the empire's list of colonists under way. The
// last colonist of the list takes its place.
void settle(TurnState& ts, const TurnRules& rules, PlayerId player, int from, int pop, int to, std::uint8_t turns) {
    const std::uint32_t word = ts.colonies.u32(from, cPopList + 4 * pop);
    const std::uint32_t on_way = ((word & 0xFU) << 16) | (static_cast<std::uint32_t>(pop_job(word)) << 24);
    OPENMOO2_LOG_TRACE("sim", "colonist {} of colony {} leaves for colony {}, {} turns", pop, from, to, turns);
    if (star_of(ts, from) == star_of(ts, to)) {
        // Without room the colonist is lost (the question said so).
        (void)pop_joins_colony(ts, to, on_way, [&](int c, int race) { return race_limit(ts, rules, c, race); });
    } else {
        const int at = ts.players.i16(player, kTransportCount);
        const std::uint32_t planet = transport_planet_bits(ts.colonies.i16(to, cPlanet), ts.planets.count());
        ts.players.w32(
            player, kTransportList + 4 * at,
            on_way | (static_cast<std::uint32_t>(from) & 0xFFU) | planet | (static_cast<std::uint32_t>(turns) << 20));
        ts.players.w16(player, kTransportCount, at + 1);
    }
    const int left = ts.colonies.u8(from, cPops) - 1;
    ts.colonies.w8(from, cPops, left);
    ts.colonies.w32(from, cPopList + 4 * pop, ts.colonies.u32(from, cPopList + 4 * left));
}

// A refused order.
CommandResult refuse(CommandRefusal why, std::string message) {
    OPENMOO2_LOG_DEBUG("sim", "colonist order refused: {}", message);
    return {.refusal = why, .message = std::move(message)};
}

// The order itself: both colonies the empire's own, a colonist and job that exist.
CommandResult validate_send(const TurnState& ts, PlayerId player, const SendColonists& o) {
    if (static_cast<int>(player) >= ts.num_players || ts.players.u8(player, kEliminated) != 0) {
        return refuse(CommandRefusal::unknown_player,
                      std::format("empire {} is not in the game ({} empires)", player, ts.num_players));
    }
    for (const int c : {static_cast<int>(o.from), static_cast<int>(o.to)}) {
        if (c >= ts.num_colonies || ts.colonies.u8(c, cOwner) == 0xFF) {
            return refuse(CommandRefusal::unknown_colony,
                          std::format("colony slot {} holds no colony (high-water mark {})", c, ts.num_colonies));
        }
        if (ts.colonies.i8(c, cOwner) != static_cast<int>(player)) {
            return refuse(CommandRefusal::not_owner, std::format("colony {} belongs to empire {}, not to empire {}", c,
                                                                 ts.colonies.i8(c, cOwner), player));
        }
    }
    if (o.from == o.to) {
        return refuse(CommandRefusal::bad_pop, std::format("colony {}: the colonists are already there", o.from));
    }
    if (o.job < kKeepJob || o.job > 2) {
        return refuse(CommandRefusal::bad_pop, std::format("job {} is not -1 (keep), 0 (farmers), 1 (workers) or 2 "
                                                           "(scientists)",
                                                           o.job));
    }
    const int count = ts.colonies.u8(o.from, cPops);
    if (o.pop >= count) {
        return refuse(CommandRefusal::bad_pop,
                      std::format("colony {}: colonist {} does not exist ({} colonists)", o.from, o.pop, count));
    }
    const std::uint32_t picked = ts.colonies.u32(o.from, cPopList + 4 * o.pop);
    if (EmpireLayout::kind_of(picked) == layout_of(ts.players).native()) {
        return refuse(CommandRefusal::pop_locked,
                      std::format("colony {}: colonist {} is of a kind that cannot be moved", o.from, o.pop));
    }
    return {};
}

// The first picked-up colonist (working flag clear), -1 none.
int first_idle(const TurnState& ts, int c) {
    for (int k = 0; k < ts.colonies.u8(c, cPops); ++k) {
        if ((ts.colonies.u32(c, cPopList + 4 * k) & kPopEmployed) == 0) {
            return k;
        }
    }
    return -1;
}

// Takes the colonist and all identical ones behind it off work.
void pick_up(TurnState& ts, int c, int pop) {
    const std::uint32_t picked = ts.colonies.u32(c, cPopList + 4 * pop);
    for (int k = pop; k < ts.colonies.u8(c, cPops); ++k) {
        const std::uint32_t w = ts.colonies.u32(c, cPopList + 4 * k);
        if (pops_identical(picked, w)) {
            ts.colonies.w32(c, cPopList + 4 * k, w & ~kPopEmployed);
        }
    }
}

// The new-job check of the colony the colonist leaves (docs/re/colony-jobs.md): the job is changed before it goes. With
// fix.colony.settler_job_check that of colony `at`, with `coming` colonists of this order on their way; it asks for a
// field for those who farm already, too, when they are put onto the farmers there (the original asks nothing then).
CommandResult change_job(TurnState& ts, int c, int pop, int job, bool& changed, int at, int coming) {
    constexpr int kFarmers = 0;
    const std::uint32_t w = ts.colonies.u32(c, cPopList + 4 * pop);
    const bool same = pop_job(w) == job;
    if (job == kKeepJob || (same && (at < 0 || job != kFarmers))) {
        return {};
    }
    if (CommandResult r = check_new_job(layout_of(ts.players), ts.colonies, c, pop, job, at, coming); !r.ok() || same) {
        return r;
    }
    ts.colonies.w32(c, cPopList + 4 * pop, (w & ~(3U << 7)) | (static_cast<std::uint32_t>(job) << 7));
    changed = true;
    return {};
}

// Sends up to `limit` colonists (0 = all) and notes what each one meets; stops at the first refused one.
void run(TurnState& ts, const TurnRules& rules, PlayerId player, const SendColonists& o, int limit, SettlePlan& plan) {
    const int from = o.from;
    pick_up(ts, from, o.pop);
    for (int k = 0; k < ts.colonies.u8(from, cPops); ++k) {
        plan.waiting = static_cast<std::uint8_t>(
            plan.waiting + ((ts.colonies.u32(from, cPopList + 4 * k) & kPopEmployed) == 0 ? 1 : 0));
    }
    plan.first = ts.colonies.u32(from, cPopList + 4 * first_idle(ts, from));
    while (limit == 0 || static_cast<int>(plan.steps.size()) < limit) {
        const int pop = first_idle(ts, from);
        if (pop < 0) {
            break;
        }
        const SettleStep step = check_step(ts, rules, player, from, pop, o.to);
        if (step.refusal == SettleRefusal::none) {
            const bool there = rules.small.fix_settler_job_check;
            const bool travel = star_of(ts, from) != star_of(ts, o.to);  // else those before are in the colony already
            plan.pick_up = change_job(ts, from, pop, o.job, plan.job_changes, there ? static_cast<int>(o.to) : -1,
                                      there && travel ? static_cast<int>(plan.steps.size()) : 0);
            if (!plan.pick_up.ok()) {
                plan.steps.clear();
                return;
            }
        }
        plan.steps.push_back(step);
        if (step.refusal != SettleRefusal::none) {
            return;
        }
        settle(ts, rules, player, from, pop, o.to, step.turns);
    }
}

// The refusal's words in the order's message.
std::string_view reason(SettleRefusal r) {
    switch (r) {
        case SettleRefusal::other_owner:
            return "the colony belongs to another empire";
        case SettleRefusal::source_blockaded:
            return "the colony they leave is blockaded";
        case SettleRefusal::source_closed:
            return "the star they leave is closed by an event";
        case SettleRefusal::source_plague:
            return "a plague rages in the colony they leave";
        case SettleRefusal::target_outpost:
            return "the target is an outpost";
        case SettleRefusal::last_colonist:
            return "the last colonist stays";
        case SettleRefusal::conquered:
            return "conquered colonists cannot be resettled";
        case SettleRefusal::no_freighters:
            return "too few freighters";
        case SettleRefusal::too_many:
            return "25 colonists are under way already";
        case SettleRefusal::none:
            break;
    }
    return "nothing";
}

}  // namespace

// The preview: the whole order on a copy.
SettlePlan plan_send_colonists(const TurnState& state, const TurnRules& rules, PlayerId player,
                               const SendColonists& order) {
    SettlePlan plan;
    plan.pick_up = validate_send(state, player, order);
    if (plan.pick_up.ok()) {
        TurnState copy = state;
        run(copy, rules, player, order, 0, plan);
    }
    return plan;
}

// Recomputes one own colony.
CommandResult calculate_colony(TurnState& state, const TurnRules& rules, PlayerId player, std::uint16_t colony) {
    const int c = colony;
    if (static_cast<int>(player) >= state.num_players || c >= state.num_colonies ||
        state.colonies.i8(c, cOwner) != static_cast<int>(player)) {
        return refuse(CommandRefusal::not_owner, std::format("colony {} is not one of empire {}", c, player));
    }
    OPENMOO2_LOG_TRACE("sim", "empire {}: colony {} is calculated again", player, c);
    EconomyLoan loan(state);
    Ai(state.economy_shell, rules.economy, rules.ai).colony_calculation(c);
    return {};
}

// Colonists in hand: they stop working until they are put down.
CommandResult lift_colonists(TurnState& state, const TurnRules& rules, PlayerId player, std::uint16_t colony,
                             std::uint8_t pop) {
    const int c = colony;
    if (static_cast<int>(player) >= state.num_players || c >= state.num_colonies ||
        state.colonies.i8(c, cOwner) != static_cast<int>(player)) {
        return refuse(CommandRefusal::not_owner, std::format("colony {} is not one of empire {}", c, player));
    }
    if (pop >= state.colonies.u8(c, cPops)) {
        return refuse(CommandRefusal::bad_pop, std::format("colony {}: colonist {} does not exist ({} colonists)", c,
                                                           pop, state.colonies.u8(c, cPops)));
    }
    if (EmpireLayout::kind_of(state.colonies.u32(c, cPopList + 4 * pop)) == layout_of(state.players).native()) {
        return refuse(CommandRefusal::pop_locked,
                      std::format("colony {}: colonist {} is of a kind that cannot be moved", c, pop));
    }
    pick_up(state, c, pop);
    OPENMOO2_LOG_DEBUG("sim", "empire {}: colonist {} of colony {} and its like are picked up", player, pop, c);
    EconomyLoan loan(state);
    Ai(state.economy_shell, rules.economy, rules.ai).colony_calculation(c);
    return {};
}

CommandResult send_colonists(TurnState& state, const TurnRules& rules, PlayerId player, const SendColonists& order) {
    if (CommandResult r = validate_send(state, player, order); !r.ok()) {
        return r;
    }
    if (order.count == 0) {
        return refuse(CommandRefusal::bad_pop, "no colonists to send (count 0)");
    }
    // All or nothing: the order is tried on a copy first.
    SettlePlan plan;
    {
        TurnState copy = state;
        run(copy, rules, player, order, order.count, plan);
    }
    if (!plan.pick_up.ok()) {
        return plan.pick_up;
    }
    if (!plan.steps.empty() && plan.steps.back().refusal != SettleRefusal::none) {
        return refuse(CommandRefusal::cannot_settle,
                      std::format("colony {}: colonist {} of {} cannot go to colony {}: {}", order.from,
                                  plan.steps.size(), order.count, order.to, reason(plan.steps.back().refusal)));
    }
    if (plan.steps.size() < order.count) {
        return refuse(CommandRefusal::bad_pop, std::format("colony {}: only {} colonists can be picked up, {} ordered",
                                                           order.from, plan.steps.size(), order.count));
    }
    SettlePlan done;
    run(state, rules, player, order, order.count, done);
    // Who was picked up but did not go works again.
    for (int k = 0; k < state.colonies.u8(order.from, cPops); ++k) {
        state.colonies.w32(order.from, cPopList + 4 * k,
                           state.colonies.u32(order.from, cPopList + 4 * k) | kPopEmployed);
    }
    {
        EconomyLoan loan(state);
        Ai ai(state.economy_shell, rules.economy, rules.ai);
        ai.colony_calculation(order.from);
        ai.colony_calculation(order.to);
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {}: {} colonists sent from colony {} to colony {}, {} turns", player, order.count,
                       order.from, order.to, done.steps.back().turns);
    return {.refusal = CommandRefusal::none,
            .message = std::format("colony {}: {} colonist(s) sent to colony {}, {} turn(s)", order.from, order.count,
                                   order.to, done.steps.back().turns),
            .production = done.steps.back().turns};
}

}  // namespace openmoo2::sim
