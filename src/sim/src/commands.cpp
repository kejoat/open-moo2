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

#include "economy_internal.hpp"
#include "openmoo2/sim/ai.hpp"

namespace openmoo2::sim {
using namespace econ;

namespace {

constexpr int kEliminated = 0x24;  // player byte: out of the game
constexpr int kStarBlockade = 0x2A;
constexpr int kShipMode = 0x64;
constexpr int kShipDestination = 0x65;
constexpr int kShipOfficer = 0x74;
constexpr int kShipModeFree = 5;
constexpr int kPlanetKind = 4;
constexpr int kPlanetKindPlanet = 3;
constexpr int kStarOrbits = 0x4A;  // five s16 planet numbers, -1 empty

// The economy shell borrows the turn state's tables (no copy) for the scope of one command; the generator travels
// with them although no command draws.
class EconomyLoan {
public:
    explicit EconomyLoan(TurnState& ts) : ts_(ts) {
        EconomyState& st = ts.economy_shell;
        swap_all(st);
        st.num_colonies = ts.num_colonies;
        st.num_players = ts.num_players;
        st.num_ships = ts.num_ships;
        st.difficulty = ts.difficulty;
        std::swap(st.rng, ts.rng);
    }
    EconomyLoan(const EconomyLoan&) = delete;
    EconomyLoan& operator=(const EconomyLoan&) = delete;
    ~EconomyLoan() {
        EconomyState& st = ts_.economy_shell;
        std::swap(st.rng, ts_.rng);
        swap_all(st);
        st.effects.clear();
        st.notes.clear();
    }

private:
    void swap_all(EconomyState& st) {
        std::swap(st.colonies, ts_.colonies);
        std::swap(st.planets, ts_.planets);
        std::swap(st.stars, ts_.stars);
        std::swap(st.leaders, ts_.leaders);
        std::swap(st.players, ts_.players);
        std::swap(st.events, ts_.events);
        std::swap(st.ships, ts_.ships);
    }
    TurnState& ts_;
};

CommandResult refuse(CommandRefusal why, std::string message, std::int32_t bc = 0) {
    return {.refusal = why, .message = std::move(message), .bc = bc, .production = 0};
}

bool is_building(int q) {
    return q >= 1 && q <= 0x30;
}
bool is_queued_ship(int q) {
    return q <= -100;
}
bool is_new_ship(int q) {
    return (q <= -50 && q >= -99) || q == -11 || q == -12 || q == -13 || q == -16 || q == -17;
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

// Planets of the colony's star that building 11 could settle: kind "planet" without a colony, or with an outpost
// (the build screen offers building 11 while fewer are queued).
int free_planets_at_star(const EconomyState& st, int c) {
    const int star = st.planets.u8(st.colonies.i16(c, cPlanet), 2);
    int n = 0;
    for (int k = 0; k < 5; ++k) {
        const int planet = st.stars.i16(star, kStarOrbits + 2 * k);
        if (planet == -1) {
            continue;
        }
        const int col = st.planets.i16(planet, 0);
        if ((col == -1 || st.colonies.u8(col, cInactive) != 0) &&
            st.planets.u8(planet, kPlanetKind) == kPlanetKindPlanet) {
            ++n;
        }
    }
    return n;
}

std::array<std::int16_t, kQueueSlots> current_queue(const EconomyState& st, int c) {
    std::array<std::int16_t, kQueueSlots> q{};
    for (int k = 0; k < kQueueSlots; ++k) {
        q[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(st.colonies.i16(c, cQueue0 + 2 * k));
    }
    return q;
}

// Every item of the new queue must be one the build screen could have put there (docs/re/build-queue.md "Rules").
CommandResult check_items(const EconomyState& st, const Ai& ai, int c, const std::vector<std::int16_t>& items,
                          const std::array<std::int16_t, kQueueSlots>& old_queue) {
    const auto was_queued = [&](int q) { return std::ranges::find(old_queue, q) != old_queue.end(); };
    const auto available = [&](int q) { return was_queued(q) || ai.can_build(c, q) == 1; };
    int colony_bases = 0;
    for (std::size_t k = 0; k < items.size(); ++k) {
        const int q = items[k];
        const auto count = std::ranges::count(items, items[k]);
        if (q == kQueueRepeat) {
            const int before = k == 0 ? kQueueEmpty : items[k - 1];
            if (k == 0 || before == kQueueRepeat || before == kQueueHousing || before == kQueueTradeGoods) {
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
            return refuse(CommandRefusal::unsupported,
                          std::format("colony {}: new ships in the queue (item {}) are not modelled yet", c, q));
        } else {
            return refuse(CommandRefusal::bad_item, std::format("colony {}: {} is not a queue item", c, q));
        }
    }
    const int free = free_planets_at_star(st, c);
    if (colony_bases > free) {
        return refuse(CommandRefusal::duplicate_item,
                      std::format("colony {}: building 11 queued {} times for {} free planets at the star", c,
                                  colony_bases, free));
    }
    return {};
}

CommandResult set_build_queue(EconomyState& st, const TurnRules& rules, PlayerId player, const SetBuildQueue& order) {
    const int c = order.colony;
    if (CommandResult r = check_colony(st, player, c); !r.ok()) {
        return r;
    }
    const auto old_queue = current_queue(st, c);
    // The build screen closes gaps after every change; the committed queue never has one.
    std::vector<std::int16_t> items;
    for (const std::int16_t q : order.items) {
        if (q != kQueueEmpty) {
            items.push_back(q);
        }
    }
    if (st.colonies.u16(c, cCarry) != 0 && (items.empty() || items.front() != old_queue.front())) {
        return refuse(
            CommandRefusal::bought_item_locked,
            std::format("colony {}: the first item {} was bought this turn and must stay first", c, old_queue.front()));
    }
    std::vector<int> released;  // ships under construction that the new queue drops
    for (const std::int16_t q : old_queue) {
        if (is_queued_ship(q) && std::ranges::find(items, q) == items.end()) {
            released.push_back(-(q + 100));
        }
    }
    for (const int ship : released) {
        if (st.ships.i16(ship, kShipOfficer) != -1) {
            return refuse(CommandRefusal::unsupported,
                          std::format("colony {}: dropping ship {} under construction with officer {} assigned is "
                                      "not modelled yet",
                                      c, ship, st.ships.i16(ship, kShipOfficer)));
        }
    }
    Ai ai(st, rules.economy, rules.ai);
    if (CommandResult r = check_items(st, ai, c, items, old_queue); !r.ok()) {
        return r;
    }
    // The build screen's commit: dropped ships are released, the seven slots and the flag written, then the colony and
    // its empire recalculated.
    for (const int ship : released) {
        st.ships.w8(ship, kShipMode, kShipModeFree);
        st.ships.w16(ship, kShipDestination, 0xFFFF);
    }
    for (int k = 0; k < kQueueSlots; ++k) {
        const std::size_t i = static_cast<std::size_t>(k);
        st.colonies.w16(c, cQueue0 + 2 * k, i < items.size() ? items[i] : kQueueEmpty);
    }
    st.colonies.w8(c, cAutobuild, order.autobuild ? 1 : 0);
    ai.colony_calculation(c);
    return {.refusal = CommandRefusal::none,
            .message = std::format("colony {}: queue set ({} items, automatic build {})", c, items.size(),
                                   order.autobuild ? "on" : "off"),
            .bc = 0,
            .production = 0};
}

CommandResult buy_production(EconomyState& st, const TurnRules& rules, PlayerId player, const BuyProduction& order) {
    const int c = order.colony;
    if (CommandResult r = check_colony(st, player, c); !r.ok()) {
        return r;
    }
    if (st.colonies.u16(c, cCarry) != 0) {
        return refuse(CommandRefusal::already_bought, std::format("colony {}: already bought this turn ({} production)",
                                                                  c, st.colonies.u16(c, cCarry)));
    }
    const int star = st.planets.u8(st.colonies.i16(c, cPlanet), 2);
    if (((st.stars.u8(star, kStarBlockade) >> player) & 1) != 0) {
        return refuse(CommandRefusal::blockaded, std::format("colony {}: star {} is blockaded", c, star));
    }
    Economy economy(st, rules.economy);
    const int q = st.colonies.i16(c, cQueue0);
    const int to_buy = q == kQueueTradeGoods || q == kQueueHousing ? 0 : economy.cost_to_buy(c);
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
    const int bought = s16(cost - st.colonies.i16(c, cProgress));
    st.players.w32(player, pTreasury, static_cast<std::int64_t>(treasury) - to_buy);
    st.colonies.w16(c, cCarry, bought);
    Ai(st, rules.economy, rules.ai).colony_calculation(c);
    return {.refusal = CommandRefusal::none,
            .message = std::format("colony {}: bought {} production of item {} for {} BC", c, bought, q, to_buy),
            .bc = to_buy,
            .production = bought};
}

}  // namespace

CommandResult apply_command(TurnState& state, const TurnRules& rules, const Command& command) {
    EconomyLoan loan(state);
    EconomyState& st = state.economy_shell;
    // A refused order must leave no trace: the checks run before the first write, so only the counts the loan set
    // could differ, and those are not written back.
    return std::visit(
        [&](const auto& order) -> CommandResult {
            using T = std::decay_t<decltype(order)>;
            if constexpr (std::is_same_v<T, SetBuildQueue>) {
                return set_build_queue(st, rules, command.player, order);
            } else {
                return buy_production(st, rules, command.player, order);
            }
        },
        command.order);
}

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
    }
    return "?";
}

std::string to_text(const Command& command) {
    return std::visit(
        [&](const auto& order) -> std::string {
            using T = std::decay_t<decltype(order)>;
            if constexpr (std::is_same_v<T, SetBuildQueue>) {
                std::string out =
                    std::format("build-queue {} {} {}", command.player, order.colony, order.autobuild ? 1 : 0);
                for (const std::int16_t q : order.items) {
                    out += std::format(" {}", q);
                }
                return out;
            } else {
                return std::format("buy {} {}", command.player, order.colony);
            }
        },
        command.order);
}

namespace {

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

Expected<std::int64_t, std::string> number(std::string_view text, std::string_view what, std::int64_t lo,
                                           std::int64_t hi) {
    std::int64_t v = 0;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), v);
    if (ec != std::errc{} || end != text.data() + text.size() || v < lo || v > hi) {
        return Unexpected<std::string>{std::format("{} \"{}\" is not a number in {}..{}", what, text, lo, hi)};
    }
    return v;
}

}  // namespace

