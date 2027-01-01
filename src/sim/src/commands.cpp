// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Player commands (docs/design/commands.md): validation and application of the colony production orders as the 1.31
// build screen and BUY do them (docs/re/build-queue.md). The economy and the AI port lend their checks: the colony
// recalculation of the screens (Ai::colony_calculation), the build check (Ai::can_build) and the cost to buy
// (Economy::cost_to_buy).
#include "openmoo2/sim/commands.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#include "command_design.hpp"
#include "command_support.hpp"
#include "economy_internal.hpp"
#include "leader_service.hpp"
#include "log_support.hpp"
#include "movement_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/colonist_transport.hpp"
#include "openmoo2/sim/colony_orders.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/log_words.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/research.hpp"
#include "pop_words.hpp"
#include "turn_campaign.hpp"

namespace openmoo2::sim {
using namespace econ;
using namespace cmd;

namespace {

constexpr int kEliminated = 0x24;  // player byte: out of the game
constexpr int kStarBlockade = 0x2A;
constexpr int kShipMode = 0x64;
constexpr int kShipDestination = 0x65;
constexpr int kShipOfficer = 0x74;
constexpr int kShipOwnerByte = 0x63;
constexpr int kShipKindByte = 0x11;
// Bytes and words of the ship, player, colony and leader records that the checks read.
constexpr int kShipPictureByte =
    0x5C;                              // the design's picture byte; 0x2C marks the special unit that cannot be refitted
constexpr int kShipOriginByte = 0x5D;  // the empire that built the ship (captured ships differ)
constexpr int kShipHullByte = 0x10;
constexpr int kShipStarWord = 0x65;
constexpr int kRefitUnrefittable = 0x2C;
constexpr int kShipModeFree = 5;
constexpr int kPlayerDesignBase = 0x326;
constexpr int kDesignRecordBytes = 99;
constexpr int kShipModeQueued = 6;
constexpr int kPlayerDesignCount = 0x324;  // s16
constexpr int kPlayerShipyardFlag = 0x5A0;
constexpr int kPlayerTechColonyShip = 0x140;
constexpr int kPlayerTechOutpostShip = 0x184;
constexpr int kPlayerTechTransport = 0x1D4;
constexpr int kPlayerTechLargestHull = 0x14E;
constexpr int kColonyTransportBuilding = 0x14C;
constexpr int kLeaderKind = 0x23;    // 0 ship officer, 1 colony leader
constexpr int kLeaderTarget = 0x35;  // ship or colony the leader serves (s16, -1 none)
constexpr int kLeaderPoolFlag = 0x37;
constexpr int kLeaderStatus = 0x39;    // 5 = not available
constexpr int kFirstDesignCode = -50;  // the queue code of design slot 0, the next slots below it
constexpr int kDesignSlotLargest = 5;  // the sixth design slot: the scratch of the automatic designs and code -16

// A refused order: nothing was changed.
CommandResult refuse(CommandRefusal why, std::string message, std::int32_t bc = 0) {
    // (A refused star name is text the player typed: its message is not logged.)
    OPENMOO2_LOG_DEBUG("sim", "order refused ({}): {}", to_string(why),
                       why == CommandRefusal::bad_name ? std::string_view{} : std::string_view{message});
    return {.refusal = why, .message = std::move(message), .bc = bc, .production = 0};
}

// Kinds of queue codes (commands.hpp has the fixed ones).
bool is_building(int q) {
    return q >= 1 && q <= 0x30;
}
bool is_queued_ship(int q) {
    return q <= -100;
}
bool is_new_ship(int q) {
    return (q <= -50 && q >= -99) || q == -11 || q == -12 || q == -13 || q == -16 || q == -17;
}
// The automatic design codes and the design slots the build screen offers; the design screen entry (-13) is not an
// item.
bool is_auto_design(int q) {
    return q == -11 || q == -12 || q == -17;
}
int auto_design_kind(int q) {  // the support design kinds of the ship record (1 colony ship, 2 transport, 4 outpost)
    return q == -12 ? 1 : q == -11 ? 2 : 4;
}
bool is_special_item(int q) {  // special pops (-4..-6), spy (-7), freighters (-15): repeatable, need the build check
    return (q >= -7 && q <= -4) || q == kQueueFreighters;
}

// Common checks of every colony order: the empire exists and plays, the colony is its own and not an outpost.
CommandResult check_colony(const EconomyState& st, PlayerId player, int c) {
    if (static_cast<int>(player) >= st.num_players || st.players.u8(player, kEliminated) != 0) {
        return refuse(CommandRefusal::unknown_player,
                      std::format("empire {} is not in the game ({} empires)", player, st.num_players));
    }
    if (c >= st.num_colonies || st.colonies.u8(c, cOwner) == 0xFF) {
        return refuse(CommandRefusal::unknown_colony,
                      std::format("colony slot {} holds no colony (high-water mark {})", c, st.num_colonies));
    }
    if (st.colonies.i8(c, cOwner) != static_cast<int>(player)) {
        return refuse(CommandRefusal::not_owner, std::format("colony {} belongs to empire {}, not to empire {}", c,
                                                             st.colonies.i8(c, cOwner), player));
    }
    if (st.colonies.u8(c, cInactive) != 0) {
        return refuse(CommandRefusal::outpost, std::format("colony {} is an outpost and has no production", c));
    }
    return {};
}

// The seven queue words of a colony.
std::array<std::int16_t, kQueueSlots> current_queue(const EconomyState& st, int c) {
    std::array<std::int16_t, kQueueSlots> q{};
    for (int k = 0; k < kQueueSlots; ++k) {
        q[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(st.colonies.i16(c, cQueue0 + 2 * k));
    }
    return q;
}

// Whether another colony's build list holds the item, too.
bool listed_elsewhere(const EconomyState& st, int colony, int item) {
    for (int c = 0; c < st.num_colonies; ++c) {
        const auto queue = current_queue(st, c);
        if (c != colony && st.colonies.i8(c, cOwner) >= 0 && std::ranges::find(queue, item) != queue.end()) {
            return true;
        }
    }
    return false;
}

// A design or automatic design the build screen could have offered for the colony (docs/re/build-screen.md "Ship
// list"): a design slot needs the build check, the automatic designs their technology (the transport also the
// colony's building), code -16 the largest-hull technology and the check of the sixth design slot. `simple_largest`:
// the order writes the simple warship into that slot first (fix.design.largest_class_simple), whatever stands there
// now.
CommandResult check_new_ship(EconomyState& st, const Ai& ai, int c, int q, bool simple_largest) {
    const int owner = st.colonies.i8(c, cOwner);
    const auto tech = [&](int off) { return st.players.u8(owner, off) == 3; };
    if (q == -13) {
        return refuse(CommandRefusal::bad_item,
                      std::format("colony {}: item -13 opens the design screen and is never queued", c));
    }
    if (st.players.i16(owner, kPlayerDesignCount) <= 0 || st.players.u8(owner, kPlayerShipyardFlag) == 0) {
        return refuse(
            CommandRefusal::item_not_available,
            std::format("colony {}: empire {} has no ship design or no shipyard technology for item {}", c, owner, q));
    }
    bool ok = false;
    if (q <= -50 && q >= -54) {
        ok = st.players.u8(owner, kPlayerDesignBase + kDesignRecordBytes * (-50 - q)) != 0 &&  // a design with a name
             ai.can_build(c, q) == 1;
    } else if (q == -16) {
        DesignRecordBytes warship{};
        warship[kShipHullByte] = 5;
        const DesignLoan loan(st.players, owner, kDesignSlotLargest, simple_largest ? &warship : nullptr);
        ok = tech(kPlayerTechLargestHull) && ai.can_build(c, -50 - kDesignSlotLargest) == 1;
    } else if (q == -12) {
        ok = tech(kPlayerTechColonyShip);
    } else if (q == -17) {
        ok = tech(kPlayerTechOutpostShip);
    } else if (q == -11) {
        ok = tech(kPlayerTechTransport) && st.colonies.u8(c, kColonyTransportBuilding) != 0;
    } else {
        return refuse(CommandRefusal::bad_item, std::format("colony {}: {} is not a design the screen offers", c, q));
    }
    if (!ok) {
        return refuse(CommandRefusal::item_not_available, std::format("colony {} cannot build ship item {} now", c, q));
    }
    return {};
}

// A refit the two popups of the build screen would have allowed (docs/re/build-screen.md "REFIT"): both technologies
// known, a ship of the empire in orbit at the colony's star (kind 0, not the special unit, built by the empire, hull
// class the colony can build), and a named design slot of the same hull class or a design made for the ship (#246).
// `taken_out`: its item is not in the queue any more. The ship is lost or stays as it was, so the slot need not fit: it
// may have got another design since, and nothing may hold the player on the screen (#1258).
CommandResult check_refit(const TurnState& ts, const EconomyState& st, const TurnRules& rules, const Ai& ai,
                          PlayerId player, int c, const RefitOrder& r, bool taken_out) {
    const auto bad = [&](const std::string& why) {
        return refuse(CommandRefusal::bad_refit,
                      std::format("colony {}: refit of ship {} to design slot {}: {}", c, r.ship, r.design_slot, why));
    };
    if (!refit_known(st.players, player, rules.small.fix_refit_condition)) {
        return bad("the technologies behind REFIT are not known");
    }
    if (r.ship >= st.ships.count() || (!r.design && !r.kept && r.design_slot >= 5)) {
        return bad("no such ship or design slot");
    }
    const int s = r.ship;
    const int star = st.planets.u8(st.colonies.i16(c, cPlanet), 2);
    if (st.ships.i8(s, kShipOwnerByte) != static_cast<int>(player) || st.ships.u8(s, kShipMode) >= 3 ||
        st.ships.i16(s, kShipStarWord) != star || st.ships.u8(s, kShipKindByte) != 0) {
        return bad("not a ship of the empire waiting at the colony's star");
    }
    if (st.ships.u8(s, kShipPictureByte) == kRefitUnrefittable ||
        st.ships.i8(s, kShipOriginByte) != static_cast<int>(player)) {
        return bad("a captured ship or the special unit cannot be refitted");
    }
    if (ai.can_build(c, -(s + 100)) != 1) {
        return bad("the colony cannot build that hull class");
    }
    if (r.design) {
        const auto why = cmd::check_refit_design(st.players, st.ships, ts, rules.design, player, s, *r.design);
        return why ? bad(*why) : CommandResult{};
    }
    if (taken_out) {
        return {};
    }
    if (r.kept) {
        if (const auto why = check_kept_design(st.players, ts, rules.design, player, *r.kept)) {
            return bad(*why);
        }
        return (*r.kept)[kShipHullByte] == st.ships.u8(s, kShipHullByte)
                   ? CommandResult{}
                   : bad("the kept design has another hull class");
    }
    const int base = kPlayerDesignBase + kDesignRecordBytes * r.design_slot;
    if (st.players.u8(player, base) == 0 ||
        st.players.u8(player, base + kShipHullByte) != st.ships.u8(s, kShipHullByte)) {
        return bad("the design slot is empty or has another hull class");
    }
    return {};
}

// Item -16 is the simple warship of its hull class, made afresh by the order (Ai::load_largest_design).
bool makes_simple_largest(const TurnState& ts, const TurnRules& rules) {
    return ts.options.tactical_combat_off != 0 && rules.design.fix_largest_class_simple;
}

// The three built people (docs/re/build-queue.md).
constexpr int kBuiltFarmer = -4, kBuiltScientist = -6;

// Every item of the new queue must be one the build screen could have put there (docs/re/build-queue.md "Rules").
// `kept`: beside each item the design a new ship was chosen with, when its slot holds another one now, else null.
CommandResult check_items(EconomyState& st, const Ai& ai, int c, bool simple_largest,
                          const std::vector<std::int16_t>& items, const std::vector<const DesignRecordBytes*>& kept,
                          const std::array<std::int16_t, kQueueSlots>& old_queue,
                          const std::vector<std::int16_t>& refit_codes, const TurnSmallRules& switches) {
    const auto was_queued = [&](int q) {
        return std::ranges::find(old_queue, q) != old_queue.end() ||
               std::ranges::find(refit_codes, q) != refit_codes.end();
    };
    const auto available = [&](int q) {
        const int answer = ai.can_build(c, q);
        // building 11 may also take an own outpost's planet: there the check says 2, and the ship list offers it
        // (0xAFF9E). A built person in a full colony: there it says 2 as well, the screen asks, and after YES he is in
        // the list; when he is finished he takes the place of a colonist (#1268).
        const bool asks = q == kColonyBaseBuilding || (q <= kBuiltFarmer && q >= kBuiltScientist);
        return was_queued(q) || answer == 1 || (asks && answer == 2);
    };
    // Repeat markers first in a list or behind another one.
    const auto lone_markers = [](const auto& queue) {
        int n = 0;
        for (std::size_t i = 0; i < queue.size(); ++i) {
            n += queue[i] == kQueueRepeat && (i == 0 || queue[i - 1] == kQueueRepeat) ? 1 : 0;
        }
        return n;
    };
    const bool more_lone = lone_markers(items) > lone_markers(old_queue);
    int colony_bases = 0;
    for (std::size_t k = 0; k < items.size(); ++k) {
        const int q = items[k];
        const auto count = std::ranges::count(items, items[k]);
        if (q == kQueueRepeat) {
            const int before = k == 0 ? kQueueEmpty : items[k - 1];
            // Behind housing or trade goods it means nothing, but a move can put it there (#235). First or behind
            // another one the original's screen leaves it after a NO (#878): with the switch no new one comes, and
            // those of before go where the list goes (#1094).
            if (switches.fix_lone_repeat && more_lone && (k == 0 || before == kQueueRepeat)) {
                return refuse(CommandRefusal::misplaced_repeat,
                              std::format("colony {}: a repeat marker in slot {} after item {}", c, k, before));
            }
        } else if (q == kQueueTradeGoods || q == kQueueHousing) {
            if (count > 1) {
                return refuse(CommandRefusal::duplicate_item, std::format("colony {}: item {} twice", c, q));
            }
        } else if (is_building(q)) {
            if (q != kColonyBaseBuilding && count > 1) {
                return refuse(CommandRefusal::duplicate_item, std::format("colony {}: building {} twice", c, q));
            }
            if (!available(q)) {
                return refuse(CommandRefusal::item_not_available,
                              std::format("colony {} cannot build building {} now", c, q));
            }
            colony_bases += q == kColonyBaseBuilding ? 1 : 0;
        } else if (is_special_item(q)) {
            if (!available(q)) {
                return refuse(CommandRefusal::item_not_available,
                              std::format("colony {} cannot build item {} now", c, q));
            }
        } else if (is_queued_ship(q)) {
            if (!was_queued(q) || count > 1) {
                return refuse(CommandRefusal::ship_not_queued,
                              std::format("colony {}: ship code {} (ship slot {}) is not under construction in its "
                                          "queue",
                                          c, q, -(q + 100)));
            }
        } else if (is_new_ship(q)) {
            const int slot = q == -16 ? kDesignSlotLargest : kFirstDesignCode - q;
            const DesignLoan loan(st.players, st.colonies.i8(c, cOwner), slot, kept[k]);
            if (CommandResult r = check_new_ship(st, ai, c, q, simple_largest); !r.ok()) {
                return r;
            }
        } else {
            return refuse(CommandRefusal::bad_item, std::format("colony {}: {} is not a queue item", c, q));
        }
    }
    // What stands in the queue already may stay, also when its planet was lost since: the original's OK tests nothing
    // (docs/re/build-queue.md), and a refusal would lock the whole list (#1710).
    const auto queued = std::ranges::count(old_queue, static_cast<std::int16_t>(kColonyBaseBuilding));
    const int free = std::max(free_planets_at_star(st, c, switches.fix_base_needs_place), static_cast<int>(queued));
    if (colony_bases > free) {
        return refuse(CommandRefusal::duplicate_item,
                      std::format("colony {}: building 11 queued {} times for {} free planets at the star", c,
                                  colony_bases, free));
    }
    return {};
}

// The officer of a dropped ship goes back to the pool of free leaders (a ship leader is detached
// from its ship; a leader marked "not available" stays as it is).
void officer_to_pool(EconomyState& st, const TurnRules& rules, int leader) {
    if (leader < 0 || leader >= kLeaderSlotCount ||
        (rules.leaders.fix_gone_stays_gone && stays_gone(st.leaders, st.ships, leader))) {
        return;
    }
    const int target = st.leaders.i16(leader, kLeaderTarget);
    if (target != -1 && st.leaders.u8(leader, kLeaderStatus) != 5 && st.leaders.u8(leader, kLeaderKind) == 0 &&
        target >= 0 && target < st.ships.count() && st.ships.i16(target, kShipOfficer) == leader) {
        st.ships.w16(target, kShipOfficer, 0xFFFF);
    }
    st.leaders.w8(leader, kLeaderStatus, 0);
    st.leaders.w8(leader, kLeaderPoolFlag, 0);
    st.leaders.w16(leader, kLeaderTarget, 0xFFFF);
}

// The sixth slot holds a support ship: the kind byte of its design is not that of a warship.
bool support_design_in_slot(const RecordTable& players, int player) {
    return players.u8(player, kPlayerDesignBase + kDesignRecordBytes * kDesignSlotLargest + 0x11) != 0;
}

// build_screen_makes_design with the empires' table of whoever asks: inside an order they are in the economy shell.
bool makes_design(const TurnState& state, const RecordTable& players, const TurnRules& rules, PlayerId player) {
    if (state.options.tactical_combat_off == 0) {
        return false;
    }
    if (!rules.design.fix_largest_class_simple && state.largest_design != LargestDesign::remake_begun_before) {
        return true;
    }
    return state.largest_design != LargestDesign::original && support_design_in_slot(players, player);
}

// The design of the largest class as the build screen of the original makes it, into slot 5 (OpenBuildScreen). Where
// the simple design holds instead, the screen only repairs a support ship in the slot, in the Remake (#1813).
CommandResult open_build_screen_order(TurnState& ts, const TurnRules& rules, PlayerId player,
                                      std::uint16_t seed_colony) {
    // The order works on the economy shell, which has the empires for the time of it (EconomyLoan).
    if (!makes_design(ts, ts.economy_shell.players, rules, player)) {
        return refuse(
            CommandRefusal::unsupported,
            std::format("the build screen of empire {} makes no design: tactical battles {}, simple design of "
                        "the largest class {}",
                        player, ts.options.tactical_combat_off == 0 ? "on" : "off",
                        rules.design.fix_largest_class_simple ? "on" : "off"));
    }
    const bool simple =
        rules.design.fix_largest_class_simple || ts.largest_design == LargestDesign::remake_begun_before;
    Ai ai(ts.economy_shell, rules.economy, rules.ai);
    AiDesignEnv texts;
    texts.design = &rules.design;
    texts.crew = &rules.crew;
    texts.hull_names = ts.hull_names;
    texts.ship_names = &ts.ship_names;
    texts.tactical_off = ts.options.tactical_combat_off;
    texts.no_design_global = ts.no_design_global;
    texts.current_player = ts.current_player;
    texts.stardate = static_cast<int>(ts.stardate);
    ai.set_design_env(&texts);
    if (simple) {
        ai.store_simple_class_design(player);
    } else {
        // The original keeps the generator aside while the screen is open and starts it from the number of the
        // colony that was shown before.
        Rng& rng = ts.economy_shell.rng;
        const std::uint32_t kept = rng.seed();
        rng.set_seed(seed_colony);
        ai.store_top_class_design(player);
        rng.set_seed(kept);
    }
    ai.set_design_env(nullptr);
    return {.refusal = CommandRefusal::none,
            .message = std::format("empire {}: the design of the largest class is made afresh", player)};
}

// Why the design `design` cannot be that of a new ship of item `code`, or nothing: the item of a design slot, and a
// design the empire can have.
std::optional<std::string> check_ship_design(const TurnState& ts, const EconomyState& st, const TurnRules& rules,
                                             PlayerId player, int code, const DesignRecordBytes& design) {
    // The largest warship of simple battles brings the design it was clicked with, too (#2071).
    const bool largest = code == -16 && ts.options.tactical_combat_off != 0 && !rules.design.fix_largest_class_simple;
    if (!largest && (code > kFirstDesignCode || code <= kFirstDesignCode - kDesignSlotLargest)) {
        return std::format("{} is no ship of a design slot", code);
    }
    // The slot's own bytes: the item without a design of its own takes them unchecked, too (a running game of the
    // Remake without the switch may hold a colony ship there).
    bool own = largest;
    for (int b = 0; own && b < kDesignRecordBytes; ++b) {
        own = st.players.u8(player, kPlayerDesignBase + kDesignRecordBytes * kDesignSlotLargest + b) ==
              design[static_cast<std::size_t>(b)];
    }
    return own ? std::nullopt : check_kept_design(st.players, ts, rules.design, player, design);
}

// The designs the order brings along for its new ships.
CommandResult check_kept_designs(const TurnState& ts, const EconomyState& st, const TurnRules& rules, PlayerId player,
                                 const SetBuildQueue& order) {
    for (const KeptDesign& k : order.kept) {
        const auto bad = [&](const std::string& why) {
            return refuse(CommandRefusal::bad_design,
                          std::format("colony {}: the design of item {}: {}", order.colony, k.item, why));
        };
        if (k.item >= order.items.size() || std::ranges::count(order.kept, k.item, &KeptDesign::item) > 1) {
            return bad("no such item, or two designs for it");
        }
        if (const auto why = check_ship_design(ts, st, rules, player, order.items[k.item], k.design)) {
            return bad(*why);
        }
    }
    return {};
}

// The clicks of a visit (ShipClick): each new ship of the list was made by exactly one of them, only a made ship is
// taken out, and at every click a record was free. `lost`: the refits that are not in the list.
CommandResult check_clicks(const TurnState& ts, EconomyState& st, const TurnRules& rules, const Ai& ai, PlayerId player,
                           const SetBuildQueue& order, const std::vector<RefitOrder>& lost) {
    const auto bad = [&](std::size_t at, const std::string& why) {
        return refuse(CommandRefusal::bad_item, std::format("colony {}: ship click {}: {}", order.colony, at, why));
    };
    if (!order.kept.empty()) {
        return bad(0, "the designs of the ships stand in the clicks");
    }
    const bool simple_largest = makes_simple_largest(ts, rules);
    int free = free_ship_records(st, player);
    std::array<bool, kQueueSlots> placed{};
    std::vector<bool> there;  // by `made` click: in the list or lost, not taken out
    std::vector<std::uint16_t> refits_out;
    for (std::size_t at = 0; at < order.clicks.size(); ++at) {
        const ShipClick& click = order.clicks[at];
        switch (click.kind) {
            case ShipClick::Kind::made: {
                if (click.place < kQueueSlots) {
                    if (placed[click.place] || order.items[click.place] != click.item) {
                        return bad(
                            at, std::format("item {} does not stand in slot {}, or two do", click.item, click.place));
                    }
                    placed[click.place] = true;
                }
                if (!is_new_ship(click.item)) {
                    return bad(at, std::format("{} is no new ship", click.item));
                }
                if (click.design) {
                    if (const auto why = check_ship_design(ts, st, rules, player, click.item, *click.design)) {
                        return refuse(
                            CommandRefusal::bad_design,
                            std::format("colony {}: the design of ship click {}: {}", order.colony, at, *why));
                    }
                }
                {
                    const int slot = click.item == -16 ? kDesignSlotLargest : kFirstDesignCode - click.item;
                    const DesignLoan loan(st.players, player, slot, click.design ? &*click.design : nullptr);
                    if (CommandResult r = check_new_ship(st, ai, order.colony, click.item, simple_largest); !r.ok()) {
                        return r;
                    }
                }
                if (free == 0) {
                    return refuse(CommandRefusal::no_free_ship,
                                  std::format("colony {}: ship click {}: empire {} has no free ship record left",
                                              order.colony, at, player));
                }
                --free;
                there.push_back(true);
                break;
            }
            case ShipClick::Kind::out:
                if (click.number >= there.size() || !there[click.number]) {
                    return bad(at,
                               std::format("ship {} of {} is not there to be taken out", click.number, there.size()));
                }
                there[click.number] = false;
                ++free;
                break;
            case ShipClick::Kind::refit_out:
            case ShipClick::Kind::refit_lost:
                if (std::ranges::find(lost, click.number, &RefitOrder::ship) == lost.end() ||
                    std::ranges::find(refits_out, click.number) != refits_out.end()) {
                    return bad(at, std::format("ship {} is no refit that was taken out", click.number));
                }
                refits_out.push_back(click.number);
                free += click.kind == ShipClick::Kind::refit_out ? 1 : 0;
                break;
        }
    }
    // A ship of the list is there, and every new one has its click.
    std::size_t made = 0;
    for (std::size_t at = 0; at < order.clicks.size(); ++at) {
        if (order.clicks[at].kind == ShipClick::Kind::made && order.clicks[at].place < kQueueSlots && !there[made]) {
            return bad(at, "a ship of the list was taken out");
        }
        made += order.clicks[at].kind == ShipClick::Kind::made ? std::size_t{1} : std::size_t{0};
    }
    for (std::size_t k = 0; k < order.items.size(); ++k) {
        if (is_new_ship(order.items[k]) && !placed[k]) {
            return bad(order.clicks.size(), std::format("no click made the ship {} of slot {}", order.items[k], k));
        }
    }
    return {};
}

CommandResult set_build_queue(TurnState& ts, const TurnRules& rules, PlayerId player, const SetBuildQueue& order) {
    EconomyState& st = ts.economy_shell;
    const int c = order.colony;
    if (CommandResult r = check_colony(st, player, c); !r.ok()) {
        return r;
    }
    const auto old_queue = current_queue(st, c);
    // The build screen closes gaps after every change; the committed queue never has one.
    std::vector<std::int16_t> items;
    std::vector<const DesignRecordBytes*> kept;    // beside `items`: the design a new ship was chosen with, or null
    std::array<std::size_t, kQueueSlots> place{};  // where an item of the order stands in `items`
    for (std::size_t k = 0; k < order.items.size(); ++k) {
        if (order.items[k] != kQueueEmpty) {
            items.push_back(order.items[k]);
            const auto at = std::ranges::find_if(order.kept, [&](const KeptDesign& d) { return d.item == k; });
            const auto click = std::ranges::find_if(order.clicks, [&](const ShipClick& one) {
                return one.kind == ShipClick::Kind::made && one.place == k;
            });
            place[k] = items.size() - 1;
            const DesignRecordBytes* design = at == order.kept.end() ? nullptr : &at->design;
            if (click != order.clicks.end() && click->design) {
                design = &*click->design;
            }
            kept.push_back(design);
        }
    }
    if (CommandResult r = check_kept_designs(ts, st, rules, player, order); !r.ok()) {
        return r;
    }
    // 1.31 locks the bought item only for clicks on it: with its line picked before BUY the next item goes before it
    // and gets the bought production (docs/re/original-bugs.md R105). A bought item that has left the queue by itself
    // (its yard was sold or lost) locks nothing: the paid production goes to what is built next (#1180).
    const bool bought = Economy(st, rules.economy).first_item_bought(c);
    if (rules.small.fix_bought_item_locked && bought && (items.empty() || items.front() != old_queue.front())) {
        return refuse(
            CommandRefusal::bought_item_locked,
            std::format("colony {}: the first item {} was bought this turn and must stay first", c, old_queue.front()));
    }
    if (rules.small.fix_repeat_cancel_after_purchase && bought && old_queue[1] == kQueueRepeat &&
        std::search(items.begin(), items.end(), old_queue.begin(), old_queue.begin() + 2) == items.end()) {
        return refuse(CommandRefusal::bought_item_locked,
                      std::format("colony {}: the repeat of the item {} bought this turn cannot be cancelled", c,
                                  old_queue.front()));
    }
    std::vector<int> released;  // ships under construction that the new queue drops
    for (const std::int16_t q : old_queue) {
        if (!is_queued_ship(q) || std::ranges::find(items, q) != items.end()) {
            continue;
        }
        // Only a ship that is in this yard goes with its item. In a save with an order that a campaign had left behind
        // the record can belong to another ship by now, also to one in the list of another colony (#2264).
        const int ship = -(q + 100);
        if (ship_in_yard(st.ships, st.num_ships, st.colonies, st.planets, c, ship) && !listed_elsewhere(st, c, q)) {
            released.push_back(ship);
        } else {
            OPENMOO2_LOG_WARN("sim", "colony {}: item {} goes, but ship {} is not in its yard and stays", c, q, ship);
        }
    }
    Ai ai(st, rules.economy, rules.ai);
    // A refit whose item is not in the new queue was ordered and taken out again (or left with CANCEL): the original
    // had changed the ship at the choice already and loses it then (docs/re/build-screen.md "REFIT"). With
    // fix.colony.refit_taken_back such an order does nothing.
    // Every refit is checked; the ones kept in the queue and the lost ones are done differently below.
    std::vector<RefitOrder> refits;
    std::vector<RefitOrder> lost_refits;
    std::vector<std::int16_t> refit_codes;
    for (const RefitOrder& r : order.refits) {
        const auto code = static_cast<std::int16_t>(-(static_cast<int>(r.ship) + 100));
        if (std::ranges::count(order.refits, r.ship, &RefitOrder::ship) > 1) {  // its record would count twice
            return refuse(CommandRefusal::bad_refit, std::format("colony {}: ship {} is refitted twice", c, r.ship));
        }
        const bool taken_out = std::ranges::find(items, code) == items.end();
        if (CommandResult bad = check_refit(ts, st, rules, ai, player, c, r, taken_out); !bad.ok()) {
            return bad;
        }
        if (taken_out) {
            if (!rules.small.fix_refit_taken_back) {
                lost_refits.push_back(r);
                if (r.kept && check_kept_design(st.players, ts, rules.design, player, *r.kept)) {
                    lost_refits.back().kept.reset();  // the ship is lost anyway, and nothing odd goes into a slot
                }
            }
            continue;
        }
        refits.push_back(r);
        refit_codes.push_back(code);
    }
    if (CommandResult r =
            check_items(st, ai, c, makes_simple_largest(ts, rules), items, kept, old_queue, refit_codes, rules.small);
        !r.ok()) {
        return r;
    }
    // The new ships need free records of the empire: the free ones plus the ones this order releases.
    const auto new_ships =
        static_cast<int>(std::ranges::count_if(items, [](std::int16_t q) { return is_new_ship(q); }));
    if (!order.clicks.empty()) {
        if (CommandResult r = check_clicks(ts, st, rules, ai, player, order, lost_refits); !r.ok()) {
            return r;
        }
    } else if (new_ships > 0) {
        const int available = static_cast<int>(released.size() + lost_refits.size()) + free_ship_records(st, player);
        if (available < new_ships) {
            return refuse(CommandRefusal::no_free_ship,
                          std::format("colony {}: {} new ships need ship records, empire {} has {} free", c, new_ships,
                                      player, available));
        }
    }
    // The build screen's commit: dropped ships are released (an officer goes back to the pool), the new ships take
    // their records, the seven slots and the flag are written, then the colony and its empire recalculated.
    const auto release = [&st, &rules](int ship) {
        if (st.ships.i16(ship, kShipOfficer) != -1) {
            officer_to_pool(st, rules, st.ships.i16(ship, kShipOfficer));
            st.ships.w16(ship, kShipOfficer, 0xFFFF);
        }
        st.ships.w8(ship, kShipMode, kShipModeFree);
        st.ships.w16(ship, kShipDestination, 0xFFFF);
    };
    if (order.clicks.empty()) {
        std::ranges::for_each(released, release);
    }
    if (new_ships > 0 || !refits.empty() || !lost_refits.empty() || !order.clicks.empty()) {
        AiDesignEnv texts;
        texts.design = &rules.design;
        texts.crew = &rules.crew;
        texts.hull_names = ts.hull_names;
        texts.colony_ship_name = ts.colony_ship_name;
        texts.transport_name = ts.transport_name;
        texts.outpost_ship_name = ts.outpost_ship_name;
        texts.ship_name_format = ts.ship_name_format;
        texts.ship_name_format_short = ts.ship_name_format_short;
        texts.tactical_off = ts.options.tactical_combat_off;
        texts.no_design_global = ts.no_design_global;
        texts.current_player = ts.current_player;
        texts.stardate = static_cast<int>(ts.stardate);
        ai.set_design_env(&texts);
        // The refitted ship takes the new design (its officer leaves it if the player chose so).
        const auto apply_refit = [&](const RefitOrder& r) {
            OPENMOO2_LOG_DEBUG("sim", "colony {}: ship {} is refitted to {}", c, r.ship,
                               r.design ? "a design of its own"
                               : r.kept ? "the design its slot had at the choice"
                                        : std::format("design slot {}", r.design_slot));
            if (r.officer_to_pool && st.ships.i16(r.ship, kShipOfficer) != -1) {
                officer_to_pool(st, rules, st.ships.i16(r.ship, kShipOfficer));
                st.ships.w16(r.ship, kShipOfficer, 0xFFFF);
            }
            if (r.design) {
                cmd::store_refit_design(st.players, st.ships, ts, rules.design, player, r.ship, *r.design);
            } else if (r.kept) {  // the original leaves the chosen design in the sixth slot as well
                put_design(st.players, player, kDesignSlotLargest, *r.kept);
            }
            ai.refit_target_ship(player, r.ship, r.design || r.kept ? kDesignSlotLargest : r.design_slot);
        };
        for (const RefitOrder& r : lost_refits) {
            OPENMOO2_LOG_DEBUG("sim", "colony {}: ship {} is lost with its cancelled refit", c, r.ship);
            apply_refit(r);
            if (order.clicks.empty()) {
                release(r.ship);
            }
        }
        // A new ship item becomes a ship record "under construction": its number.
        const auto make = [&](std::int16_t q, const DesignRecordBytes* chosen) {
            int slot = kFirstDesignCode - q;
            // Remake: the support ship only borrows the slot, so the largest class stays a warship (#1813).
            std::optional<DesignLoan> warship;
            if (is_auto_design(q)) {
                if (ts.largest_design != LargestDesign::original) {
                    DesignRecordBytes now{};
                    for (std::size_t n = 0; n < now.size(); ++n) {
                        now[n] = static_cast<std::uint8_t>(st.players.u8(
                            player, kPlayerDesignBase + kDesignRecordBytes * kDesignSlotLargest + static_cast<int>(n)));
                    }
                    warship.emplace(st.players, player, kDesignSlotLargest, &now);
                }
                ai.load_support_design(player, auto_design_kind(q));
                slot = kDesignSlotLargest;
            } else if (q == -16) {
                ai.load_largest_design(player);
                slot = kDesignSlotLargest;
            }
            const DesignLoan loan(st.players, player, slot, chosen);
            const int ship = ai.create_ship(player, slot, c);  // the check above guarantees a record
            st.ships.w8(ship, kShipMode, kShipModeQueued);
            OPENMOO2_LOG_DEBUG("sim", "colony {}: item {} is ship {} of design slot {} (its design of the choice={})",
                               c, q, ship, slot, chosen != nullptr);
            return ship;
        };
        const auto code_of = [](int ship) { return static_cast<std::int16_t>(-(ship + 100)); };
        // Classic: click by click as they came, then the ships that stood in the list before (0xB23FA).
        std::vector<int> made;
        for (const ShipClick& click : order.clicks) {
            if (click.kind == ShipClick::Kind::made) {
                made.push_back(make(click.item, click.design ? &*click.design : nullptr));
                if (click.place < kQueueSlots) {
                    items[place[click.place]] = code_of(made.back());
                }
            } else if (click.kind != ShipClick::Kind::refit_lost) {
                // 1.31 forgets the officer of a refit that is taken out: he stays on a ship that is gone (0xB1E77).
                const int ship = click.kind == ShipClick::Kind::out ? made[click.number] : click.number;
                if (rules.economy.fix_lost_refit_officer) {
                    release(ship);
                } else {
                    st.ships.w8(ship, kShipMode, kShipModeFree);
                    st.ships.w16(ship, kShipDestination, 0xFFFF);
                }
            }
        }
        if (!order.clicks.empty()) {
            for (const RefitOrder& r : lost_refits) {
                // CANCEL; one taken out by a click is free already and may be a new ship by now, and one that fell out
                // of the list stays under refit (0xB23FA looks at the two lists only).
                if (std::ranges::none_of(order.clicks, [&](const ShipClick& click) {
                        return (click.kind == ShipClick::Kind::refit_out ||
                                click.kind == ShipClick::Kind::refit_lost) &&
                               click.number == r.ship;
                    })) {
                    release(r.ship);
                }
            }
            for (const int ship : released) {
                // In a damaged save the list can name a record that was free: a new ship may have it by now.
                if (std::ranges::find(made, ship) == made.end()) {
                    release(ship);
                }
            }
        }
        for (std::size_t k = 0; k < items.size(); ++k) {
            if (is_new_ship(items[k])) {
                items[k] = code_of(make(items[k], kept[k]));
            }
        }
        // Inside the block: the design routines keep a pointer to `texts`.
        std::ranges::for_each(refits, apply_refit);
    }
    for (int k = 0; k < kQueueSlots; ++k) {
        const std::size_t i = static_cast<std::size_t>(k);
        st.colonies.w16(c, cQueue0 + 2 * k, i < items.size() ? items[i] : kQueueEmpty);
    }
    st.colonies.w8(c, cAutobuild, order.autobuild ? 1 : 0);
    ai.colony_calculation(c);
    ts.num_ships = st.num_ships;  // new ship records may have raised the count
    OPENMOO2_LOG_DEBUG("sim", "colony {}: queue [{}] automatic={}, released ships [{}]", c, queue_text(items),
                       order.autobuild, joined(released));
    return {.refusal = CommandRefusal::none,
            .message = std::format("colony {}: queue set ({} items, {} new ships, automatic build {})", c, items.size(),
                                   new_ships, order.autobuild ? "on" : "off"),
            .bc = 0,
            .production = 0};
}

// BUY: the treasury pays the rest of the first item at once; its production waits in the colony's carry word.
CommandResult buy_production(EconomyState& st, const TurnRules& rules, PlayerId player, const BuyProduction& order) {
    const int c = order.colony;
    if (CommandResult r = check_colony(st, player, c); !r.ok()) {
        return r;
    }
    Economy economy(st, rules.economy);
    // With the rule the production left over from an item that is gone is no purchase of this one: it counts like its
    // progress, and the player pays for the rest (#1180).
    const int left_over = rules.small.fix_bought_item_locked ? economy.left_over_production(c) : 0;
    if (st.colonies.u16(c, cCarry) != 0 && left_over == 0) {
        return refuse(CommandRefusal::already_bought, std::format("colony {}: already bought this turn ({} production)",
                                                                  c, st.colonies.u16(c, cCarry)));
    }
    const int star = st.planets.u8(st.colonies.i16(c, cPlanet), 2);
    if (st.stars.mask_has(star, kStarBlockade, player)) {
        return refuse(CommandRefusal::blockaded, std::format("colony {}: star {} is blockaded", c, star));
    }
    const int q = st.colonies.i16(c, cQueue0);
    const int done = st.colonies.i16(c, cProgress) + left_over;
    const int to_buy = q == kQueueTradeGoods || q == kQueueHousing ? 0 : economy.cost_to_buy(c, q, done);
    if (to_buy <= 0) {
        return refuse(CommandRefusal::not_buyable, std::format("colony {}: item {} cannot be bought", c, q));
    }
    const auto treasury = static_cast<std::int32_t>(st.players.u32(player, pTreasury));
    if (to_buy > treasury) {
        return refuse(
            CommandRefusal::cannot_afford,
            std::format("colony {}: buying item {} costs {} BC, the treasury holds {}", c, q, to_buy, treasury),
            to_buy - treasury);
    }
    const int cost = s16(economy.item_cost(c, q));
    const int bought = s16(cost - done);
    st.players.w32(player, pTreasury, static_cast<std::int64_t>(treasury) - to_buy);
    st.colonies.w16(c, cCarry, left_over + bought);
    Ai(st, rules.economy, rules.ai).colony_calculation(c);
    OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {}: bought {} production of item {} for {} of {} BC", c, player,
                       bought, q, to_buy, treasury);
    return {.refusal = CommandRefusal::none,
            .message = std::format("colony {}: bought {} production of item {} for {} BC", c, bought, q, to_buy),
            .bc = to_buy,
            .production = bought};
}

// ---- colony jobs (docs/re/colony-jobs.md) ----

// A colonist is picked up with all identical ones behind it and dropped on a job; what cannot work there stays.
CommandResult move_colonists(EconomyState& st, const TurnRules& rules, PlayerId player, const MoveColonists& o) {
    if (CommandResult r = check_colony(st, player, o.colony); !r.ok()) {
        return r;
    }
    const int c = o.colony;
    const int count = st.colonies.u8(c, cPops);
    if (o.job > 2) {
        return refuse(CommandRefusal::bad_pop, std::format("colony {}: job {} is not 0 (farmers), 1 (workers) or "
                                                           "2 (scientists)",
                                                           c, o.job));
    }
    if (o.pop >= count) {
        return refuse(CommandRefusal::bad_pop,
                      std::format("colony {}: colonist {} does not exist ({} colonists)", c, o.pop, count));
    }
    const auto word = [&](int k) { return st.colonies.u32(c, cPopList + 4 * k); };
    const std::uint32_t picked = word(o.pop);
    if (EmpireLayout::kind_of(picked) == layout_of(st.players).native()) {
        return refuse(CommandRefusal::pop_locked,
                      std::format("colony {}: colonist {} is of a kind that cannot be moved", c, o.pop));
    }
    std::vector<std::uint32_t> before;
    for (int k = 0; k < count; ++k) {
        before.push_back(word(k));
        // Pick up: the colonist and every identical colonist after it stop working.
        if (k >= o.pop && pops_identical(picked, before.back())) {
            st.colonies.w32(c, cPopList + 4 * k, before.back() & ~kPopEmployed);
        }
    }
    // Drop: every idle colonist of the colony (also ones that were idle before) goes to the job.
    int taken = 0;
    CommandResult stopped;
    for (int k = 0; k < count; ++k) {
        std::uint32_t pop = word(k);
        if ((pop & kPopEmployed) != 0) {
            continue;
        }
        if (stopped.ok() && pop_job(pop) != o.job) {
            stopped = check_new_job(layout_of(st.players), st.colonies, c, k, o.job);
            if (stopped.ok()) {
                pop = (pop & ~(3U << 7)) | (static_cast<std::uint32_t>(o.job) << 7);
            }
        }
        taken += stopped.ok() ? 1 : 0;
        st.colonies.w32(c, cPopList + 4 * k, pop | kPopEmployed);
    }
    if (taken == 0) {
        for (int k = 0; k < count; ++k) {
            st.colonies.w32(c, cPopList + 4 * k, before[static_cast<std::size_t>(k)]);
        }
        return stopped;
    }
    Ai(st, rules.economy, rules.ai).colony_calculation(c);
    OPENMOO2_LOG_DEBUG("sim", "colony {}: {} colonists from colonist {} on to job {} (stopped: {})", c, taken, o.pop,
                       o.job, to_string(stopped.refusal));
    return {.refusal = CommandRefusal::none,
            .message = std::format("colony {}: {} colonist(s) now work as job {}{}{}", c, taken, o.job,
                                   stopped.ok() ? "" : "; ", stopped.message),
            .rest = stopped.refusal};
}

// ---- research choice (docs/re/research.md 4.1) ----

constexpr int kPlayerResearchField = 0x321;
constexpr int kPlayerResearchApp = 0x322;
constexpr int kPlayerResearchPending = 0x30;

// The research box's choice: the field and application must be among the ones offered now.
CommandResult choose_research(TurnState& ts, const TurnRules& rules, PlayerId player, const ChooseResearch& o) {
    if (static_cast<int>(player) >= ts.num_players || ts.players.u8(player, kEliminated) != 0) {
        return refuse(CommandRefusal::unknown_player,
                      std::format("empire {} is not in the game ({} empires)", player, ts.num_players));
    }
    // The research routines work on their own shell, which borrows the player records.
    ResearchState& rs = ts.research_shell;
    std::swap(rs.players, ts.players);
    rs.num_players = ts.num_players;
    rs.options = ts.options;
    const int old_field = rs.players.u8(player, kPlayerResearchField);
    // The box lists the research target's own field too: its list is built with the target set to 0.
    rs.players.w8(player, kPlayerResearchField, 0);
    const auto choices = Research(rs, rules.research).human_choices(player);
    rs.players.w8(player, kPlayerResearchField, old_field);
    CommandResult result;
    if (!choices) {
        result = refuse(CommandRefusal::bad_field, "the research chains do not end: no list can be built");
    } else {
        const auto hit =
            std::ranges::find_if(*choices, [&](const Research::HumanChoice& h) { return h.field == o.field; });
        if (hit == choices->end()) {
            result = refuse(CommandRefusal::bad_field,
                            std::format("research field {} is not offered to empire {} now", o.field, player));
        } else if (std::ranges::find(hit->apps, static_cast<int>(o.app)) == hit->apps.end()) {
            result = refuse(CommandRefusal::bad_app,
                            std::format("application {} is not offered by research field {}", o.app, o.field));
        } else {
            rs.players.w8(player, kPlayerResearchField, o.field);
            rs.players.w8(player, kPlayerResearchApp, o.app);
            // The original clears the breakthrough flag when it shows the choice; here the choice itself answers it.
            rs.players.w8(player, kPlayerResearchPending, 0);
            OPENMOO2_LOG_DEBUG("sim", "empire {}: research target field {} application {} (before: field {})", player,
                               o.field, o.app, old_field);
            result = {.refusal = CommandRefusal::none,
                      .message = std::format("empire {}: research target is field {}, application {}", player, o.field,
                                             o.app)};
        }
    }
    std::swap(rs.players, ts.players);
    return result;
}

// ---- move orders (docs/re/fleet-movement.md "The trip planner and the move order") ----

constexpr int kShipColoniseWord = 0x1C;  // planet number of a colonise order
constexpr int kShipColoniseFlag = 0x24;  // 1 = the ship has a colonise order
constexpr int kShipKindColony = 1;
constexpr int kShipKindOutpost = 4;

// Why the trip planner refused, from its result bytes.
std::string trip_reason(const std::array<std::uint8_t, kTripSize>& trip) {
    if (trip[mov::kTrRefused] != 0) {
        return "the hyperspace flux forbids moves to stars";
    }
    if (trip[mov::kTrOutOfRange] != 0) {
        return std::format("the star is out of supply range by {} parsecs", trip[mov::kTrRangeGap]);
    }
    if (trip[mov::kTrBlocked] != 0) {
        return "a black hole blocks the lane";
    }
    if (trip[mov::kTrNoDrive] != 0) {
        return "the empire has no drive";
    }
    return "the trip planner finds no trip";
}

// The move order of a fleet, optionally with the planet a colony or outpost ship is to settle there.
CommandResult move_ships(TurnState& ts, const TurnRules& rules, PlayerId player, const MoveShips& o) {
    if (static_cast<int>(player) >= ts.num_players || ts.players.u8(player, kEliminated) != 0) {
        return refuse(CommandRefusal::unknown_player,
                      std::format("empire {} is not in the game ({} empires)", player, ts.num_players));
    }
    if (o.ships.empty()) {
        return refuse(CommandRefusal::no_ships, "the ship list is empty");
    }
    if (o.star >= ts.num_stars) {
        return refuse(CommandRefusal::bad_star, std::format("star {} does not exist ({} stars)", o.star, ts.num_stars));
    }
    // Every ship must be the empire's, take orders, and be at the same place as the others.
    std::vector<int> ships;
    for (const std::uint16_t slot : o.ships) {
        if (slot >= ts.num_ships || ts.ships.u8(slot, mov::kShMode) == mov::kModeFree) {
            return refuse(CommandRefusal::bad_ship, std::format("ship slot {} holds no ship", slot));
        }
        if (ts.ships.u8(slot, mov::kShOwner) != player) {
            return refuse(CommandRefusal::bad_ship, std::format("ship {} belongs to empire {}, not to empire {}", slot,
                                                                ts.ships.u8(slot, mov::kShOwner), player));
        }
        const int mode = ts.ships.u8(slot, mov::kShMode);
        if (mode > 2) {
            return refuse(CommandRefusal::bad_ship,
                          std::format("ship {} is in mode {} and cannot be ordered", slot, mode));
        }
        if (!ship_takes_orders(ts, slot)) {
            return refuse(CommandRefusal::bad_ship,
                          std::format("ship {} is between two stars and out of reach of orders", slot));
        }
        if (std::ranges::find(ships, static_cast<int>(slot)) != ships.end()) {
            return refuse(CommandRefusal::bad_ship, std::format("ship {} is listed twice", slot));
        }
        if (!ships.empty() && (ts.ships.u16(slot, mov::kShX) != ts.ships.u16(ships.front(), mov::kShX) ||
                               ts.ships.u16(slot, mov::kShY) != ts.ships.u16(ships.front(), mov::kShY))) {
            return refuse(
                CommandRefusal::bad_ship,
                std::format("ship {} is not where ship {} is: a fleet moves from one place", slot, ships.front()));
        }
        ships.push_back(slot);
    }
    if (o.colonise_planet >= 0) {
        const int planet = o.colonise_planet;
        const int kind = ts.ships.u8(ships.front(), mov::kShKind);
        if (ships.size() != 1 || (kind != kShipKindColony && kind != kShipKindOutpost)) {
            return refuse(CommandRefusal::bad_ship, "a colonise order goes to one colony or outpost ship");
        }
        if (planet >= ts.num_planets || ts.planets.u8(planet, 2) != o.star ||
            ts.planets.u8(planet, kPlanetKind) != kPlanetKindPlanet) {
            return refuse(CommandRefusal::bad_planet,
                          std::format("planet {} is not a planet of star {}", planet, o.star));
        }
    }
    // The planner and the order work on the movement port's tables, which are borrowed for this command.
    MovementState& m = ts.movement_shell;
    m.num_ships = ts.num_ships;
    m.num_stars = ts.num_stars;
    m.num_players = ts.num_players;
    m.num_colonies = ts.num_colonies;
    m.game_mode = ts.game_mode;
    update_flux_state(ts);
    m.restrict_mode = ts.diplomacy.flux_state;
    m.moved = ts.interesting;
    std::swap(m.players, ts.players);
    std::swap(m.ships, ts.ships);
    std::swap(m.leaders, ts.leaders);
    std::swap(m.colonies, ts.colonies);
    std::swap(m.planets, ts.planets);
    m.take_stars(ts.stars);
    CommandResult result;
    {
        Movement mv(m, rules.movement, rules.leaders);
        const auto trip = mv.plan_trip(ships, o.star);
        if (!trip) {
            result = refuse(CommandRefusal::trip_refused, "the trip planner does not end for this trip");
        } else if ((*trip)[mov::kTrOk] == 0) {
            result = refuse(CommandRefusal::trip_refused, std::format("ships {} cannot go to star {}: {}",
                                                                      ships.front(), o.star, trip_reason(*trip)));
        } else {
            mv.set_destination(ships, o.star, *trip);
            if (o.colonise_planet >= 0) {
                m.ships.w16(ships.front(), kShipColoniseWord, o.colonise_planet);
                m.ships.w16(ships.front(), kShipColoniseFlag, 1);
            } else {
                cmd::clear_colonise_orders(m, ships);
            }
            OPENMOO2_LOG_DEBUG("sim", "empire {}: {} ships from {} ordered to star {}, {} turns, colonise planet {}",
                               player, ships.size(), ships.front(), o.star, (*trip)[mov::kTrEta], o.colonise_planet);
            result = {.refusal = CommandRefusal::none,
                      .message = std::format("{} ship(s) ordered to star {}, {} turn(s)", ships.size(), o.star,
                                             (*trip)[mov::kTrEta]),
                      .bc = 0,
                      .production = (*trip)[mov::kTrEta]};
        }
    }
    std::swap(m.players, ts.players);
    std::swap(m.ships, ts.ships);
    std::swap(m.leaders, ts.leaders);
    std::swap(m.colonies, ts.colonies);
    std::swap(m.planets, ts.planets);
    m.effects.clear();
    return result;
}

// ---- the star name prompt (docs/re/colonise-question.md) ----

constexpr int kStarName = 0x00;   // 15 bytes, NUL terminated
constexpr int kStarOrbit = 0x4A;  // five s16 planet numbers, -1 = empty orbit

// The name prompt of a star with the empire's only colony.
CommandResult name_star(TurnState& ts, PlayerId player, const NameStar& o) {
    if (static_cast<int>(player) >= ts.num_players || ts.players.u8(player, kEliminated) != 0) {
        return refuse(CommandRefusal::unknown_player,
                      std::format("empire {} is not in the game ({} empires)", player, ts.num_players));
    }
    if (o.star >= ts.num_stars) {
        return refuse(CommandRefusal::bad_star, std::format("star {} does not exist ({} stars)", o.star, ts.num_stars));
    }
    // The original's condition (landing scene): exactly one colonised body at the star, and it is the empire's.
    int colonised = 0;
    bool own = false;
    for (int k = 0; k < 5; ++k) {
        const int planet = ts.stars.i16(o.star, kStarOrbit + 2 * k);
        if (planet < 0 || planet >= ts.planets.count()) {
            continue;
        }
        const int colony = ts.planets.i16(planet, 0);
        if (colony >= 0) {
            ++colonised;
            own = own || ts.colonies.i8(colony, 0) == static_cast<int>(player);
        }
    }
    if (colonised != 1 || !own) {
        return refuse(CommandRefusal::not_allowed,
                      std::format("star {} has {} colonised bodies, {} of the empire {}: it may not be named", o.star,
                                  colonised, own ? "one" : "none", player));
    }
    // Spaces at both ends go; only what the fonts can draw, up to the field's length, is stored. Above 126 stand
    // letters of a game that went on with data of another language (#2149); the original's own field takes none.
    const std::size_t first = o.name.find_first_not_of(' ');
    const std::size_t last = o.name.find_last_not_of(' ');
    const std::string name = first == std::string::npos ? std::string{} : o.name.substr(first, last - first + 1);
    const bool printable = std::ranges::all_of(name, [](unsigned char c) { return c >= 32 && c != 127; });
    if (name.empty() || name.size() > kStarNameMax || !printable) {
        return refuse(CommandRefusal::bad_name,
                      std::format("the star name \"{}\" is empty, longer than {} characters or holds a control "
                                  "character",
                                  o.name, kStarNameMax));
    }
    for (int k = 0; k <= static_cast<int>(kStarNameMax); ++k) {
        ts.stars.w8(
            o.star, kStarName + k,
            k < static_cast<int>(name.size()) ? static_cast<unsigned char>(name[static_cast<std::size_t>(k)]) : 0);
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {}: star {} got a name of {} characters", player, o.star, name.size());
    return {.refusal = CommandRefusal::none,
            .message = std::format("star {} is named \"{}\"", o.star, name),
            .bc = 0,
            .production = 0};
}

}  // namespace

bool build_screen_makes_design(const TurnState& state, const TurnRules& rules, PlayerId player) {
    return makes_design(state, state.players, rules, player);
}

bool ship_takes_orders(const TurnState& ts, int ship) {
    constexpr int kAnywhere = 0x5B;  // technology numbers
    constexpr int kNear = 0xB0;
    constexpr int kVeryNear = 0xB4;
    constexpr int kStarNear = 0x3C;  // star bytes: empires with a base that has the technology
    constexpr int kStarVeryNear = 0x3B;
    constexpr int kKnown = 3;
    constexpr int kNearParsecs = 5;
    constexpr int kVeryNearParsecs = 2;
    const int mode = ts.ships.u8(ship, mov::kShMode);
    const int owner = ts.ships.u8(ship, mov::kShOwner);
    if (owner >= ts.num_players || mode > 2) {
        return false;
    }
    if (mode != 1) {
        return true;
    }
    const auto knows = [&](int tech) { return ts.players.u8(owner, mov::kPlTech + tech) == kKnown; };
    if (knows(kAnywhere)) {
        return true;
    }
    if (!knows(kNear) && !knows(kVeryNear)) {
        return false;
    }
    const int mask = 1 << owner;
    // A ship in flight: only near a star whose base can reach it (5 or 2 parsecs).
    for (int star = 0; star < ts.num_stars; ++star) {
        const int away = Movement::parsecs_between(ts.stars.i16(star, mov::kStX), ts.stars.i16(star, mov::kStY),
                                                   ts.ships.i16(ship, mov::kShX), ts.ships.i16(ship, mov::kShY));
        if ((away <= kNearParsecs && (ts.stars.mask(star, kStarNear) & mask) != 0) ||
            (away <= kVeryNearParsecs && (ts.stars.mask(star, kStarVeryNear) & mask) != 0)) {
            return true;
        }
    }
    return false;
}

namespace {

// The plans of a move to `count` stars from number `first` on; none when the ships do not exist or take no orders.
std::vector<std::optional<MovePlan>> plans_to(TurnState& ts, const TurnRules& rules, PlayerId player,
                                              const std::vector<std::uint16_t>& slots, int first, int count) {
    if (static_cast<int>(player) >= ts.num_players || slots.empty() || first + count > ts.num_stars) {
        return {};
    }
    std::vector<int> ships;
    for (const std::uint16_t slot : slots) {
        if (slot >= ts.num_ships || ts.ships.u8(slot, mov::kShOwner) != player || !ship_takes_orders(ts, slot)) {
            return {};
        }
        ships.push_back(slot);
    }
    MovementState& m = ts.movement_shell;
    m.num_ships = ts.num_ships;
    m.num_stars = ts.num_stars;
    m.num_players = ts.num_players;
    m.num_colonies = ts.num_colonies;
    m.game_mode = ts.game_mode;
    update_flux_state(ts);
    m.restrict_mode = ts.diplomacy.flux_state;
    m.moved = ts.interesting;
    std::swap(m.players, ts.players);
    std::swap(m.ships, ts.ships);
    std::swap(m.leaders, ts.leaders);
    std::swap(m.colonies, ts.colonies);
    std::swap(m.planets, ts.planets);
    m.take_stars(ts.stars);
    std::vector<std::optional<MovePlan>> plans(static_cast<std::size_t>(count));
    for (int k = 0; k < count; ++k) {
        const Movement mv(m, rules.movement, rules.leaders);
        if (const auto trip = mv.plan_trip(ships, first + k)) {
            const auto& t = *trip;
            plans[static_cast<std::size_t>(k)] = MovePlan{.ok = t[mov::kTrOk] != 0,
                                                          .eta = t[mov::kTrEta],
                                                          .blocked = t[mov::kTrBlocked] != 0,
                                                          .no_drive = t[mov::kTrNoDrive] != 0,
                                                          .out_of_range = t[mov::kTrOutOfRange] != 0,
                                                          .range_gap = t[mov::kTrRangeGap],
                                                          .refused = t[mov::kTrRefused] != 0};
        }
    }
    std::swap(m.players, ts.players);
    std::swap(m.ships, ts.ships);
    std::swap(m.leaders, ts.leaders);
    std::swap(m.colonies, ts.colonies);
    std::swap(m.planets, ts.planets);
    m.effects.clear();
    return plans;
}

}  // namespace

std::optional<MovePlan> plan_move(TurnState& ts, const TurnRules& rules, PlayerId player,
                                  const std::vector<std::uint16_t>& slots, std::uint8_t star) {
    const auto plans = plans_to(ts, rules, player, slots, star, 1);
    return plans.empty() ? std::nullopt : plans.front();
}

std::vector<std::optional<MovePlan>> plan_moves(TurnState& ts, const TurnRules& rules, PlayerId player,
                                                const std::vector<std::uint16_t>& slots) {
    return plans_to(ts, rules, player, slots, 0, ts.num_stars);
}

namespace {
// Notes what the person answers to a question of a mod. Nothing of the game is looked at but who he is.
CommandResult answer_mod(TurnState& state, PlayerId player, const AnswerMod& o) {
    constexpr int kControl = 0x28, kPerson = 100;
    if (player >= state.num_players || state.players.u8(player, kEliminated) != 0 ||
        state.players.u8(player, kControl) != kPerson) {
        return refuse(CommandRefusal::unknown_player, std::format("empire {}: no person plays it", player));
    }
    const auto asks = [&](const ModQuestion& q) {
        return q.script == o.script && q.empire == player && q.turn == o.turn;
    };
    const auto question = std::ranges::find_if(state.mod_questions, asks);
    if (question == state.mod_questions.end()) {
        return refuse(CommandRefusal::not_possible,
                      std::format("script {} has no question to empire {} in turn {}", o.script, player, o.turn));
    }
    if (question->given) {
        return refuse(CommandRefusal::not_possible,
                      std::format("the question of script {} in turn {} has its answer", o.script, o.turn));
    }
    if (o.answer >= question->answers) {
        return refuse(CommandRefusal::not_possible,
                      std::format("the question of script {} has {} answers, not number {}", o.script,
                                  question->answers, o.answer + 1));
    }
    question->given = o.answer;
    return {.message = std::format("empire {}: answer {} of {} to script {}", player, o.answer + 1, question->answers,
                                   o.script)};
}

// Hands the order to its own function.
CommandResult carry_out(TurnState& state, const TurnRules& rules, const Command& command) {
    // Orders with text the player typed (star and design names) are logged without it.
    OPENMOO2_LOG_DEBUG("sim", "turn {}: order {}: [{}]", turn_text(state.stardate), order_words(command),
                       command_log_text(command));
    if (!layout_of(state.players).empire(command.player)) {  // the text form takes the most empires a game can have
        return refuse(CommandRefusal::unknown_player, std::format("empire {} is not one of the {} of this game",
                                                                  command.player, layout_of(state.players).slots));
    }
    // Orders with their own file or their own tables first; the rest work on the economy shell.
    if (const auto* research = std::get_if<ChooseResearch>(&command.order)) {
        return choose_research(state, rules, command.player, *research);
    }
    if (const auto* move = std::get_if<MoveShips>(&command.order)) {
        return move_ships(state, rules, command.player, *move);
    }
    if (const auto* colonise = std::get_if<ColoniseShip>(&command.order)) {
        return apply_colonise_command(state, rules, command.player, *colonise);
    }
    if (const auto* settle = std::get_if<SettleStar>(&command.order)) {
        return apply_colonise_command(state, rules, command.player, *settle);
    }
    if (const auto* by_ship = std::get_if<FoundByShip>(&command.order)) {
        return apply_colonise_command(state, rules, command.player, *by_ship);
    }
    if (const auto* send = std::get_if<SendColonists>(&command.order)) {
        return send_colonists(state, rules, command.player, *send);
    }
    if (const auto* naming = std::get_if<NameStar>(&command.order)) {
        return name_star(state, command.player, *naming);
    }
    if (const auto* leaders = std::get_if<LeaderOrders>(&command.order)) {
        return apply_leader_orders(state, rules, command.player, *leaders);
    }
    if (const auto* offer = std::get_if<AnswerLeaderOffer>(&command.order)) {
        return apply_leader_answer(state, rules, command.player, *offer);
    }
    if (const auto* design = std::get_if<StoreDesign>(&command.order)) {
        return cmd::store_design_order(state, rules, command.player, *design);
    }
    if (const auto* picks = std::get_if<ChoosePicksAgain>(&command.order)) {
        return apply_picks_again(state, rules, command.player, *picks);
    }
    if (const auto* read = std::get_if<ReadReport>(&command.order)) {
        return apply_read_report(state, rules, command.player, *read);
    }
    if (const auto* leaves = std::get_if<LeaveGame>(&command.order)) {
        constexpr int kControl = 0x28, kPerson = 100;
        const int empire = command.player;
        if (empire >= state.num_players || state.players.u8(empire, kEliminated) != 0 ||
            state.players.u8(empire, kControl) != kPerson) {
            return {.refusal = CommandRefusal::unknown_player,
                    .message = std::format("empire {}: no person plays it", empire)};
        }
        person_leaves(state, rules, empire, *leaves);
        return {.message = std::format("empire {}: {}", empire,
                                       leaves->to_computer ? "a computer player goes on" : "it leaves the game")};
    }
    if (const auto* answer = std::get_if<AnswerEmpire>(&command.order)) {
        return apply_empire_answer(state, rules, command.player, *answer);
    }
    if (is_diplomacy_order(command)) {
        return apply_diplomacy_command(state, rules, command);
    }
    if (is_empire_order(command)) {
        return apply_empire_command(state, rules, command);
    }
    if (is_fleet_order(command)) {
        return apply_fleet_command(state, rules, command);
    }
    EconomyLoan loan(state);
    EconomyState& st = state.economy_shell;
    // A refused order must leave no trace: the checks run before the first write, so only the counts the loan set
    // could differ, and those are not written back.
    return std::visit(
        [&](const auto& order) -> CommandResult {
            using T = std::decay_t<decltype(order)>;
            if constexpr (std::is_same_v<T, SetBuildQueue>) {
                return set_build_queue(state, rules, command.player, order);
            } else if constexpr (std::is_same_v<T, BuyProduction>) {
                return buy_production(st, rules, command.player, order);
            } else if constexpr (std::is_same_v<T, OpenBuildScreen>) {
                return open_build_screen_order(state, rules, command.player, order.seed_colony);
            } else if constexpr (std::is_same_v<T, SeeColoniesList>) {
                return {.message = std::format("empire {}: the colonies list was opened", command.player)};
            } else if constexpr (std::is_same_v<T, LeaveGame>) {
                return {.refusal = CommandRefusal::unsupported, .message = "handled above"};
            } else if constexpr (std::is_same_v<T, MoveColonists>) {
                return move_colonists(st, rules, command.player, order);
            } else if constexpr (std::is_same_v<T, SellBuilding>) {
                CommandResult checked = check_colony(st, command.player, order.colony);
                return checked.ok() ? sell_building(state, st, rules, command.player, order) : checked;
            } else if constexpr (std::is_same_v<T, TreatConquered>) {
                CommandResult checked = check_colony(st, command.player, order.colony);
                return checked.ok() ? treat_conquered(st, rules, command.player, order) : checked;
            } else {
                return refuse(CommandRefusal::unsupported, "order handled before the economy loan");
            }
        },
        command.order);
}
}  // namespace

CommandResult apply_command(TurnState& state, const TurnRules& rules, const Command& command) {
    if (const auto* answer = std::get_if<AnswerMod>(&command.order)) {
        return answer_mod(state, command.player, *answer);  // no order of the game: nothing of it moves
    }
    CommandResult result = carry_out(state, rules, command);
    // A ship that an order used up leaves the group of its campaign (campaign_marks.hpp).
    tidy_ship_marks(state);
    // Any order can part a fleet and its pilot: the turns shown are those the ships need from now on (#1434).
    if (result.ok() && rules.leaders.fix_navigator_at_once) {
        if (const std::string error =
                run_movement_routine(state, rules, [](Movement& movement) { movement.follow_pilots(); });
            !error.empty()) {
            OPENMOO2_LOG_WARN("sim", "order {}: the navigators of the fleets under way: {}", order_words(command),
                              error);
        }
    }
    return result;
}

// Short name of a refusal, for messages and logs.
std::string_view to_string(CommandRefusal refusal) noexcept {
    switch (refusal) {
        case CommandRefusal::none:
            return "none";
        case CommandRefusal::unknown_player:
            return "unknown-player";
        case CommandRefusal::unknown_colony:
            return "unknown-colony";
        case CommandRefusal::not_owner:
            return "not-owner";
        case CommandRefusal::outpost:
            return "outpost";
        case CommandRefusal::bad_item:
            return "bad-item";
        case CommandRefusal::item_not_available:
            return "item-not-available";
        case CommandRefusal::duplicate_item:
            return "duplicate-item";
        case CommandRefusal::ship_not_queued:
            return "ship-not-queued";
        case CommandRefusal::misplaced_repeat:
            return "misplaced-repeat";
        case CommandRefusal::bought_item_locked:
            return "bought-item-locked";
        case CommandRefusal::unsupported:
            return "unsupported";
        case CommandRefusal::already_bought:
            return "already-bought";
        case CommandRefusal::blockaded:
            return "blockaded";
        case CommandRefusal::not_buyable:
            return "not-buyable";
        case CommandRefusal::cannot_afford:
            return "cannot-afford";
        case CommandRefusal::bad_pop:
            return "bad-pop";
        case CommandRefusal::pop_locked:
            return "pop-locked";
        case CommandRefusal::no_food_here:
            return "no-food-here";
        case CommandRefusal::job_full:
            return "job-full";
        case CommandRefusal::already_sold:
            return "already-sold";
        case CommandRefusal::cannot_settle:
            return "cannot-settle";
        case CommandRefusal::bad_field:
            return "bad-field";
        case CommandRefusal::bad_app:
            return "bad-app";
        case CommandRefusal::no_ships:
            return "no-ships";
        case CommandRefusal::bad_ship:
            return "bad-ship";
        case CommandRefusal::bad_star:
            return "bad-star";
        case CommandRefusal::trip_refused:
            return "trip-refused";
        case CommandRefusal::bad_planet:
            return "bad-planet";
        case CommandRefusal::no_free_ship:
            return "no-free-ship";
        case CommandRefusal::no_free_colony:
            return "no-free-colony";
        case CommandRefusal::bad_refit:
            return "bad-refit";
        case CommandRefusal::no_contact:
            return "no-contact";
        case CommandRefusal::will_not_talk:
            return "will-not-talk";
        case CommandRefusal::not_possible:
            return "not-possible";
        case CommandRefusal::bad_proposal:
            return "bad-proposal";
        case CommandRefusal::not_allowed:
            return "not-allowed";
        case CommandRefusal::bad_leader:
            return "bad-leader";
        case CommandRefusal::bad_name:
            return "bad-name";
        case CommandRefusal::bad_tax_rate:
            return "bad-tax-rate";
        case CommandRefusal::bad_freighters:
            return "bad-freighters";
        case CommandRefusal::bad_design:
            return "bad-design";
        case CommandRefusal::bad_picks:
            return "bad-picks";
        case CommandRefusal::bad_spies:
            return "bad-spies";
    }
    return "?";
}

// The text form of an order (save journal, tests); parse_command reads it back.
std::string to_text(const Command& command) {
    if (command.consent) {
        Command plain = command;
        plain.consent.reset();
        return (*command.consent ? "agreed " : "declined ") + to_text(plain);
    }
    if (is_fleet_order(command)) {
        return fleet_order_text(command);
    }
    return std::visit(
        [&](const auto& order) -> std::string {
            using T = std::decay_t<decltype(order)>;
            if constexpr (std::is_same_v<T, SetBuildQueue>) {
                std::string out =
                    std::format("build-queue {} {} {}", command.player, order.colony, order.autobuild ? 1 : 0);
                for (const std::int16_t q : order.items) {
                    out += std::format(" {}", q);
                }
                for (const ShipClick& click : order.clicks) {
                    if (click.kind == ShipClick::Kind::made) {
                        out += std::format(" ship-new {} {} {}", click.item, click.place,
                                           click.design ? record_to_text(*click.design) : "-");
                    } else {
                        out += std::format(" {} {} 0 0",
                                           click.kind == ShipClick::Kind::out         ? "ship-out"
                                           : click.kind == ShipClick::Kind::refit_out ? "refit-out"
                                                                                      : "refit-lost",
                                           click.number);
                    }
                }
                for (const KeptDesign& k : order.kept) {
                    out += std::format(" ship-kept {} 0 {}", k.item, record_to_text(k.design));
                }
                for (const RefitOrder& r : order.refits) {
                    if (r.kept && !r.design) {
                        out += std::format(" refit-kept {} {} {}", r.ship, r.officer_to_pool ? 1 : 0,
                                           record_to_text(*r.kept));
                        continue;
                    }
                    if (r.design) {
                        out += std::format(" refit-design {} {} {}", r.ship, r.officer_to_pool ? 1 : 0,
                                           design_to_text(*r.design));
                        continue;
                    }
                    out += std::format(" refit {} {} {}", r.ship, r.design_slot, r.officer_to_pool ? 1 : 0);
                }
                return out;
            } else if constexpr (std::is_same_v<T, BuyProduction>) {
                return std::format("buy {} {}", command.player, order.colony);
            } else if constexpr (std::is_same_v<T, MoveColonists>) {
                return std::format("jobs {} {} {} {}", command.player, order.colony, order.pop, order.job);
            } else if constexpr (std::is_same_v<T, SellBuilding>) {
                return std::format("sell {} {} {}", command.player, order.colony, order.building);
            } else if constexpr (std::is_same_v<T, TreatConquered>) {
                return std::format("conquered {} {} {}", command.player, order.colony, order.annihilate ? 1 : 0);
            } else if constexpr (std::is_same_v<T, SendColonists>) {
                return std::format("send {} {} {} {} {} {}", command.player, order.from, order.pop, order.to, order.job,
                                   order.count);
            } else if constexpr (std::is_same_v<T, ChooseResearch>) {
                return std::format("research {} {} {}", command.player, order.field, order.app);
            } else if constexpr (std::is_same_v<T, ProposeTreaty>) {
                return std::format(
                    "propose {} {} {} {}{}", command.player, order.other, order.kind, order.accept_counter ? 1 : 0,
                    order.pay_kind == 0 ? std::string{} : std::format(" {} {}", order.pay_kind, order.pay_value));
            } else if constexpr (std::is_same_v<T, BreakTreaty>) {
                return std::format("break {} {} {}", command.player, order.other, order.which);
            } else if constexpr (std::is_same_v<T, DeclareWar>) {
                return std::format("war {} {} {}", command.player, order.other, order.at_once ? 1 : 0);
            } else if constexpr (std::is_same_v<T, Surrender>) {
                return std::format("surrender {} {}", command.player, order.other);
            } else if constexpr (std::is_same_v<T, ToggleIgnore>) {
                return std::format("ignore {} {}", command.player, order.other);
            } else if constexpr (std::is_same_v<T, ColoniseShip>) {
                return std::format("colonise {} {} {}", command.player, order.ship, order.accept ? 1 : 0);
            } else if constexpr (std::is_same_v<T, SettleStar>) {
                return std::format("settle {} {} {}", command.player, order.star, order.planet);
            } else if constexpr (std::is_same_v<T, FoundByShip>) {
                return std::format("found {} {} {}", command.player, order.ship, order.planet);
            } else if constexpr (std::is_same_v<T, NameStar>) {
                // A journal holds printable ASCII only: a name with a letter above it goes as the name of a ship does.
                // So does one with a blank at an end, which the plain form would lose.
                const bool plain =
                    std::ranges::all_of(order.name, [](unsigned char c) { return c >= 0x20 && c <= 0x7E; }) &&
                    !order.name.starts_with(' ') && !order.name.ends_with(' ');
                return plain ? std::format("name-star {} {} {}", command.player, order.star, order.name)
                             : std::format("name-star-signs {} {} {}", command.player, order.star,
                                           name_to_text(order.name));
            } else if constexpr (std::is_same_v<T, SetTaxRate>) {
                return std::format("tax {} {}", command.player, order.percent);
            } else if constexpr (std::is_same_v<T, ScrapFreighters>) {
                return std::format("scrap-freighters {} {}", command.player, order.count);
            } else if constexpr (std::is_same_v<T, StoreDesign>) {
                return std::format("{} {} {} {}", order.filled ? "design-fill" : "design", command.player, order.slot,
                                   design_to_text(order.design));
            } else if constexpr (std::is_same_v<T, ChoosePicksAgain>) {
                return picks_again_text(command.player, order);
            } else if constexpr (std::is_same_v<T, ReadReport>) {
                return std::format("read {} {} {}{}", command.player, static_cast<int>(order.kind), order.number,
                                   order.wordings != 0 ? std::format(" {}", order.wordings) : std::string{});
            } else if constexpr (std::is_same_v<T, AnswerEmpire>) {
                return std::format("answer {} {} {} {}", command.player, order.empire, order.accept ? 1 : 0,
                                   order.take);
            } else if constexpr (std::is_same_v<T, SetSpyMode>) {
                return std::format("spy-mode {} {} {}", command.player, order.other, order.mode);
            } else if constexpr (std::is_same_v<T, SendSpies>) {
                return std::format("spies {} {} {} {}", command.player, order.from, order.to, order.count);
            } else if constexpr (std::is_same_v<T, Demand>) {
                return std::format("demand {} {} {} {}", command.player, order.other, order.kind, order.target);
            } else if constexpr (std::is_same_v<T, OfferGift>) {
                return std::format("gift {} {} {} {}", command.player, order.other, order.kind, order.amount);
            } else if constexpr (std::is_same_v<T, LeaderOrders>) {
                return leader_orders_text(command.player, order);
            } else if constexpr (std::is_same_v<T, AnswerLeaderOffer>) {
                return std::format("leader-offer {} {}", command.player, order.accept ? 1 : 0);
            } else if constexpr (std::is_same_v<T, ExchangeTech>) {
                return std::format("exchange {} {} {} {}", command.player, order.other, order.give, order.take);
            } else if constexpr (std::is_same_v<T, OpenBuildScreen>) {
                return std::format("build-screen {} {}", command.player, order.seed_colony);
            } else if constexpr (std::is_same_v<T, SeeColoniesList>) {
                return std::format("colonies-list {}", command.player);
            } else if constexpr (std::is_same_v<T, AnswerMod>) {
                return std::format("mod-answer {} {} {} {}", command.player, order.script, order.turn, order.answer);
            } else if constexpr (std::is_same_v<T, LeaveGame>) {
                return order.to_computer ? std::format("leave-game {} {} {} {} {}", command.player, order.personality,
                                                       order.objective, order.class_mix, order.theme)
                                         : std::format("leave-game {}", command.player);
            } else if constexpr (std::is_same_v<T, TalkScene>) {
                return std::format("talk {} {} {}", command.player, order.other, order.opens ? 1 : 0);
            } else if constexpr (std::is_same_v<T, MoveShips>) {
                std::string out = std::format("move {} {} {}", command.player, order.star, order.colonise_planet);
                for (const std::uint16_t ship : order.ships) {
                    out += std::format(" {}", ship);
                }
                return out;
            } else {
                return {};  // the fleet orders above
            }
        },
        command.order);
}

namespace {

// The words of a command line.
std::vector<std::string_view> words_of(std::string_view text) {
    std::vector<std::string_view> words;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\r' || text[i] == '\n')) {
            ++i;
        }
        const std::size_t start = i;
        while (i < text.size() && text[i] != ' ' && text[i] != '\t' && text[i] != '\r' && text[i] != '\n') {
            ++i;
        }
        if (i > start) {
            words.push_back(text.substr(start, i - start));
        }
    }
    return words;
}

// A word as a number in lo..hi, or an error that names `what`.
Expected<std::int64_t, std::string> number(std::string_view text, std::string_view what, std::int64_t lo,
                                           std::int64_t hi) {
    std::int64_t v = 0;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), v);
    if (ec != std::errc{} || end != text.data() + text.size() || v < lo || v > hi) {
        return Unexpected<std::string>{std::format("{} \"{}\" is not a number in {}..{}", what, text, lo, hi)};
    }
    return v;
}

