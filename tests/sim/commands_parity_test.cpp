// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity of the player commands with the original 1.31 (docs/design/commands.md "Verification"): the same
// save, the same orders, then the saved records compared, right after the orders and after one turn. The cases come
// from headless runs of the original (local/tmp/orders/drv.py: load START, give the orders on the screens, save
// BEFORE with the generator pinned, end the turn, save AFTER). Runs only when OPENMOO2_ORDER_CASES names a case file;
// the saves are the player's own data and never in the repository.
//
// Case file: blocks of
//   case NAME START.GAM BEFORE.GAM AFTER.GAM      (paths relative to the case file; AFTER "-" = no turn was played)
//   order <command text>                         (one or more, in the order given in the original)
//   answer <command text>                        (optional: given after the turn, like a question the turn asks)
//   monster STAR                                 (optional: the human pays the monster of the turn and sends it there)
//   name colony|outpost|transport|hull TEXT       (optional: the texts of the player's data that designs carry; hull
//                                                 once per hull class from class 0)
//   skip treasury-after <reason>                 (optional: a known gap of the turn port, named in the output)
//
// After the turn the last completed item (+0x123) of the person's colonies may be -1 in the original's save: the
// colony screen tells it once and clears it (docs/re/colony-screen.md "Notice on entry", #315). Every other colony's is
// compared as it is.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/turn_windows.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kStarLeaders = 0x42;       // the leader of each empire at the star, 8 x u8
constexpr int kPlayerOffer = 0x5A1;      // the leader that waits for an answer
constexpr int kColonyCompleted = 0x123;  // the last completed item, -1 = none or told

// One block of the case file.
struct OrderCase {
    std::string name;
    fs::path start, before, after;
    std::vector<std::string> orders;
    std::vector<std::string> answers{};                                     // given after the turn
    int monster_star = -1;                                                  // where a paid monster goes
    std::string skip_treasury_after{};                                      // reason, empty = compare
    std::string colony_ship_name{}, outpost_ship_name{}, transport_name{};  // texts of the player's data
    std::vector<std::string> hull_names{};                                  // the same: hull classes 0, 1, ...
};

// Parses the case file.
std::vector<OrderCase> read_cases(const fs::path& file) {
    std::ifstream in(file);
    std::vector<OrderCase> out;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string kind;
        words >> kind;
        if (kind == "case") {
            OrderCase c;
            std::string a, b, d;
            words >> c.name >> a >> b >> d;
            c.start = file.parent_path() / a;
            c.before = file.parent_path() / b;
            if (d != "-") {
                c.after = file.parent_path() / d;
            }
            out.push_back(std::move(c));
        } else if (kind == "order" && !out.empty()) {
            out.back().orders.push_back(line.substr(line.find("order") + 6));
        } else if (kind == "answer" && !out.empty()) {
            out.back().answers.push_back(line.substr(line.find("answer") + 7));
        } else if (kind == "monster" && !out.empty()) {
            words >> out.back().monster_star;
        } else if (kind == "name" && !out.empty()) {  // name colony|outpost|transport|hull TEXT (local case files only)
            std::string which, text;
            words >> which;
            std::getline(words, text);
            text.erase(0, text.find_first_not_of(' '));
            (which == "colony"    ? out.back().colony_ship_name
             : which == "outpost" ? out.back().outpost_ship_name
             : which == "hull"    ? out.back().hull_names.emplace_back()
                                  : out.back().transport_name) = text;
        } else if (kind == "skip" && !out.empty()) {
            std::string what;
            words >> what;
            std::getline(words, out.back().skip_treasury_after);
        }
    }
    return out;
}

// The turn state of a save.
sim::TurnState state_of(const fs::path& path) {
    const auto save = save::read_save_file(path);
    REQUIRE(save.has_value());
    auto state = save::to_turn_state(*save, path.filename().string());
    REQUIRE(state.has_value());
    return std::move(*state);
}