Expected<Command, std::string> parse_command(std::string_view text) {
    const auto words = words_of(text);
    if (words.empty()) {
        return Unexpected<std::string>{"empty command"};
    }
    const std::string_view kind = words.front();
    const auto bad_count = [&](std::size_t want) {
        return Unexpected<std::string>{
            std::format("command \"{}\" needs {} words after the name, found {}", kind, want, words.size() - 1)};
    };
    Command out;
    if (kind == "build-queue") {
        if (words.size() != 4 + kQueueSlots) {
            return bad_count(3 + kQueueSlots);
        }
    } else if (kind == "buy") {
        if (words.size() != 3) {
            return bad_count(2);
        }
    } else {
        return Unexpected<std::string>{std::format("unknown command \"{}\" (known: build-queue, buy)", kind)};
    }
    auto player = number(words[1], "player", 0, 7);
    if (!player) {
        return Unexpected<std::string>{player.error()};
    }
    auto colony = number(words[2], "colony", 0, 249);
    if (!colony) {
        return Unexpected<std::string>{colony.error()};
    }
    out.player = static_cast<PlayerId>(*player);
    if (kind == "buy") {
        out.order = BuyProduction{.colony = static_cast<std::uint16_t>(*colony)};
        return out;
    }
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
    out.order = order;
    return out;
}

}  // namespace openmoo2::sim
