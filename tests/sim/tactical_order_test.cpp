// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The orders of a human side in the tactical battle (issue #187, docs/re/tactical-ai.md section 15): unit tests on the
// invented battles of tactical_cases.inc, and a data-gated parity test: the original's own code played battles whose
// human side got scripted random orders (original/tools/tactical_order_cases.py); the port gets the same orders and
// must have the same random state, records and move grid before every order and the same state at the end. The case
// files hold the player's game data and stay under local/; the test runs only when OPENMOO2_TACTICAL_ORDERS names
// their folder.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "tactical_cases.inc"

using namespace openmoo2;
using namespace openmoo2::sim;
using Kind = TacticalOrder::Kind;

namespace {

// The value of an environment variable, empty when it is not set.
std::string env_value(const char* name) {
#ifdef _WIN32
    char* buffer = nullptr;
    std::size_t length = 0;
    std::string value;
    if (_dupenv_s(&buffer, &length, name) == 0 && buffer != nullptr) {
        value = buffer;
        std::free(buffer);  // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    }
    return value;
#else
    const char* v = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once in a test
    return v == nullptr ? std::string{} : std::string{v};
#endif
}

// The rule groups of a battle.
struct Rules {
    CombatRules combat;
    TacticalRules tactical;
};

// The classic rules from data/rules, loaded once.
const Rules& classic() {
    static const Rules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        const auto c = CombatRules::from_rule_file(*file);
        REQUIRE(c.has_value());
        const auto t = TacticalRules::from_rule_file(*file);
        REQUIRE(t.has_value());
        return Rules{*c, *t};
    }();
    return rules;
}

// FNV-1a hash of a state, as the case files hold it.
struct Fnv {
    std::uint32_t h = 0x811C9DC5U;
    void add(int byte) { h = (h ^ static_cast<std::uint32_t>(byte & 0xFF)) * 0x01000193U; }
};

// The check words of an order line: what the original had before it.
std::string check_words(const TacticalState& s) {
    Fnv ships;
    for (int i = 0; i < s.combat.count; ++i) {
        for (const std::uint8_t b : s.combat.ships.record(i)) {
            ships.add(b);
        }
    }
    Fnv stacks;
    for (int k = 0; k < kTacticalStacks; ++k) {
        for (const std::uint8_t b : s.combat.stacks.record(k)) {
            stacks.add(b);
        }
    }
    Fnv grid;
    for (const std::int16_t v : s.grid) {
        grid.add(v);
        grid.add(v >> 8);
    }
    return std::format("{:08x} {:08x} {:08x} {:08x} {} {}", s.combat.rng.seed(), ships.h, stacks.h, grid.h, s.current,
                       s.turn_ptr);
}

// One check line of a case file.
struct Line {
    std::string check;
    bool ok = true;
    std::string text;
};

// A case: start and end state, result and the scripted orders.
struct Case {
    std::string start;
    std::string end;
    int result = 0;
    int rounds = 0;
    bool live = false;  // recorded in the running game (live-*.ocase), not by the scripted reference executor
    std::vector<Line> orders;
};

// Parses one case file.
Case read_case(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    Case c;
    c.live = path.filename().string().starts_with("live-");
    bool in_end = false;
    for (std::string line; std::getline(in, line);) {
        if (line == "=== end") {
            in_end = true;
        } else if (line.rfind("expect result ", 0) == 0) {
            c.result = std::stoi(line.substr(14));
        } else if (line.rfind("expect rounds ", 0) == 0) {
            c.rounds = std::stoi(line.substr(14));
        } else if (line.rfind("order ", 0) == 0) {
            auto at = line.find(" ok ");
            Line l;
            l.ok = at != std::string::npos;
            at = l.ok ? at : line.find(" refused ");
            REQUIRE(at != std::string::npos);
            l.check = line.substr(6, at - 6);
            l.text = line.substr(at + (l.ok ? 4 : 9));
            c.orders.push_back(l);
        } else {
            (in_end ? c.end : c.start) += line + "\n";
        }
    }
    return c;
}

// Plays one case; "" when every order finds the original's state and the end is the same, else the first difference.
std::string replay(const Case& c, std::map<std::string, int>& kinds) {
    const Rules& rules = classic();
    auto start = parse_tactical_state(c.start);
    auto end = parse_tactical_state(c.end);
    if (!start || !end) {
        return "parse: " + (start ? end.error() : start.error());
    }
    TacticalState& s = start->state;
    TacticalBattle b(s, rules.combat, rules.tactical, start->pictures, {});
    std::size_t next = 0;
    int rounds = 0;
    while (b.unsupported().empty()) {
        const auto step = b.step();
        if (step == TacticalBattle::Step::round_over) {
            if (++rounds == c.rounds || b.round_result() != 0) {
                break;
            }
        } else if (step == TacticalBattle::Step::waiting) {
            if (next == c.orders.size()) {
                if (c.rounds == -1) {
                    break;  // the case stops before this order
                }
                return std::format("a ship waits after the last of {} orders (round {})", next, rounds + 1);
            }
            const Line& l = c.orders[next];
            const std::string where = std::format("order {} ({}, round {})", next, l.text, rounds + 1);
            if (const std::string got = check_words(s); got != l.check) {
                return std::format("{}: {}, want {}", where, got, l.check);
            }
            const auto order = parse_tactical_order(l.text);
            if (!order) {
                return order.error();
            }
            const TacticalRefusal refusal = b.order(*order);
            if ((refusal == TacticalRefusal::none) != l.ok) {
                return std::format("{}: refusal {}", where, static_cast<int>(refusal));
            }
            const bool report = l.ok && (order->kind == Kind::raid || order->kind == Kind::capture);
            if (c.live && (report || tactical_refusal_shown(refusal)) && b.waiting()) {
                b.fill_grid(s.current);  // after the message window, as the screen does
            }
            ++kinds[std::string{tactical_order_name(order->kind)} + (l.ok ? "" : "!")];
            ++next;
        }
    }
    if (!b.unsupported().empty()) {
        return "unsupported: " + b.unsupported();
    }
    if (next != c.orders.size()) {
        return std::format("ended after {} of {} orders (round {})", next, c.orders.size(), rounds);
    }
    if (c.rounds != -1 && (b.round_result() != c.result || rounds != c.rounds)) {
        return std::format("result {} after {} rounds, want {} after {}", b.round_result(), rounds, c.result, c.rounds);
    }
    if (b.faults() != 0) {
        return std::format("faults {}", b.faults());
    }
    // Two scratch words of the screen: the original redraws the panel and fills the move grid after the computer's
    // ships too (the orders compare the grid whenever a human ship waits).
    s.fire_word = end->state.fire_word;
    s.grid = end->state.grid;
    return compare_tactical_states(s, end->state);
}

// An invented battle with the attacker as the human side, stepped to its first waiting ship.
struct Battle {
    TacticalFile file;
    std::unique_ptr<TacticalBattle> b;
    TacticalState& s() { return file.state; }
};

// A battle of the generated cases with a human side.
std::unique_ptr<Battle> human_battle() {
    auto out = std::make_unique<Battle>();
    auto file = parse_tactical_state(tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    out->file = *file;
    TacticalState& s = out->file.state;
    for (int p = 0; p < s.combat.players.count(); ++p) {
        s.combat.players.w8(p, pf::control, p == s.combat.attacker_player ? 0x64 : 1);
    }
    s.auto_attacker = 0;
    s.auto_defender = 0;
    out->b = std::make_unique<TacticalBattle>(s, classic().combat, classic().tactical, out->file.pictures,
                                              sim::TacticalOptions{});
    for (int k = 0; k < 200 && !out->b->waiting(); ++k) {
        REQUIRE(out->b->step() != TacticalBattle::Step::round_over);
    }
    REQUIRE(out->b->waiting());
    return out;
}
}  // namespace

TEST_CASE("tactical orders: the text form reads back what it writes", "[tactical]") {
    const std::vector<TacticalOrder> orders = {
        {Kind::done, 0, 0}, {Kind::move, 30, 34}, {Kind::fire_ship, 3, 0},    {Kind::capture, 2, 12},
        {Kind::raid, 2, 0}, {Kind::turn, 0, 67},  {Kind::weapon_state, 7, 0}, {Kind::end_turn, 0, 0}};
    for (const TacticalOrder& o : orders) {
        const auto again = parse_tactical_order(format_tactical_order(o));
        REQUIRE(again.has_value());
        CHECK(*again == o);
    }
    CHECK(format_tactical_order({Kind::move, 30, 34}) == "move 30 34");
    CHECK_FALSE(parse_tactical_order("").has_value());
    CHECK_FALSE(parse_tactical_order("move 1").has_value());
    CHECK_FALSE(parse_tactical_order("move 1 2 3 4").has_value());
    CHECK_FALSE(parse_tactical_order("move 1 x").has_value());
    CHECK_FALSE(parse_tactical_order("dance").has_value());
}

TEST_CASE("tactical orders: a human ship waits, refuses wrong orders and moves", "[tactical]") {
    const auto t = human_battle();
    TacticalState& s = t->s();
    TacticalBattle& b = *t->b;
    const int cur = s.current;
    CHECK(s.combat.ships.u8(cur, sf::owner) == s.combat.attacker_player);
    const std::uint32_t seed = s.combat.rng.seed();
    CHECK(b.step() == TacticalBattle::Step::waiting);  // nothing happens without an order
    CHECK(s.combat.rng.seed() == seed);

    const auto before = s.combat.ships.bytes();
    CHECK(b.order({Kind::move, -1, 0}) == TacticalRefusal::bad_target);
    CHECK(b.order({Kind::move, s.combat.ships.u8(cur, sf::grid_x), s.combat.ships.u8(cur, sf::grid_y)}) ==
          TacticalRefusal::cell_not_legal);
    CHECK(b.order({Kind::fire_ship, cur, 0}) == TacticalRefusal::own_ship);
    CHECK(b.order({Kind::fire_ship, 99, 0}) == TacticalRefusal::bad_target);
    CHECK(b.order({Kind::fire_stack, 0, 0}) == TacticalRefusal::bad_target);
    CHECK(b.order({Kind::weapon_state, 8, 0}) == TacticalRefusal::bad_target);
    CHECK(b.order({Kind::capture, 1, 1}) == TacticalRefusal::wrong_mode);
    CHECK(s.combat.ships.bytes() == before);

    // Weapon slot: on, held for one volley, off, on again.
    const int at = sf::weapon(0, sf::w_state);
    s.combat.ships.w8(cur, at, 1);
    for (const int want : {0, -1, 1}) {
        CHECK(b.order({Kind::weapon_state, 0, 0}) == TacticalRefusal::none);
        CHECK(s.combat.ships.i8(cur, at) == want);
    }

    // A move to a legal cell costs move points; the ship keeps its turn or is done.
    int x = -1;
    int y = -1;
    s.combat.ships.w16(cur, sf::grid_x, 30 + 30 * 256);  // x and y
    s.combat.ships.w16(cur, sf::moves_left, 12);
    b.fill_grid(cur);
    for (int k = 0; k < kTacticalGridW * kTacticalGridH && x < 0; ++k) {
        if (b.grid(k / kTacticalGridH, k % kTacticalGridH) == kGridLegal) {
            x = k / kTacticalGridH;
            y = k % kTacticalGridH;
        }
    }
    REQUIRE(x >= 0);
    const int points = s.combat.ships.i16(cur, sf::moves_left);
    CHECK(b.order_check({Kind::move, x, y}) == TacticalRefusal::none);
    CHECK(b.order({Kind::move, x, y}) == TacticalRefusal::none);
    CHECK(s.combat.ships.u8(cur, sf::grid_x) == x);
    CHECK(s.combat.ships.u8(cur, sf::grid_y) == y);
    CHECK(s.combat.ships.i16(cur, sf::moves_left) < points);
    CHECK(b.unsupported().empty());
}

TEST_CASE("tactical orders: modes, AUTO and the end of a side's turn", "[tactical]") {
    const auto t = human_battle();
    TacticalState& s = t->s();
    TacticalBattle& b = *t->b;
    CHECK(b.order({Kind::scan_mode, 0, 0}) == TacticalRefusal::none);
    CHECK(s.scan == 1);
    CHECK(b.order({Kind::move, 1, 1}) == TacticalRefusal::wrong_mode);
    CHECK(b.order({Kind::board_mode, 0, 0}) == TacticalRefusal::none);
    CHECK(s.scan == 0);
    CHECK(s.boarding == 1);
    CHECK(b.order({Kind::capture, s.current, 1}) == TacticalRefusal::board_own_ship);
    CHECK(tactical_refusal_shown(TacticalRefusal::board_own_ship));
    CHECK_FALSE(tactical_refusal_shown(TacticalRefusal::bad_target));
    CHECK(b.order({Kind::board_mode, 0, 0}) == TacticalRefusal::none);
    CHECK(s.boarding == 0);

    // The end of the side's turn: the other side (a computer player) plays, then the round goes on.
    const int round = s.round;
    CHECK(b.order({Kind::end_turn, 0, 0}) == TacticalRefusal::none);
    CHECK_FALSE(b.waiting());
    CHECK(b.order({Kind::done, 0, 0}) == TacticalRefusal::not_waiting);
    int guard = 0;
    while (b.step() != TacticalBattle::Step::round_over && b.unsupported().empty() && ++guard < 1000) {
        if (b.waiting()) {
            b.order({Kind::end_turn, 0, 0});
        }
    }
    CHECK(s.round == round + 1);
    if (b.round_result() == 0) {
        while (!b.waiting() && ++guard < 1000) {
            REQUIRE(b.step() != TacticalBattle::Step::round_over);
        }
        // AUTO: the computer plays the human side until it is switched off.
        CHECK(b.order({Kind::auto_play, 0, 0}) == TacticalRefusal::none);
        CHECK(s.auto_attacker == 1);
        CHECK_FALSE(b.waiting());
        b.stop_auto(s.combat.attacker_player);
        CHECK(s.auto_attacker == 0);
        CHECK(b.waiting());
    }
    CHECK(b.unsupported().empty());
}

TEST_CASE("tactical orders: battles of the original with a human side are reproduced (needs OPENMOO2_TACTICAL_ORDERS)",
          "[tactical][data]") {
    const std::string dir = env_value("OPENMOO2_TACTICAL_ORDERS");
    if (dir.empty()) {
        SKIP("OPENMOO2_TACTICAL_ORDERS is not set");
    }
    int battles = 0;
    std::map<std::string, int> kinds;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() != ".ocase") {
            continue;
        }
        const std::string err = replay(read_case(entry.path()), kinds);
        INFO(entry.path().filename().string() << ": " << err);
        CHECK(err.empty());
        ++battles;
    }
    REQUIRE(battles > 0);
    std::string summary;
    for (const auto& [name, n] : kinds) {
        summary += std::format("{} {}, ", name, n);
    }
    WARN(battles << " battles, orders: " << summary);
}