// Offsets of record `i` whose bytes differ, as "+0xNN a/b" for the report.
std::vector<std::string> record_diff(const sim::RecordTable& a, const sim::RecordTable& b, int i, int from = 0,
                                     int to = -1) {
    std::vector<std::string> out;
    const auto ra = a.record(i);
    const auto rb = b.record(i);
    const int end = to < 0 ? static_cast<int>(ra.size()) : to;
    for (int o = from; o < end && o < static_cast<int>(ra.size()); ++o) {
        const auto k = static_cast<std::size_t>(o);
        if (ra[k] != rb[k]) {
            out.push_back(std::format("+0x{:X} {:02X}/{:02X}", o, ra[k], rb[k]));
        }
    }
    return out;
}

// The words joined by blanks.
std::string joined(const std::vector<std::string>& v) {
    std::string s;
    for (const auto& x : v) {
        s += x + " ";
    }
    return s;
}

}  // namespace

TEST_CASE("commands: the same orders on the same save give the original's records", "[commands][data]") {
    const std::string cases_file = content::environment_variable("OPENMOO2_ORDER_CASES");
    if (cases_file.empty()) {
        SKIP("OPENMOO2_ORDER_CASES is not set");
    }
    const auto file =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    const auto cases = read_cases(cases_file);
    REQUIRE_FALSE(cases.empty());
    for (const OrderCase& c : cases) {
        INFO("case " << c.name);
        sim::TurnState ours = state_of(c.start);
        ours.colony_ship_name = c.colony_ship_name;
        ours.outpost_ship_name = c.outpost_ship_name;
        ours.transport_name = c.transport_name;
        ours.hull_names = c.hull_names;
        const sim::TurnState start = ours;
        std::set<int> colonies;
        std::set<int> players;
        std::set<int> ordered_ships;
        std::set<int> empire_orders;  // players whose whole record is compared (tax rate, freighters)
        bool leader_orders = false;
        for (const std::string& text : c.orders) {
            const auto command = sim::parse_command(text);
            REQUIRE(command.has_value());
            const sim::CommandResult r = sim::apply_command(ours, *rules, *command);
            INFO(text << ": " << r.message);
            REQUIRE(r.ok());
            players.insert(command->player);
            if (std::holds_alternative<sim::SetTaxRate>(command->order) ||
                std::holds_alternative<sim::ScrapFreighters>(command->order)) {
                empire_orders.insert(command->player);
            }
            leader_orders = leader_orders || std::holds_alternative<sim::LeaderOrders>(command->order) ||
                            std::holds_alternative<sim::AnswerLeaderOffer>(command->order);
            std::visit(
                [&](const auto& o) {
                    if constexpr (requires { o.colony; }) {
                        colonies.insert(o.colony);
                    }
                    if constexpr (requires { o.ships; }) {
                        ordered_ships.insert(o.ships.begin(), o.ships.end());
                    }
                },
                command->order);
        }
        // Right after the orders: the whole colony table, the treasuries and the ships equal the original's save.
        const sim::TurnState before = state_of(c.before);
        for (int col = 0; col < ours.num_colonies; ++col) {
            const auto diff = record_diff(ours.colonies, before.colonies, col);
            INFO("colony " << col << " differs at " << joined(diff));
            CHECK(diff.empty());
        }
        for (const int p : players) {
            CHECK(ours.players.u32(p, 0x32) == before.players.u32(p, 0x32));
            // The freighters and the colonists under way (send orders).
            const auto transports = record_diff(ours.players, before.players, p, 0x36, 0xA6);
            INFO("player " << p << " freighters and transports differ at " << joined(transports));
            CHECK(transports.empty());
        }
        for (const int p : empire_orders) {
            const auto diff = record_diff(ours.players, before.players, p);
            INFO("player " << p << " differs right after the order at " << joined(diff));
            CHECK(diff.empty());
        }
        for (const int ship : ordered_ships) {
            const auto diff = record_diff(ours.ships, before.ships, ship);
            INFO("ship " << ship << " differs right after the order at " << joined(diff));
            CHECK(diff.empty());
        }
        CHECK(ours.ships.bytes() == before.ships.bytes());
        // Leader orders: the whole leader and star tables and the orderer's whole record.
        const auto check_leaders = [&](const sim::TurnState& want, const char* when) {
            for (int lid = 0; lid < ours.leaders.count(); ++lid) {
                const auto diff = record_diff(ours.leaders, want.leaders, lid);
                INFO("leader " << lid << " differs " << when << " at " << joined(diff));
                CHECK(diff.empty());
            }
            for (int star = 0; star < ours.stars.count(); ++star) {
                const auto diff = record_diff(ours.stars, want.stars, star, kStarLeaders, kStarLeaders + 8);
                INFO("star " << star << " differs " << when << " at " << joined(diff));
                CHECK(diff.empty());
            }
            for (const int p : players) {
                CHECK(ours.players.u8(p, kPlayerOffer) == want.players.u8(p, kPlayerOffer));
            }
        };
        if (leader_orders) {
            check_leaders(before, "right after the orders");
            for (const int p : players) {
                const auto diff = record_diff(ours.players, before.players, p);
                INFO("player " << p << " differs right after the orders at " << joined(diff));
                CHECK(diff.empty());
            }
        }
        // New ship records take the design copy and the name counters; the support design goes into design slot 5.
        // (The original's build screen also rewrites slot 5 when it opens, a side effect of the screen: compared only
        // when the orders themselves loaded a support design there.)
        for (const int p : players) {
            const auto slots = record_diff(ours.players, before.players, p, 0x326, 0x515);
            INFO("player " << p << " design slots 0..4 differ at " << joined(slots));
            CHECK(slots.empty());
            if (record_diff(start.players, ours.players, p, 0x515, 0x578).empty()) {
                continue;
            }
            const auto designs = record_diff(ours.players, before.players, p, 0x326, 0x590);
            INFO("player " << p << " design block differs at " << joined(designs));
            CHECK(designs.empty());
        }
        // The ship slots the orders changed (queued, released): compared again after the turn.
        std::set<int> touched_ships;
        for (int sh = 0; sh < sim::kShipSlotCount; ++sh) {
            if (!record_diff(start.ships, ours.ships, sh).empty()) {
                touched_ships.insert(sh);
            }
        }
        std::cout << std::format("order case {}: {} orders, records equal after the orders\n", c.name, c.orders.size());

        if (c.after.empty()) {
            continue;
        }

        // One turn from the same generator state: the ordered colonies' production and the treasuries.
        ours.rng.set_seed(before.rng.seed());
        sim::TurnHooks hooks;
        int demands = 0;
        if (c.monster_star != -1) {
            hooks.monster_demand = [&](sim::TurnState&, sim::EconomyState&, int, int human) {
                ++demands;
                empire_orders.insert(human);
                return c.monster_star;
            };
        }
        const sim::TurnReport report = sim::run_turn(ours, *rules, hooks);
        REQUIRE(report.ok);
        CHECK(demands == (c.monster_star != -1 ? 1 : 0));
        for (const std::string& text : c.answers) {
            const auto command = sim::parse_command(text);
            REQUIRE(command.has_value());
            const sim::CommandResult r = sim::apply_command(ours, *rules, *command);
            INFO(text << ": " << r.message);
            REQUIRE(r.ok());
            players.insert(command->player);
            leader_orders = leader_orders || std::holds_alternative<sim::AnswerLeaderOffer>(command->order);
        }
        const sim::TurnState after = state_of(c.after);
        for (const int col : colonies) {
            // The original shows the colony screen of a colony whose queue ran empty in the turn, and leaving that
            // screen turns the empty head into trade goods (docs/re/build-queue.md "Leaving the colony screen").
            if (ours.colonies.i16(col, 0x115) == sim::kQueueEmpty &&
                after.colonies.i16(col, 0x115) == sim::kQueueTradeGoods) {
                ours.colonies.w16(col, 0x115, static_cast<std::uint16_t>(sim::kQueueTradeGoods));
            }
            const auto queue = record_diff(ours.colonies, after.colonies, col, 0x115, 0x123);
            const auto progress = record_diff(ours.colonies, after.colonies, col, 0x125, 0x12E);
            const auto buildings = record_diff(ours.colonies, after.colonies, col, 0x136, 0x167);
            // Colonists and their output (jobs orders): job words, growth, food / industry / research.
            const auto pops = record_diff(ours.colonies, after.colonies, col, 0x0A, 0xB4);
            const auto output = record_diff(ours.colonies, after.colonies, col, 0xE7, 0xED);
            INFO("colony " << col << " production differs at " << joined(queue) << joined(progress) << joined(buildings)
                           << joined(pops) << joined(output));
            CHECK(pops.empty());
            CHECK(output.empty());
            CHECK(queue.empty());
            CHECK(progress.empty());
            CHECK(buildings.empty());
        }
        // The last completed item, whose notice waits for the next visit to the colony.
        for (int col = 0; col < ours.num_colonies; ++col) {
            const int completed = ours.colonies.i16(col, kColonyCompleted);
            const int recorded = after.colonies.i16(col, kColonyCompleted);
            const bool told = recorded == -1 && players.contains(after.colonies.i8(col, 0));
            INFO("colony " << col << " last completed item " << completed << ", the original's " << recorded);
            CHECK((told || completed == recorded));
        }
        // The race picks in use and the ones chosen again, for every empire.
        for (int p = 0; p < ours.num_players; ++p) {
            const auto picks = record_diff(ours.players, after.players, p, 0x89F, 0x8DF);
            INFO("player " << p << " race picks differ after the turn at " << joined(picks));
            CHECK(picks.empty());
        }
        for (const int p : empire_orders) {
            // Tax rate, treasury, freighters, command points and the outputs of the empire.
            auto diff = record_diff(ours.players, after.players, p, 0x31, 0x42);
            const auto output = record_diff(ours.players, after.players, p, 0xAA, 0xB6);
            diff.insert(diff.end(), output.begin(), output.end());
            INFO("player " << p << " differs after the turn at " << joined(diff));
            CHECK(diff.empty());
            for (int col = 0; col < ours.num_colonies; ++col) {
                if (ours.colonies.i8(col, 0) == p) {
                    const auto record = record_diff(ours.colonies, after.colonies, col, 0xE7, 0x114);
                    INFO("colony " << col << " differs after the turn at " << joined(record));
                    CHECK(record.empty());
                }
            }
        }
        if (leader_orders) {
            check_leaders(after, "after the turn");
        }
        for (int ship = 0; c.monster_star != -1 && ship < ours.num_ships; ++ship) {
            if (ours.ships.i8(ship, 0x63) == sim::kLayout8.code(sim::kPayingMonster)) {
                auto diff = record_diff(ours.ships, after.ships, ship);
                std::erase_if(diff, [](const std::string& d) { return d.starts_with("+0x72 "); });
                INFO("monster ship " << ship << " after the turn differs at " << joined(diff));
                CHECK(diff.empty());
            }
        }
        for (const int ship : ordered_ships) {
            // Mode, trip and position (+0x64..+0x6E): the crew experience (+0x72) grows by one in the original's turn
            // for every ship and is a gap of the turn port (found here, docs/re/fleet-movement.md).
            const auto diff = record_diff(ours.ships, after.ships, ship, 0x64, 0x6E);
            INFO("ship " << ship << " differs after the turn at " << joined(diff));
            CHECK(diff.empty());
        }
        for (const int sh : touched_ships) {
            // Two bytes belong to later turn steps that are not ported: the crew experience (+0x72, step 27) and the
            // "new this turn" flag (+0x80), which the original's turn clears again.
            auto diff = record_diff(ours.ships, after.ships, sh);
            std::erase_if(diff,
                          [](const std::string& d) { return d.starts_with("+0x72 ") || d.starts_with("+0x80 "); });
            INFO("ship record " << sh << " after the turn differs at " << joined(diff));
            CHECK(diff.empty());
        }
        if (!c.skip_treasury_after.empty()) {
            std::cout << std::format("order case {}: treasury after the turn not compared:{}\n", c.name,
                                     c.skip_treasury_after);
            continue;
        }
        for (const int p : players) {
            CHECK(ours.players.u32(p, 0x32) == after.players.u32(p, 0x32));
        }
        std::cout << std::format("order case {}: production and treasury equal after the turn\n", c.name);
    }
}

