// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows after a turn that depend on the game's state (docs/re/turn-reports.md section 1, issue #257): which one
// comes next and what reading it changes.
#include "openmoo2/sim/turn_windows.hpp"

#include <format>
#include <utility>

#include "command_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/research_view.hpp"
#include "pop_words.hpp"
#include "turn_leaders.hpp"

namespace openmoo2::sim {
namespace {

// Offsets in the player, star, leader and colony records.
constexpr int kEliminated = 0x24;
constexpr int kBreakthrough = 0x30;
constexpr int kFieldTarget = 0x321, kAppTarget = 0x322, kFreeResearch = 0x8B5;
constexpr int kAppState = 0x117;
constexpr int kAppKnown = 3;
constexpr int kMessage = 0x657;  // + viewer, in the record of the empire that talks
constexpr int kSeesAll = 0x8BA;
constexpr int kIgnored = 0xE60;
constexpr int kStarSpecial = 0x28;
constexpr int kStarArrived = 0x34;
constexpr int kFoundLeader = 8;
constexpr int kLeaderStatus = 0x39, kLeaderPlace = 0x35, kMarooned = 5;
constexpr int kLeaderLevel = 0x38, kLeaderEmployer = 0x3A, kOnDuty = 0, kTravels = 1;
constexpr int kColonyOutpost = 6, kColonyPops = 0x0A, kColonyPopList = 0x0C, kColonyIntegration = 0x12F;
constexpr int kNobodyAsked = 4;
constexpr int kColonyQueue = 0x115;

// A refused order.
CommandResult refuse(CommandRefusal why, std::string message) {
    OPENMOO2_LOG_DEBUG("sim", "reading a report refused: {}", message);
    return {.refusal = why, .message = std::move(message)};
}

bool plays(const TurnState& ts, int player) {
    return player < ts.num_players && ts.players.u8(player, kEliminated) == 0;
}

// A find the empire has not read yet (star special: a mark per kind of find and empire), and a fleet's arrival mark.
bool marked_for(const TurnState& ts, int star, int player) {
    const int special = ts.stars.i8(star, kStarSpecial);
    return EmpireLayout::is_find(special) && layout_of(ts.players).finder(special) == player;
}

bool arrived(const TurnState& ts, int star, int player) {
    return (ts.stars.mask(star, kStarArrived) & layout_of(ts.players).bit(player)) != 0;
}

// The picture of the find (0xFD875).
std::uint8_t found_special(const EmpireLayout& lay, int special, int player) {
    if (!EmpireLayout::is_find(special)) {
        const bool shown = (special >= 4 && special <= 6) || special == 10 || special == 11;
        return static_cast<std::uint8_t>(shown ? special : 0);
    }
    constexpr std::array<std::uint8_t, 4> kSpecials{2, 3, 7, 8};  // by kind of find; the fifth is told to everybody
    const auto kind = static_cast<std::size_t>(lay.find_kind(special));
    if (kind >= kSpecials.size()) {
        return 10;
    }
    return lay.finder(special) != player ? std::uint8_t{0} : kSpecials[kind];
}

// The report of one star: its find and, when that is a leader, who waits there.
ArrivalReport report_of(const TurnState& ts, int star, int player) {
    ArrivalReport out{.star = static_cast<std::uint8_t>(star),
                      .special = found_special(layout_of(ts.players), ts.stars.i8(star, kStarSpecial), player)};
    for (int l = 0; l < ts.leaders.count() && out.special == kFoundLeader && out.leader < 0; ++l) {
        if (ts.leaders.u8(l, kLeaderStatus) == kMarooned && ts.leaders.i16(l, kLeaderPlace) == star) {
            out.leader = static_cast<std::int16_t>(l);
        }
    }
    return out;
}

// Clears the marks of one star's report.
void read_arrival(TurnState& ts, int star, int player) {
    if (marked_for(ts, star, player)) {
        ts.stars.w8(star, kStarSpecial, 0);
    }
    ts.stars.remove_from_mask(star, kStarArrived, layout_of(ts.players).bit(player));
}

// An empire that sees the whole galaxy gets no report: the original only drops the marks.
void drop_silent_arrivals(TurnState& ts, int player) {
    for (int s = 0; s < ts.num_stars && ts.players.u8(player, kSeesAll) != 0; ++s) {
        if (!marked_for(ts, s, player)) {
            read_arrival(ts, s, player);
        }
    }
}

}  // namespace

// Message numbers that ask for an answer. The next_... queries give the next window of each kind, or nothing.
bool is_proposal_message(int m) noexcept {
    return (m >= 0x1C && m <= 0x24) || (m >= 0x53 && m <= 0x56) || (m >= 0x61 && m <= 0x6A) || m == 0x7D;
}

std::optional<Breakthrough> next_breakthrough(const TurnState& ts, const ResearchRules& rules, PlayerId player) {
    if (!plays(ts, player) || ts.players.u8(player, kBreakthrough) == 0) {
        return std::nullopt;
    }
    Breakthrough out{.field = static_cast<std::uint8_t>(ts.players.u8(player, kFieldTarget))};
    // opt.research.repeat_each_tech (#1692): such a breakthrough leaves no target, only the number of what was gained.
    if (const int app = ts.players.u8(player, kAppTarget);
        rules.repeat_each_tech && out.field == 0 && ts.players.u8(player, kFreeResearch) == 0 && app > 0 &&
        app < kResearchApps && ts.players.u8(player, kAppState + app) == kAppKnown) {
        const int field = rules.app_field[static_cast<std::size_t>(app)];
        if (field > 0 && field < kUnreachableField && !is_special_research_field(field)) {
            return Breakthrough{.field = static_cast<std::uint8_t>(field),
                                .apps = {static_cast<std::uint16_t>(app)},
                                .one_by_one = true};
        }
    }
    if (out.field != 0 && out.field < rules.field_apps.size()) {
        for (const std::int32_t app : rules.field_apps[out.field]) {
            if (app > 0 && ts.players.u8(player, kAppState + app) == kAppKnown) {
                out.apps.push_back(static_cast<std::uint16_t>(app));
            }
        }
    }
    return out;
}

std::optional<ArrivalReport> next_arrival_report(const TurnState& ts, PlayerId player, bool leaders_only) {
    if (!plays(ts, player)) {
        return std::nullopt;
    }
    const bool sees_all = ts.players.u8(player, kSeesAll) != 0;
    for (int s = ts.num_stars - 1; s >= 0; --s) {
        if (marked_for(ts, s, player) || (!sees_all && arrived(ts, s, player))) {
            const ArrivalReport report = report_of(ts, s, player);
            if (!leaders_only || report.leader >= 0) {
                return report;
            }
        }
    }
    return std::nullopt;
}

std::optional<ArrivalReport> arrival_at(const TurnState& ts, PlayerId player, int star) {
    if (!plays(ts, player) || star < 0 || star >= ts.num_stars || !arrived(ts, star, player)) {
        return std::nullopt;
    }
    return report_of(ts, star, player);
}

std::optional<EmpireMessage> next_empire_message(const TurnState& ts, PlayerId player) {
    if (!plays(ts, player)) {
        return std::nullopt;
    }
    for (int e = 0; e < ts.num_players; ++e) {
        const int message = ts.players.u8_of(e, kMessage, player);
        if (e == static_cast<int>(player) || message == 0 || ts.players.mask_has(player, kIgnored, e) ||
            ts.players.u8(e, kEliminated) != 0) {
            continue;
        }
        return EmpireMessage{.empire = static_cast<std::uint8_t>(e), .message = static_cast<std::uint8_t>(message)};
    }
    return std::nullopt;
}

// The draws of the talk scene (tune and wording), so the generator advances as in the original.
MessageDraws draw_message_scene(Rng& rng, std::uint8_t wordings) noexcept {
    MessageDraws out;
    if (wordings != 0) {
        out.tune = static_cast<std::uint8_t>(rng.rnd0(3));
        (void)rng.rnd(wordings);
        out.wording = static_cast<std::uint8_t>(rng.rnd0(wordings));
    }
    return out;
}

std::optional<std::uint8_t> next_leader_level(const TurnState& ts, PlayerId player) {
    for (int l = 0; l < ts.leaders.count() && plays(ts, player); ++l) {
        const int status = ts.leaders.u8(l, kLeaderStatus);
        const bool here = status == kOnDuty || (status == kTravels && ts.leaders.i16(l, kLeaderPlace) != -1);
        if (here && ts.leaders.u8(l, kLeaderEmployer) == player && ts.leaders.u8(l, kLeaderLevel) != 0) {
            return static_cast<std::uint8_t>(l);
        }
    }
    return std::nullopt;
}

std::optional<SpyDeed> next_spy_deed(const TurnState& ts, PlayerId player) {
    for (std::size_t k = 0; k < ts.spy_reports.size() && plays(ts, player); ++k) {
        const auto& r = ts.spy_reports[k];
        if ((r[1] | (r[2] << 8)) != static_cast<int>(player)) {
            continue;
        }
        SpyDeed out{.record = static_cast<std::uint8_t>(k), .own = r[0] == 1, .sabotage = r[3] != 0};
        out.other = out.own ? r[5] : r[4];
        out.framed = static_cast<std::int8_t>(out.own ? r[4] : 0xFF);
        if (out.sabotage) {
            // The part above a byte: only a game with more planet slots than the original writes it (with_espionage).
            const int high = ts.planets.count() > kPlanetSlotCount ? r[kSpyPlanetHigh] : 0;
            out.planet = static_cast<std::uint16_t>(r[6] | (high << 8));
            out.building = r[7];
        } else {
            out.tech = static_cast<std::uint16_t>(r[6] | (r[7] << 8));
        }
        return out;
    }
    return std::nullopt;
}

std::optional<std::uint16_t> next_conquered_colony(const TurnState& ts, PlayerId player) {
    for (int c = ts.num_colonies - 1; c >= 0 && plays(ts, player); --c) {
        if (ts.colonies.i8(c, 0) != static_cast<int>(player) || ts.colonies.u8(c, kColonyIntegration) != kNobodyAsked) {
            continue;
        }
        for (int k = 0; k < ts.colonies.u8(c, kColonyPops); ++k) {
            if ((ts.colonies.u32(c, kColonyPopList + 4 * k) & cmd::kPopConquered) != 0) {
                return static_cast<std::uint16_t>(c);
            }
        }
    }
    return std::nullopt;
}

std::optional<std::uint16_t> next_idle_colony(const TurnState& ts, PlayerId player) {
    if (!plays(ts, player)) {
        return std::nullopt;
    }
    for (int c = ts.num_colonies - 1; c >= 0; --c) {
        if (ts.colonies.i8(c, 0) == static_cast<int>(player) && ts.colonies.u8(c, kColonyOutpost) == 0 &&
            ts.colonies.i16(c, kColonyQueue) == kQueueEmpty) {
            return static_cast<std::uint16_t>(c);
        }
    }
    return std::nullopt;
}

// Whether any window still waits.
bool turn_window_waits(const TurnState& ts, PlayerId player) {
    return (plays(ts, player) && ts.players.u8(player, kBreakthrough) != 0) ||
           next_arrival_report(ts, player).has_value() || next_leader_level(ts, player).has_value() ||
           next_spy_deed(ts, player).has_value() || next_empire_message(ts, player).has_value() ||
           next_idle_colony(ts, player).has_value() || next_conquered_colony(ts, player).has_value();
}

// The order of closing a window: what it changes depends on the kind.
CommandResult apply_read_report(TurnState& ts, const TurnRules& rules, PlayerId player, const ReadReport& o) {
    if (!plays(ts, player)) {
        return refuse(CommandRefusal::unknown_player,
                      std::format("empire {} is not in the game ({} empires)", player, ts.num_players));
    }
    std::string done;
    switch (o.kind) {
        case ReadReport::Kind::breakthrough:
            ts.players.w8(player, kBreakthrough, 0);
            done = "the breakthrough is read";
            break;
        case ReadReport::Kind::arrival:
            if (o.number >= ts.num_stars || (!arrived(ts, o.number, player) && !marked_for(ts, o.number, player))) {
                return refuse(CommandRefusal::bad_star,
                              std::format("star {} has no arrival report for empire {}", o.number, player));
            }
            if (marked_for(ts, o.number, player) &&
                found_special(layout_of(ts.players), ts.stars.i8(o.number, kStarSpecial), player) == kFoundLeader) {
                const std::string error = run_leader_routine(
                    ts, rules, [&](Leaders& leaders) { (void)leaders.rescue_marooned(o.number, player); });
                if (!error.empty()) {
                    return refuse(CommandRefusal::not_possible, error);
                }
            }
            read_arrival(ts, o.number, player);
            done = std::format("the report of star {} is read", o.number);
            break;
        case ReadReport::Kind::message: {
            const int empire = o.number;
            const bool waits = empire < ts.num_players && ts.players.u8_of(empire, kMessage, player) != 0;
            if (waits) {
                settle_requests(ts, rules);  // a game saved before can hold one that is out of date (#2040)
            }
            const int message = waits ? ts.players.u8_of(empire, kMessage, player) : 0;
            if (waits && message == 0) {
                done = std::format("the message of empire {} is out of date", empire);
                break;
            }
            if (message == 0 || empire == static_cast<int>(player) || is_proposal_message(message)) {
                return refuse(
                    CommandRefusal::not_possible,
                    std::format("empire {} has no statement for empire {} (message {})", empire, player, message));
            }
            (void)draw_message_scene(ts.rng, o.wordings);
            hear_empire_message(ts, rules, player, empire, message);
            ts.players.w8_of(empire, kMessage, player, 0);
            done = std::format("message {} of empire {} is heard", message, empire);
            break;
        }
        case ReadReport::Kind::leader:
            if (o.number >= ts.leaders.count() || ts.leaders.u8(o.number, kLeaderEmployer) != player ||
                ts.leaders.u8(o.number, kLeaderLevel) == 0) {
                return refuse(CommandRefusal::not_possible,
                              std::format("leader {} of empire {} has no new level", o.number, player));
            }
            ts.leaders.w8(o.number, kLeaderLevel, 0);
            done = std::format("the new level of leader {} is read", o.number);
            break;
        case ReadReport::Kind::spies:
            if (o.number >= ts.spy_reports.size() ||
                (ts.spy_reports[o.number][1] | (ts.spy_reports[o.number][2] << 8)) != static_cast<int>(player)) {
                return refuse(CommandRefusal::not_possible,
                              std::format("record {} of the spies is not for empire {} ({} records)", o.number, player,
                                          ts.spy_reports.size()));
            }
            ts.spy_reports[o.number][1] = ts.spy_reports[o.number][2] = 0xFF;
            done = std::format("record {} of the spies is read", o.number);
            break;
        case ReadReport::Kind::no_room:
            if (CommandResult r = settlers_wait(ts, rules, player, o.number); r.ok()) {
                done = r.message;
            } else {
                return r;
            }
            break;
        case ReadReport::Kind::all:
            drop_silent_arrivals(ts, player);
            done = "the reports of the turn are read";
            break;
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {}: {}", player, done);
    finish_turn_reports(ts, rules);
    return {.message = std::format("empire {}: {}", player, done)};
}

// Closes every window the way a player pressing escape would (for turns run without a screen).
void read_turn_windows(TurnState& ts, const TurnRules& rules, PlayerId player) {
    OPENMOO2_LOG_TRACE("sim", "empire {}: all turn windows are closed", player);
    const auto read = [&](ReadReport::Kind kind, int number) {
        return apply_read_report(ts, rules, player, {.kind = kind, .number = static_cast<std::uint8_t>(number)}).ok();
    };
    (void)read(ReadReport::Kind::breakthrough, 0);
    while (const auto star = next_arrival_report(ts, player)) {
        if (!read(ReadReport::Kind::arrival, star->star)) {
            break;
        }
    }
    while (const auto leader = next_leader_level(ts, player)) {
        if (!read(ReadReport::Kind::leader, *leader)) {
            break;
        }
    }
    while (const auto deed = next_spy_deed(ts, player)) {
        if (!read(ReadReport::Kind::spies, deed->record)) {
            break;
        }
    }
    while (const auto message = next_empire_message(ts, player)) {
        // A request is refused, as by the escape key.
        if (is_proposal_message(message->message)
                ? !apply_empire_answer(ts, rules, player, {.empire = message->empire}).ok()
                : !read(ReadReport::Kind::message, message->empire)) {
            break;
        }
    }
    while (const auto colony = next_idle_colony(ts, player)) {
        SetBuildQueue trade{.colony = *colony};
        trade.items[0] = kQueueTradeGoods;
        trade.autobuild = ts.colonies.u8(*colony, 0x129) != 0;
        if (!apply_command(ts, rules, {.player = player, .order = trade}).ok()) {
            break;
        }
    }
    while (const auto colony = next_conquered_colony(ts, player)) {  // the people become citizens
        if (!apply_command(ts, rules, {.player = player, .order = TreatConquered{.colony = *colony}}).ok()) {
            break;
        }
    }
    (void)read(ReadReport::Kind::all, 0);
}

}  // namespace openmoo2::sim