// parse_command without the look at the length of the order's own text.
Expected<Command, std::string> read_command(std::string_view text) {
    const auto words = words_of(text);
    if (words.empty()) {
        return Unexpected<std::string>{"empty command"};
    }
    if (auto fleet = parse_fleet_order(words)) {
        return std::move(*fleet);
    }
    const std::string_view kind = words.front();
    const auto is_answer = [](std::string_view word) { return word == "agreed" || word == "declined"; };
    if (is_answer(kind)) {
        if (words.size() > 1 && is_answer(words[1])) {
            return Unexpected<std::string>{std::format("'{} {} ...': an order has one answer", kind, words[1])};
        }
        auto plain = parse_command(text.substr(text.find(kind) + kind.size()));
        if (!plain) {
            return plain;
        }
        plain->consent = kind == "agreed";
        return plain;
    }
    if (kind == "leaders" || kind == "leader-offer") {
        return parse_leader_command(words);
    }
    if (kind == "race-picks") {
        return parse_picks_again(words);
    }
    const auto bad_count = [&](std::size_t want) {
        return Unexpected<std::string>{
            std::format("command \"{}\" needs {} words after the name, found {}", kind, want, words.size() - 1)};
    };
    Command out;
    // First the number of words of each kind, then the values.
    if (kind == "build-queue") {
        if (words.size() < 4 + kQueueSlots || (words.size() - (4 + kQueueSlots)) % 4 != 0) {
            return bad_count(3 + kQueueSlots);
        }
    } else if (kind == "buy") {
        if (words.size() != 3) {
            return bad_count(2);
        }
    } else if (kind == "jobs") {
        if (words.size() != 5) {
            return bad_count(4);
        }
    } else if (kind == "sell" || kind == "conquered") {
        if (words.size() != 4) {
            return bad_count(3);
        }
    } else if (kind == "send") {
        if (words.size() != 7) {
            return bad_count(6);
        }
    } else if (kind == "research") {
        if (words.size() != 4) {
            return bad_count(3);
        }
    } else if (kind == "move") {
        if (words.size() < 5) {
            return bad_count(4);
        }
    } else if (kind == "colonise" || kind == "design" || kind == "design-fill" || kind == "settle" || kind == "found") {
        if (words.size() != 4) {
            return bad_count(3);
        }
    } else if (kind == "read") {  // the number of wordings is optional
        if (words.size() != 4 && words.size() != 5) {
            return bad_count(3);
        }
    } else if (kind == "name-star") {
        if (words.size() < 4) {
            return bad_count(3);
        }
    } else if (kind == "name-star-signs") {
        if (words.size() != 4) {
            return bad_count(3);
        }
    } else if (kind == "propose" || kind == "demand" || kind == "gift" || kind == "exchange" || kind == "answer" ||
               kind == "spies" || kind == "mod-answer") {
        if (words.size() != 5 && !(kind == "propose" && words.size() == 7)) {  // (a human's better offer: kind, value)
            return bad_count(4);
        }
    } else if (kind == "break" || kind == "war" || kind == "spy-mode" || kind == "talk") {
        if (words.size() != 4) {
            return bad_count(3);
        }
    } else if (kind == "colonies-list") {
        if (words.size() != 2) {
            return bad_count(1);
        }
    } else if (kind == "leave-game") {
        if (words.size() != 2 && words.size() != 6) {
            return bad_count(5);
        }
    } else if (kind == "build-screen") {
        if (words.size() != 3 && words.size() != 2) {  // (without a colony: a game recorded before #1972)
            return bad_count(2);
        }
    } else if (kind == "surrender" || kind == "ignore" || kind == "tax" || kind == "scrap-freighters") {
        if (words.size() != 3) {
            return bad_count(2);
        }
    } else {
        return Unexpected<std::string>{std::format(
            "unknown command \"{}\" (known: build-queue, buy, jobs, send, sell, research, move, colonise, settle, "
            "found, name-star, name-star-signs, design, read, answer, talk, race-picks, "
            "propose, break, "
            "war, surrender, ignore, spy-mode, spies, demand, gift, exchange, tax, scrap-freighters"
            ", leaders, leader-offer, scrap, relocate, engage, unload, portal-attack, mod-answer)",
            kind)};
    }
    auto player = number(words[1], "player", 0, kMostEmpires - 1);
    if (!player) {
        return Unexpected<std::string>{player.error()};
    }
    if (kind == "tax" || kind == "scrap-freighters") {
        auto value = kind == "tax" ? number(words[2], "tax rate", 0, 255) : number(words[2], "freighters", 0, 32767);
        if (!value) {
            return Unexpected<std::string>{value.error()};
        }
        out.player = static_cast<PlayerId>(*player);
        if (kind == "tax") {
            out.order = SetTaxRate{.percent = static_cast<std::uint8_t>(*value)};
        } else {
            out.order = ScrapFreighters{.count = static_cast<std::uint16_t>(*value)};
        }
        return out;
    }
    if (kind == "demand" || kind == "gift" || kind == "exchange") {
        auto other = number(words[2], "other empire", 0, kMostEmpires - 1);
        auto second = number(words[3], kind == "exchange" ? "technology to give" : "kind", 0, 65535);
        auto third = number(words[4], kind == "demand" ? "target" : (kind == "gift" ? "amount" : "technology to take"),
                            0, 65535);
        if (!other || !second || !third) {
            return Unexpected<std::string>{!other ? other.error() : (!second ? second.error() : third.error())};
        }
        out.player = static_cast<PlayerId>(*player);
        const auto who = static_cast<std::uint8_t>(*other);
        if (kind == "demand") {
            out.order = Demand{
                .other = who, .kind = static_cast<std::uint8_t>(*second), .target = static_cast<std::uint16_t>(*third)};
        } else if (kind == "gift") {
            out.order = OfferGift{
                .other = who, .kind = static_cast<std::uint8_t>(*second), .amount = static_cast<std::uint16_t>(*third)};
        } else {
            out.order = ExchangeTech{
                .other = who, .give = static_cast<std::uint16_t>(*second), .take = static_cast<std::uint16_t>(*third)};
        }
        return out;
    }
    if (kind == "spies") {
        auto from = number(words[2], "empire the spies leave", 0, kMostEmpires - 1);
        auto to = number(words[3], "empire the spies go to", 0, kMostEmpires - 1);
        auto count = number(words[4], "spies", 1, kMostSpies);
        if (!from || !to || !count) {
            return Unexpected<std::string>{!from ? from.error() : !to ? to.error() : count.error()};
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = SendSpies{.from = static_cast<std::uint8_t>(*from),
                              .to = static_cast<std::uint8_t>(*to),
                              .count = static_cast<std::uint8_t>(*count)};
        return out;
    }
    if (kind == "propose" || kind == "break" || kind == "war" || kind == "surrender" || kind == "ignore" ||
        kind == "spy-mode") {
        auto other = number(words[2], "other empire", 0, kMostEmpires - 1);
        if (!other) {
            return Unexpected<std::string>{other.error()};
        }
        out.player = static_cast<PlayerId>(*player);
        const auto who = static_cast<std::uint8_t>(*other);
        if (kind == "surrender") {
            out.order = Surrender{.other = who};
            return out;
        }
        if (kind == "ignore") {
            out.order = ToggleIgnore{.other = who};
            return out;
        }
        auto third = number(
            words[3],
            kind == "propose" ? "treaty kind"
                              : (kind == "break" ? "treaty to end" : (kind == "war" ? "war at once flag" : "spy mode")),
            0, 255);
        if (!third) {
            return Unexpected<std::string>{third.error()};
        }
        if (kind == "propose") {
            auto accept = number(words[4], "accept counter-offer flag", 0, 1);
            if (!accept) {
                return Unexpected<std::string>{accept.error()};
            }
            ProposeTreaty proposal{
                .other = who, .kind = static_cast<std::uint8_t>(*third), .accept_counter = *accept == 1};
            if (words.size() == 7) {
                auto pay_kind = number(words[5], "kind of the better offer", 1, 4);  // none: both words are missing
                auto pay_value = number(words[6], "value of the better offer", 0, 65535);
                if (!pay_kind || !pay_value) {
                    return Unexpected<std::string>{!pay_kind ? pay_kind.error() : pay_value.error()};
                }
                proposal.pay_kind = static_cast<std::uint8_t>(*pay_kind);
                proposal.pay_value = static_cast<std::uint16_t>(*pay_value);
            }
            out.order = proposal;
        } else if (kind == "break") {
            out.order = BreakTreaty{.other = who, .which = static_cast<std::uint8_t>(*third)};
        } else if (kind == "war") {
            out.order = DeclareWar{.other = who, .at_once = *third != 0};
        } else {
            out.order = SetSpyMode{.other = who, .mode = static_cast<std::uint8_t>(*third)};
        }
        return out;
    }
    if (kind == "research") {
        auto field = number(words[2], "research field", 0, 255);
        auto app = number(words[3], "application", 0, 255);
        if (!field || !app) {
            return Unexpected<std::string>{!field ? field.error() : app.error()};
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = ChooseResearch{.field = static_cast<std::uint8_t>(*field), .app = static_cast<std::uint16_t>(*app)};
        return out;
    }
    if (kind == "colonise") {
        auto ship = number(words[2], "ship slot", 0, kMostShipSlots - 1);
        auto yes = number(words[3], "answer", 0, 1);
        if (!ship || !yes) {
            return Unexpected<std::string>{!ship ? ship.error() : yes.error()};
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = ColoniseShip{.ship = static_cast<std::uint16_t>(*ship), .accept = *yes == 1};
        return out;
    }
    if (kind == "found") {
        auto ship = number(words[2], "ship slot", 0, kMostShipSlots - 1);
        auto planet = number(words[3], "planet", 0, 1274);
        if (!ship || !planet) {
            return Unexpected<std::string>{!ship ? ship.error() : planet.error()};
        }
        out.player = static_cast<PlayerId>(*player);
        out.order =
            FoundByShip{.ship = static_cast<std::uint16_t>(*ship), .planet = static_cast<std::int16_t>(*planet)};
        return out;
    }
    if (kind == "settle") {
        auto star = number(words[2], "star", 0, 254);
        auto planet = number(words[3], "planet", -1, 1274);
        if (!star || !planet) {
            return Unexpected<std::string>{!star ? star.error() : planet.error()};
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = SettleStar{.star = static_cast<std::uint8_t>(*star), .planet = static_cast<std::int16_t>(*planet)};
        return out;
    }
    if (kind == "design" || kind == "design-fill") {
        auto slot = number(words[2], "design slot", 0, 4);
        auto design = design_from_text(words[3]);
        if (!slot || !design) {
            return Unexpected<std::string>{!slot ? slot.error() : design.error()};
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = StoreDesign{
            .slot = static_cast<std::uint8_t>(*slot), .design = std::move(*design), .filled = kind == "design-fill"};
        return out;
    }
    if (kind == "build-screen") {
        OpenBuildScreen open;
        if (words.size() == 3) {
            const auto colony = number(words[2], "colony", 0, kMostColonySlots - 1);
            if (!colony) {
                return Unexpected<std::string>{colony.error()};
            }
            open.seed_colony = static_cast<std::uint16_t>(*colony);
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = open;
        return out;
    }
    if (kind == "colonies-list") {
        out.player = static_cast<PlayerId>(*player);
        out.order = SeeColoniesList{};
        return out;
    }
    if (kind == "mod-answer") {
        const auto script = number(words[2], "script", 0, 255);
        const auto turn = number(words[3], "turn of the question", 0, 1'000'000'000);
        const auto answer = number(words[4], "answer", 0, 255);
        for (const auto* field : {&script, &turn, &answer}) {
            if (!*field) {
                return Unexpected<std::string>{field->error()};
            }
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = AnswerMod{.script = static_cast<std::uint8_t>(*script),
                              .answer = static_cast<std::uint8_t>(*answer),
                              .turn = static_cast<std::uint32_t>(*turn)};
        return out;
    }
    if (kind == "leave-game") {
        out.player = static_cast<PlayerId>(*player);
        LeaveGame leaves{.to_computer = words.size() == 6};
        if (leaves.to_computer) {
            const auto personality = number(words[2], "personality", 0, kMostPersonality);
            const auto objective = number(words[3], "objective", 0, kMostObjective);
            const auto mix = number(words[4], "class mix", 0, kMostClassMix);
            const auto theme = number(words[5], "theme", 0, kMostTheme);
            for (const auto* field : {&personality, &objective, &mix, &theme}) {
                if (!*field) {
                    return Unexpected<std::string>{field->error()};
                }
            }
            leaves.personality = static_cast<std::uint8_t>(*personality);
            leaves.objective = static_cast<std::uint8_t>(*objective);
            leaves.class_mix = static_cast<std::uint8_t>(*mix);
            leaves.theme = static_cast<std::uint8_t>(*theme);
        }
        out.order = leaves;
        return out;
    }
    if (kind == "talk") {
        auto other = number(words[2], "other empire", 0, kMostEmpires - 1);
        auto opens = number(words[3], "opening", 0, 1);
        if (!other || !opens) {
            return Unexpected<std::string>{!other ? other.error() : opens.error()};
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = TalkScene{.other = static_cast<std::uint8_t>(*other), .opens = *opens == 1};
        return out;
    }
    if (kind == "answer") {
        auto empire = number(words[2], "empire", 0, kMostEmpires - 1);
        auto accept = number(words[3], "answer", 0, 1);
        auto take = number(words[4], "technology", 0, 255);
        if (!empire || !accept || !take) {
            return Unexpected<std::string>{!empire ? empire.error() : !accept ? accept.error() : take.error()};
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = AnswerEmpire{.empire = static_cast<std::uint8_t>(*empire),
                                 .accept = *accept == 1,
                                 .take = static_cast<std::uint16_t>(*take)};
        return out;
    }
    if (kind == "read") {
        auto what = number(words[2], "report kind", 0, 6);
        auto which = number(words[3], "report number", 0, 254);
        auto wordings = number(words.size() > 4 ? words[4] : "0", "number of wordings", 0, 26);
        if (!what || !which || !wordings) {
            return Unexpected<std::string>{!what ? what.error() : !which ? which.error() : wordings.error()};
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = ReadReport{.kind = static_cast<ReadReport::Kind>(*what),
                               .number = static_cast<std::uint8_t>(*which),
                               .wordings = static_cast<std::uint8_t>(*wordings)};
        return out;
    }
    if (kind == "name-star-signs") {  // every sign but letters and digits as %XX
        auto star = number(words[2], "star", 0, 254);
        auto name = name_from_text(words[3]);
        if (!star || !name) {
            return Unexpected<std::string>{!star ? star.error()
                                                 : std::format("command \"{}\": a sign of the name is not %XX", kind)};
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = NameStar{.star = static_cast<std::uint8_t>(*star), .name = std::move(*name)};
        return out;
    }
    if (kind == "name-star") {
        auto star = number(words[2], "star", 0, 254);
        if (!star) {
            return Unexpected<std::string>{star.error()};
        }
        // The name is the rest of the line from its first word on (it may hold spaces).
        std::string_view name = text.substr(static_cast<std::size_t>(words[3].data() - text.data()));
        while (!name.empty() &&
               (name.back() == ' ' || name.back() == '\t' || name.back() == '\r' || name.back() == '\n')) {
            name.remove_suffix(1);
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = NameStar{.star = static_cast<std::uint8_t>(*star), .name = std::string{name}};
        return out;
    }
    if (kind == "move") {
        // star and planet numbers up to the largest Remake galaxy (#163); the command checks them against the game
        auto star = number(words[2], "star", 0, 254);
        auto planet = number(words[3], "colonise planet", -1, 1274);
        if (!star || !planet) {
            return Unexpected<std::string>{!star ? star.error() : planet.error()};
        }
        MoveShips order{.ships = {},
                        .star = static_cast<std::uint8_t>(*star),
                        .colonise_planet = static_cast<std::int16_t>(*planet)};
        for (std::size_t k = 4; k < words.size(); ++k) {
            auto ship = number(words[k], "ship slot", 0, kMostShipSlots - 1);
            if (!ship) {
                return Unexpected<std::string>{ship.error()};
            }
            order.ships.push_back(static_cast<std::uint16_t>(*ship));
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = std::move(order);
        return out;
    }
    auto colony = number(words[2], "colony", 0, kMostColonySlots - 1);
    if (!colony) {
        return Unexpected<std::string>{colony.error()};
    }
    out.player = static_cast<PlayerId>(*player);
    if (kind == "buy") {
        out.order = BuyProduction{.colony = static_cast<std::uint16_t>(*colony)};
        return out;
    }
    if (kind == "jobs") {
        auto pop = number(words[3], "colonist", 0, 41);
        auto job = number(words[4], "job", 0, 2);
        if (!pop || !job) {
            return Unexpected<std::string>{!pop ? pop.error() : job.error()};
        }
        out.order = MoveColonists{.colony = static_cast<std::uint16_t>(*colony),
                                  .pop = static_cast<std::uint8_t>(*pop),
                                  .job = static_cast<std::uint8_t>(*job)};
        return out;
    }
    if (kind == "sell") {
        auto building = number(words[3], "building", 1, 48);
        if (!building) {
            return Unexpected<std::string>{building.error()};
        }
        out.order = SellBuilding{.colony = static_cast<std::uint16_t>(*colony),
                                 .building = static_cast<std::uint8_t>(*building)};
        return out;
    }
    if (kind == "conquered") {
        auto annihilate = number(words[3], "annihilate", 0, 1);
        if (!annihilate) {
            return Unexpected<std::string>{annihilate.error()};
        }
        out.order = TreatConquered{.colony = static_cast<std::uint16_t>(*colony), .annihilate = *annihilate == 1};
        return out;
    }
    if (kind == "send") {
        auto pop = number(words[3], "colonist", 0, 41);
        auto to = number(words[4], "target colony", 0, kMostColonySlots - 1);
        auto job = number(words[5], "job", kKeepJob, 2);
        auto count = number(words[6], "colonist count", 1, 42);
        if (!pop || !to || !job || !count) {
            return Unexpected<std::string>{!pop ? pop.error() : !to ? to.error() : !job ? job.error() : count.error()};
        }
        out.order = SendColonists{.from = static_cast<std::uint16_t>(*colony),
                                  .pop = static_cast<std::uint8_t>(*pop),
                                  .to = static_cast<std::uint16_t>(*to),
                                  .job = static_cast<std::int8_t>(*job),
                                  .count = static_cast<std::uint8_t>(*count)};
        return out;
    }
    // What is left is build-queue: the flag, seven codes and groups of four words for the refits and the designs of
    // ships whose slot has got another one since (`ship-kept ITEM 0 BYTES`, `refit-kept SHIP OFFICER BYTES`), and in
    // Classic for the clicks (`ship-new ITEM PLACE BYTES|-`, `ship-out WHICH 0 0`, `refit-out SHIP 0 0`, `refit-lost
    // SHIP 0 0`).
    auto autobuild = number(words[3], "automatic build flag", 0, 1);
    if (!autobuild) {
        return Unexpected<std::string>{autobuild.error()};
    }
    SetBuildQueue order{.colony = static_cast<std::uint16_t>(*colony), .items = {}, .autobuild = *autobuild == 1};
    for (int k = 0; k < kQueueSlots; ++k) {
        auto q = number(words[static_cast<std::size_t>(4 + k)], std::format("queue slot {}", k), -32768, 32767);
        if (!q) {
            return Unexpected<std::string>{q.error()};
        }
        order.items[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(*q);
    }
    for (std::size_t w = 4 + kQueueSlots; w < words.size(); w += 4) {
        if (words[w] == "ship-new") {
            auto item = number(words[w + 1], "item of the new ship", -32768, 32767);
            auto at = number(words[w + 2], "place of the new ship", 0, kQueueSlots);
            const auto design = words[w + 3] == "-" ? std::nullopt : record_from_text(words[w + 3]);
            if (!item || !at) {
                return Unexpected<std::string>{!item ? item.error() : at.error()};
            }
            if (!design && words[w + 3] != "-") {
                return Unexpected<std::string>{
                    std::format("ship-new: the design needs - or {} hexadecimal digits", 2 * kDesignRecordBytes)};
            }
            order.clicks.push_back({.kind = ShipClick::Kind::made,
                                    .item = static_cast<std::int16_t>(*item),
                                    .place = static_cast<std::uint8_t>(*at),
                                    .design = design});
            continue;
        }
        if (words[w] == "ship-out" || words[w] == "refit-out" || words[w] == "refit-lost") {
            const bool refit = words[w] != "ship-out";
            auto which = number(words[w + 1], refit ? "refit ship taken out" : "new ship taken out", 0,
                                refit ? kMostShipSlots - 1 : 0xFFFF);
            auto first = number(words[w + 2], "word behind the ship", 0, 0);
            auto second = number(words[w + 3], "word behind the ship", 0, 0);
            if (!which || !first || !second) {
                return Unexpected<std::string>{!which ? which.error() : !first ? first.error() : second.error()};
            }
            order.clicks.push_back({.kind = !refit                    ? ShipClick::Kind::out
                                            : words[w] == "refit-out" ? ShipClick::Kind::refit_out
                                                                      : ShipClick::Kind::refit_lost,
                                    .number = static_cast<std::uint16_t>(*which)});
            continue;
        }
        if (words[w] == "ship-kept" || words[w] == "refit-kept") {
            const bool refit = words[w] == "refit-kept";
            auto which = number(words[w + 1], refit ? "refit ship" : "item of the kept design", 0,
                                refit ? kMostShipSlots - 1 : kQueueSlots - 1);
            auto answer =
                number(words[w + 2], refit ? "refit officer answer" : "word after the item", 0, refit ? 1 : 0);
            const auto design = record_from_text(words[w + 3]);
            if (!which || !answer) {
                return Unexpected<std::string>{!which ? which.error() : answer.error()};
            }
            if (!design) {
                return Unexpected<std::string>{
                    std::format("{}: the design needs {} hexadecimal digits", words[w], 2 * kDesignRecordBytes)};
            }
            if (refit) {
                order.refits.push_back({.ship = static_cast<std::uint16_t>(*which),
                                        .design_slot = 0,
                                        .officer_to_pool = *answer == 1,
                                        .design = std::nullopt,
                                        .kept = *design});
            } else {
                order.kept.push_back({.item = static_cast<std::uint8_t>(*which), .design = *design});
            }
            continue;
        }
        if (words[w] == "refit-design") {
            auto ship = number(words[w + 1], "refit ship", 0, kMostShipSlots - 1);
            auto officer = number(words[w + 2], "refit officer answer", 0, 1);
            auto design = design_from_text(words[w + 3]);
            if (!ship || !officer || !design) {
                return Unexpected<std::string>{!ship ? ship.error() : !officer ? officer.error() : design.error()};
            }
            order.refits.push_back({.ship = static_cast<std::uint16_t>(*ship),
                                    .design_slot = 0,
                                    .officer_to_pool = *officer == 1,
                                    .design = std::move(*design)});
            continue;
        }
        if (words[w] != "refit") {
            return Unexpected<std::string>{std::format("build-queue: expected \"refit\", found \"{}\"", words[w])};
        }
        auto ship = number(words[w + 1], "refit ship", 0, kMostShipSlots - 1);
        auto slot = number(words[w + 2], "refit design slot", 0, 4);
        auto officer = number(words[w + 3], "refit officer answer", 0, 1);
        if (!ship || !slot || !officer) {
            return Unexpected<std::string>{!ship ? ship.error() : !slot ? slot.error() : officer.error()};
        }
        order.refits.push_back({.ship = static_cast<std::uint16_t>(*ship),
                                .design_slot = static_cast<std::uint8_t>(*slot),
                                .officer_to_pool = *officer == 1,
                                .design = std::nullopt});
    }
    out.order = order;
    return out;
}

}  // namespace

Expected<Command, std::string> parse_command(std::string_view text) {
    const auto too_long = [](std::size_t size) {
        return Unexpected<std::string>{
            std::format("an order has at most {} characters, this one has {}", kMostOrderText, size)};
    };
    if (text.size() > kMostOrderText) {
        return too_long(text.size());
    }
    auto command = read_command(text);
    // to_text writes other signs of a name than letters and digits with three (%XX), so a text that holds them as they
    // are can fit when its order's own text does not: nobody could read that one again (#1463).
    if (command) {
        if (const std::size_t size = to_text(*command).size(); size > kMostOrderText) {
            return too_long(size);
        }
    }
    return command;
}

}  // namespace openmoo2::sim