// The ways to found a colony (docs/re/colonise-question.md, issues #204 and #255): one turn from START (a ship with a
// colonise order on its way or waiting, a colony base nearly finished), then the answers as commands; every record the
// commands change must equal the original's save taken after the answers. Case file OPENMOO2_COLONISE_CASES, one case
// per line: NAME START.GAM AFTER.GAM <command text>[; <text>...] (paths relative to the file; the original's AFTER save
// is taken with the generator pinned to the START's state). The word "now" in place of the first command leaves the
// turn out (the fleet panel's buttons).
TEST_CASE("commands: the colonise answer gives the original's records", "[commands][data]") {
    const std::string cases_file = content::environment_variable("OPENMOO2_COLONISE_CASES");
    if (cases_file.empty()) {
        SKIP("OPENMOO2_COLONISE_CASES is not set");
    }
    const auto file =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    std::ifstream in(cases_file);
    std::string line;
    int checked = 0;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string name, start, after;
        words >> name >> start >> after;
        if (name.empty() || name[0] == '#') {
            continue;
        }
        INFO("case " << name);
        const fs::path dir = fs::path(cases_file).parent_path();
        sim::TurnState ours = state_of(dir / start);
        bool turn = true;
        std::vector<sim::Command> commands;
        for (std::string text; std::getline(words, text, ';');) {
            text.erase(0, text.find_first_not_of(' '));
            if (text == "now") {
                turn = false;
                continue;
            }
            const auto command = sim::parse_command(text);
            INFO("command " << text);
            REQUIRE(command.has_value());
            commands.push_back(*command);
        }
        REQUIRE(!commands.empty());
        if (turn) {
            REQUIRE(sim::run_turn(ours, *rules).ok);
        }
        const sim::TurnState before = ours;
        for (const sim::Command& command : commands) {
            const sim::CommandResult r = sim::apply_command(ours, *rules, command);
            INFO(sim::to_text(command) << ": " << r.message);
            REQUIRE(r.ok());
        }
        if ((state_of(dir / after).reports_done & 1) != 0 && (ours.reports_done & 1) == 0) {
            sim::read_turn_windows(ours, *rules, 0);  // the player clicked the rest away before he saved
        }
        const sim::TurnState want = state_of(dir / after);
        const auto same = [&](std::string_view what, const sim::RecordTable& was, const sim::RecordTable& a,
                              const sim::RecordTable& b, int count, int from, int to) {
            for (int i = 0; i < count; ++i) {
                if (record_diff(was, a, i, from, to).empty()) {
                    continue;  // the commands did not touch it
                }
                auto diff = record_diff(a, b, i, from, to);
                if (what == "ship") {
                    std::erase_if(diff, [](const std::string& d) { return d.starts_with("+0x72 "); });
                }
                INFO(what << " " << i << " differs at " << joined(diff));
                CHECK(diff.empty());
            }
        };
        same("ship", before.ships, ours.ships, want.ships, ours.num_ships, 0, -1);
        same("planet", before.planets, ours.planets, want.planets, ours.num_planets, 0, -1);
        same("colony", before.colonies, ours.colonies, want.colonies, sim::kColonySlotCount, 0, -1);
        same("star", before.stars, ours.stars, want.stars, ours.num_stars, 0x14, 0x40);
        for (int p = 0; p < ours.num_players; ++p) {
            CHECK(ours.players.u32(p, 0x32) == want.players.u32(p, 0x32));
        }
        CHECK(ours.num_colonies == want.num_colonies);
        CHECK(ours.colonise_done == want.colonise_done);
        if (ours.players.u8(0, 0x5A1) ==
            0xFF) {  // else a leader's offer is still open, which the original had answered
            CHECK((ours.reports_done & 1) == (want.reports_done & 1));
        }
        ++checked;
    }
    CHECK(checked > 0);
}
