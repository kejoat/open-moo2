// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/leader_orders.hpp"

#include <format>
#include <functional>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "turn_leaders.hpp"

namespace openmoo2::sim {
namespace {

constexpr int kKind = 0x23, kPlace = 0x35, kTimer = 0x37, kStatus = 0x39, kEmployer = 0x3A;  // leader record
constexpr int kTreasury = 0x32, kCapitalPlanet = 0x29, kPendingOffer = 0x5A1, kOut = 0x24;   // player record
constexpr int kShipKind = 0x11, kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65, kShipX = 0x67, kShipY = 0x69,
              kShipLeader = 0x74, kShipModeFree = 5;
constexpr int kStarX = 0x0F, kStarY = 0x11, kStarColonies = 0x38, kStarLeader = 0x42;
constexpr int kPlanetStar = 2;
constexpr int kColonyOwner = 0, kColonyCapitol = 0x13F;
constexpr int kGifts = 0x2E, kGiftCount = 3;                       // leader record: technologies
constexpr int kGovernment = 0x89F, kAppState = 0x117, kKnown = 3;  // player record
constexpr int kIdle = 0, kAtWork = 1, kPooled = 2, kOffered = 4;
constexpr int kTravelTurns = 5;

// A refused order.
LeaderOrderResult refuse(LeaderRefusal why, std::string message, std::int32_t bc = 0) {
    OPENMOO2_LOG_DEBUG("sim", "leader order refused: {}", message);
    return {.refusal = why, .message = std::move(message), .bc = bc};
}

// What the popup of an offer draws when it opens (0xC5FB0), after a turn and on the leaders screen: it stands for the
// colony with the capitol; an empire without one gets a colony by lot, one draw for each it owns. After a turn the
// zoomed map shows which one: `star_of_leader_offer` makes the same draws on a copy (#2277), keep the two alike.
void draw_offer_colony(TurnState& ts, int player) {
    std::uint32_t own = 0;
    for (int c = 0; c < ts.num_colonies; ++c) {
        if (ts.colonies.u8(c, kColonyOwner) != player) {
            continue;
        }
        if (ts.colonies.u8(c, kColonyCapitol) != 0) {
            return;
        }
        ++own;
    }
    for (std::uint32_t n = 1; n <= own; ++n) {
        (void)ts.rng.rnd(n);
    }
}

// The capital's star (the leaders' pool is there), and the star at a map position.
int capital_star(const TurnState& ts, int player) {
    const int planet = ts.players.i16(player, kCapitalPlanet);
    return planet >= 0 && planet < ts.num_planets ? ts.planets.u8(planet, kPlanetStar) : -1;
}

int star_at(const TurnState& ts, int x, int y) {
    for (int s = 0; s < ts.num_stars; ++s) {
        if (ts.stars.i16(s, kStarX) == x && ts.stars.i16(s, kStarY) == y) {
            return s;
        }
    }
    return -1;
}

bool same_spot(const TurnState& ts, int ship_a, int ship_b) {
    return ts.ships.i16(ship_a, kShipX) == ts.ships.i16(ship_b, kShipX) &&
           ts.ships.i16(ship_a, kShipY) == ts.ships.i16(ship_b, kShipY);
}

LeaderOrderResult check_player(const TurnState& ts, int player) {
    if (player >= ts.num_players || ts.players.u8(player, kOut) != 0) {
        return refuse(LeaderRefusal::not_possible,
                      std::format("empire {} is not in the game ({} empires)", player, ts.num_players));
    }
    return {};
}

// May this leader take that post: a ship officer a combat ship, a colony leader a star with an own colony.
LeaderOrderResult check_target(const TurnState& ts, int player, int lid, int target) {
    if (ts.leaders.u8(lid, kKind) == 0) {
        if (target >= ts.num_ships || ts.ships.i8(target, kShipOwner) != player ||
            ts.ships.u8(target, kShipMode) >= kShipModeFree) {
            return refuse(LeaderRefusal::bad_ship,
                          std::format("ship {} is not a ship in service of empire {}", target, player));
        }
        if (ts.ships.u8(target, kShipKind) != 0) {
            return refuse(LeaderRefusal::bad_ship, std::format("ship {} is of kind {}, only combat ships take officers",
                                                               target, ts.ships.u8(target, kShipKind)));
        }
        return {};
    }
    if (target >= ts.num_stars || !ts.stars.mask_has(target, kStarColonies, player)) {
        return refuse(LeaderRefusal::bad_star, std::format("empire {} has no colony at star {}", player, target));
    }
    if (ts.leaders.u8(lid, kStatus) == kAtWork && ts.leaders.i16(lid, kPlace) == target) {
        return refuse(LeaderRefusal::not_possible, std::format("leader {} already serves at star {}", lid, target));
    }
    return {};
}

// Takes the leader off its post without asking who holds it, as 0x943A0 and 0x98771 do.
void clear_post(TurnState& ts, int player, int lid) {
    const int place = ts.leaders.i16(lid, kPlace);
    if (place < 0) {
        return;
    }
    if (ts.leaders.u8(lid, kKind) == 0) {
        if (place < ts.num_ships) {
            ts.ships.w16(place, kShipLeader, 0xFFFF);
        }
    } else if (place < ts.num_stars) {
        ts.stars.w8_of(place, kStarLeader, player, 0xFF);
    }
}

int treasury(const TurnState& ts, int player) {
    return static_cast<std::int32_t>(ts.players.u32(player, kTreasury));
}

void pay(TurnState& ts, int player, int bc) {
    ts.players.w32(player, kTreasury, static_cast<std::int64_t>(treasury(ts, player)) - bc);
}

}  // namespace

// Where every leader was when the screen opened; travel times count from that.
LeaderVisit open_leader_visit(const TurnState& ts, PlayerId player) {
    LeaderVisit visit;
    const int capital = capital_star(ts, player);
    for (int lid = 0; lid < kLeaderSlotCount; ++lid) {
        LeaderVisit::Entry& e = visit.at[static_cast<std::size_t>(lid)];
        e.status = static_cast<std::uint8_t>(ts.leaders.u8(lid, kStatus));
        e.place = static_cast<std::int16_t>(ts.leaders.i16(lid, kPlace));
        e.timer = static_cast<std::int8_t>(ts.leaders.i8(lid, kTimer));
        if (ts.leaders.u8(lid, kKind) == 1 && (e.status == kIdle || e.status == kOffered)) {
            e.place = static_cast<std::int16_t>(capital);
        }
    }
    return visit;
}

// Turns until the leader serves at the new post: none at home, the rest of a trip already begun, else five.
int leader_travel_turns(const TurnState& ts, const LeaderRules& rules, const LeaderVisit& visit, PlayerId player,
                        int lid, int target) {
    const LeaderVisit::Entry& e = visit.at[static_cast<std::size_t>(lid)];
    const int capital = capital_star(ts, player);
    const bool from_pool = e.status == kIdle || e.status == kOffered;
    if (ts.leaders.u8(lid, kKind) == 0) {
        if (from_pool) {
            // The original takes "no home world" and "no star here" for the same place.
            const bool home = (capital >= 0 || !rules.no_home_no_shortcut) &&
                              (ts.ships.i16(target, kShipStar) == capital ||
                               star_at(ts, ts.ships.i16(target, kShipX), ts.ships.i16(target, kShipY)) == capital);
            return home ? 0 : kTravelTurns;
        }
        return e.place >= 0 && same_spot(ts, e.place, target) ? e.timer : kTravelTurns;
    }
    if (from_pool) {
        return target == capital ? 0 : kTravelTurns;
    }
    return e.place == target ? e.timer : kTravelTurns;
}

// The technologies a hire would give, and those of the record the empire has already.
LeaderGifts leader_gifts(const TurnState& ts, const TurnRules& rules, PlayerId player, int lid) {
    LeaderGifts out;
    const int me = static_cast<int>(player);
    if (me >= ts.num_players || lid < 0 || lid >= kLeaderSlotCount) {
        return out;
    }
    ResearchState tables;
    tables.players = ts.players;
    tables.num_players = ts.num_players;
    tables.options = ts.options;
    const Research research(tables, rules.research);
    if (lid == rules.leaders.gov_gift_leader) {
        const int government = ts.players.u8(me, kGovernment);
        const auto kind = static_cast<std::size_t>(government / 2);
        const auto& techs = rules.leaders.gov_gift_tech;
        if (kind < techs.size() && research.may_get(me, techs[kind])) {
            out.government = static_cast<std::uint8_t>(government + 1);
        }
    } else {
        for (int i = 0; i < kGiftCount; ++i) {
            const int tech = ts.leaders.u8(lid, kGifts + i);
            if (tech == 0 || tech >= kResearchApps) {
                continue;
            }
            const bool known = ts.players.u8(me, kAppState + tech) == kKnown;
            if (known || research.may_get(me, tech)) {
                out.techs.push_back({.tech = static_cast<std::uint8_t>(tech), .known = known});
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "leader {} brings empire {} {} technologies, government {}", lid, me, out.techs.size(),
                       out.government.has_value());
    return out;
}

// The leader that waits for the empire's answer.
std::optional<int> pending_leader_offer(const TurnState& ts, PlayerId player) {
    if (player >= ts.num_players) {
        return std::nullopt;
    }
    const int lid = ts.players.i8(player, kPendingOffer);
    if (lid < 0 || lid >= kLeaderSlotCount) {
        return std::nullopt;
    }
    return lid;
}

LeaderOrderResult run_leader_steps(TurnState& ts, const TurnRules& rules, PlayerId player,
                                   const std::vector<LeaderStep>& steps, bool leave) {
    const int me = static_cast<int>(player);
    if (auto bad = check_player(ts, me); !bad.ok()) {
        return bad;
    }
    const LeaderVisit visit = open_leader_visit(ts, player);
    LeaderOrderResult done;
    const auto run = [&](const std::function<void(Leaders&)>& fn) -> LeaderOrderResult {
        const std::string error = run_leader_routine(ts, rules, fn);
        return error.empty() ? LeaderOrderResult{} : refuse(LeaderRefusal::not_possible, error);
    };
    for (const LeaderStep& step : steps) {
        const int lid = step.leader;
        if (lid >= kLeaderSlotCount || ts.leaders.i8(lid, kEmployer) != me || ts.leaders.u8(lid, kStatus) > kOffered) {
            return refuse(LeaderRefusal::bad_leader,
                          std::format("leader {} neither serves empire {} nor waits for its answer", lid, me));
        }
        const int status = ts.leaders.u8(lid, kStatus);
        const bool serves = status == kIdle || status == kAtWork || status == kPooled;
        LeaderOrderResult r;
        OPENMOO2_LOG_DEBUG("sim", "empire {}: leader {}: action {}, target {}", me, lid, static_cast<int>(step.action),
                           step.target);
        switch (step.action) {
            case LeaderAction::hire: {
                if (status != kOffered) {
                    return refuse(LeaderRefusal::not_possible, std::format("leader {} is already in service", lid));
                }
                int cost = 0;
                if (r = run([&](Leaders& l) { cost = l.officer_cost(me, lid); }); !r.ok()) {
                    return r;
                }
                bool place = true;
                if (r = run([&](Leaders& l) { place = l.has_place(lid, me, true); }); !r.ok()) {
                    return r;
                }
                if (!place) {
                    return refuse(LeaderRefusal::not_possible,
                                  std::format("empire {} has no place for leader {}", me, lid));
                }
                const int have = treasury(ts, me);
                if (have < cost) {
                    return refuse(LeaderRefusal::cannot_afford,
                                  std::format("leader {} costs {} BC, the treasury holds {} BC", lid, cost, have),
                                  cost - have);
                }
                pay(ts, me, cost);
                done.bc += cost;
                r = run([&](Leaders& l) { l.commit(lid, me, true); });
                break;
            }
            case LeaderAction::ask:
                if (status != kOffered) {
                    return refuse(LeaderRefusal::not_possible, std::format("leader {} is already in service", lid));
                }
                draw_offer_colony(ts, me);
                break;
            case LeaderAction::pool:
                if (!serves) {
                    return refuse(LeaderRefusal::not_possible, std::format("leader {} is not in service", lid));
                }
                clear_post(ts, me, lid);
                ts.leaders.w8(lid, kStatus, kPooled);
                ts.leaders.w16(lid, kPlace, 0xFFFF);
                break;
            case LeaderAction::dismiss:
                clear_post(ts, me, lid);
                r = run([&](Leaders& l) { l.release(lid); });
                break;
            case LeaderAction::assign: {
                if (!serves) {
                    return refuse(LeaderRefusal::not_possible, std::format("leader {} is not in service", lid));
                }
                if (r = check_target(ts, me, lid, step.target); !r.ok()) {
                    return r;
                }
                const int travel = leader_travel_turns(ts, rules.leaders, visit, player, lid, step.target);
                r = run([&](Leaders& l) {
                    if (ts.leader_state.leaders.u8(lid, kKind) == 0) {
                        l.assign_ship(lid, step.target, travel);
                    } else {
                        l.assign_colony(me, lid, step.target, travel);
                    }
                });
                break;
            }
        }
        if (!r.ok()) {
            return r;
        }
    }
    if (leave) {
        if (auto r = run([](Leaders& l) { l.clear_limbo(); }); !r.ok()) {
            return r;
        }
        // The colony leaders that lost their post: their old star first, then the whole empire.
        for (int lid = 0; lid < kLeaderSlotCount; ++lid) {
            const LeaderVisit::Entry& e = visit.at[static_cast<std::size_t>(lid)];
            if (ts.leaders.u8(lid, kKind) == 1 && ts.leaders.u8(lid, kStatus) == kIdle && e.status == kAtWork &&
                e.place >= 0 && ts.leaders.i16(lid, kPlace) != e.place) {
                recalculate_star(ts, rules, e.place, me);
            }
        }
        recalculate_empire(ts, rules, me);
    }
    return done;
}

// Yes or no to the offered leader; a no keeps the offer for the leaders screen.
LeaderOrderResult answer_leader_offer(TurnState& ts, const TurnRules& rules, PlayerId player, bool accept) {
    const int me = static_cast<int>(player);
    if (auto bad = check_player(ts, me); !bad.ok()) {
        return bad;
    }
    const auto lid = pending_leader_offer(ts, player);
    if (!lid) {
        return refuse(LeaderRefusal::not_possible, std::format("no leader waits for an answer of empire {}", me));
    }
    int cost = 0;
    bool place = true;
    if (std::string e = run_leader_routine(ts, rules,
                                           [&](Leaders& l) {
                                               cost = l.officer_cost(me, *lid);
                                               place = l.has_place(*lid, me, accept);
                                               if (!place) {
                                                   l.withdraw_offer(*lid, me);
                                               }
                                           });
        !e.empty()) {
        return refuse(LeaderRefusal::not_possible, std::move(e));
    }
    if (!place) {
        return LeaderOrderResult{};  // nothing is paid and nobody joins (#2117)
    }
    const int have = treasury(ts, me);
    if (accept && have < cost) {
        return refuse(LeaderRefusal::cannot_afford,
                      std::format("leader {} costs {} BC, the treasury holds {} BC", *lid, cost, have), cost - have);
    }
    draw_offer_colony(ts, me);
    if (std::string e = run_leader_routine(ts, rules, [&](Leaders& l) { l.commit(*lid, me, accept); }); !e.empty()) {
        return refuse(LeaderRefusal::not_possible, std::move(e));
    }
    if (accept) {
        pay(ts, me, cost);
        recalculate_empire(ts, rules, me);
    }
    ts.players.w8(me, kPendingOffer, 0xFF);
    OPENMOO2_LOG_DEBUG("sim", "empire {}: offer of leader {} answered: hired {}, cost {} BC", me, *lid, accept, cost);
    LeaderOrderResult done;
    done.bc = accept ? cost : 0;
    return done;
}

}  // namespace openmoo2::sim
