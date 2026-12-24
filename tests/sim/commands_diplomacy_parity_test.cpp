// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity of the diplomacy commands with the original 1.31 (docs/re/diplomacy-actions.md "Verification"): the
// same save, the same proposal with the generator pinned to the same state, then the player table compared byte for
// byte with the original's memory after the answer. The cases come from headless runs of the original (the audience
// opened on the diplomacy screen, the generator pinned, the player table read over the REST API right before and right
// after the click on the entry, plus the reply message). Runs only when OPENMOO2_DIPLOMACY_ORDER_CASES names a case
// file; the saves and dumps are the player's own data and never in the repository.
//
// Case file: blocks of
//   case NAME START.GAM BEFORE.bin AFTER.bin SEED MSG_BEFORE MSG_AFTER   (paths relative to the case file; SEED
//   decimal) order <command text>                                                 (one or more) ignore <offset> ...
//   (optional: record offsets known to differ)
//
// The remake does not copy the original's UI-side effects: the reply message is compared by the original's rule (no new
// message, or the same one as before, shows the "not interested" reply).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/assets.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// One block of the case file.
struct DipCase {
    std::string name;
    fs::path start, before, after;
    std::uint32_t seed = 0;
    int msg_before = 0, msg_after = 0;
    std::vector<std::string> orders;
    std::set<int> ignore;
    // "swaplists SEED COUNT TAKE,.. GIVE,.. [EXTRA]": the exchange lists the original built when the audience opened
    // with the generator at SEED (checked on the player table before the click).
    bool has_lists = false;
    std::uint32_t lists_seed = 0;
    // "setstar S OFF VAL", "setcolony C OFF VAL", "setship S OFF VAL": the pokes made in the live game before the case
    // (applied to the saved game first); "expectstar S OFF VAL": a star byte the original has after the order (the
    // hand-over marks).
    struct Poke {
        int table = 0;  // 0 star, 1 colony, 2 ship
        int index = 0;
        int offset = 0;
        int value = 0;
    };
    std::vector<Poke> pokes;
    std::vector<Poke> expect_stars;
    // "table KIND BEFORE.bin AFTER.bin" (stars, planets, colonies, ships): the whole table as the original had it
    // before and after the order; ours starts from "before" and must equal "after" byte for byte (the whole-save
    // parity).
    struct WholeTable {
        std::string kind;
        fs::path before, after;
    };
    std::vector<WholeTable> tables;
    int lists_extra = 0;  // draws the audience made before the lists beyond the two of the greeting (it varies)
    std::vector<std::pair<int, int>> lists;
};

// Parses the case file.
std::vector<DipCase> read_cases(const fs::path& file) {
    std::ifstream in(file);
    std::vector<DipCase> out;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string kind;
        words >> kind;
        if (kind == "case") {
            DipCase c;
            std::string a, b, d;
            words >> c.name >> a >> b >> d >> c.seed >> c.msg_before >> c.msg_after;
            c.start = fs::path(a).is_absolute() ? fs::path(a) : file.parent_path() / a;
            c.before = file.parent_path() / b;
            c.after = file.parent_path() / d;
            out.push_back(std::move(c));
        } else if (kind == "order" && !out.empty()) {
            out.back().orders.push_back(line.substr(line.find("order") + 6));
        } else if (kind == "swaplists" && !out.empty()) {
            std::string take;
            std::string give;
            std::size_t count = 0;
            words >> out.back().lists_seed >> count >> take >> give;
            if (!(words >> out.back().lists_extra)) {
                out.back().lists_extra = 0;
            }
            const auto split = [](const std::string& s) {
                std::vector<int> v;
                std::istringstream part(s);
                std::string item;
                while (std::getline(part, item, ',')) {
                    v.push_back(std::stoi(item));
                }
                return v;
            };
            const auto t = count == 0 ? std::vector<int>{} : split(take);
            const auto g = count == 0 ? std::vector<int>{} : split(give);
            out.back().has_lists = true;
            for (std::size_t k = 0; k < t.size() && k < g.size(); ++k) {
                out.back().lists.emplace_back(t[k], g[k]);
            }
        } else if ((kind == "setstar" || kind == "setcolony" || kind == "setship" || kind == "expectstar") &&
                   !out.empty()) {
            DipCase::Poke p;
            p.table = kind == "setcolony" ? 1 : (kind == "setship" ? 2 : 0);
            words >> p.index >> p.offset >> p.value;
            (kind == "expectstar" ? out.back().expect_stars : out.back().pokes).push_back(p);
        } else if (kind == "table" && !out.empty()) {
            DipCase::WholeTable t;
            std::string a, b;
            words >> t.kind >> a >> b;
            t.before = file.parent_path() / a;
            t.after = file.parent_path() / b;
            out.back().tables.push_back(std::move(t));
        } else if (kind == "ignore" && !out.empty()) {
            int off = 0;
            while (words >> std::hex >> off) {
                out.back().ignore.insert(off);
            }
        }
    }
    return out;
}

// The state's table with the case file's name.
sim::RecordTable& whole_table(sim::TurnState& ts, const std::string& kind) {
    return kind == "stars" ? ts.stars : (kind == "planets" ? ts.planets : (kind == "ships" ? ts.ships : ts.colonies));
}

// The whole file.
std::vector<std::uint8_t> read_bytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace

TEST_CASE("diplomacy commands: the same proposals on the same save give the original's records",
          "[commands][diplomacy][data]") {
    const std::string cases_file = content::environment_variable("OPENMOO2_DIPLOMACY_ORDER_CASES");
    if (cases_file.empty()) {
        SKIP("OPENMOO2_DIPLOMACY_ORDER_CASES is not set");
    }
    const auto file =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    const auto cases = read_cases(cases_file);
    REQUIRE_FALSE(cases.empty());
    // The texts the design routines copy into ship records come from the player's own data (MOO2_LBX_DIR); without
    // them the design lists of an empire that gained a technology differ in their names only.
    std::vector<std::string> hull_names;
    std::vector<std::string> ship_names;
    const std::string lbx_dir = content::environment_variable("MOO2_LBX_DIR");
    if (!lbx_dir.empty()) {
        content::DataFiles files{content::from_utf8(lbx_dir)};
        ui::Assets assets(files);
        if (auto tech = assets.tech_names()) {
            for (const std::size_t k : {542U, 543U, 544U, 545U, 546U, 547U}) {
                hull_names.push_back(k < (*tech)->size() ? (**tech)[k] : std::string{});
            }
        }
        if (auto names = content::load_ship_names(files)) {
            ship_names = std::move(*names);
        }
    }
    for (const DipCase& c : cases) {
        INFO("case " << c.name);
        const auto save = save::read_save_file(c.start);
        REQUIRE(save.has_value());
        auto state = save::to_turn_state(*save, c.start.filename().string());
        REQUIRE(state.has_value());
        sim::TurnState ours = std::move(*state);
        ours.hull_names = hull_names;

        ours.ship_names = ship_names;
        const auto before = read_bytes(c.before);
        const auto after = read_bytes(c.after);
        REQUIRE(before.size() == ours.players.bytes().size());
        REQUIRE(after.size() == before.size());
        ours.players.bytes() = before;
        for (const auto& t : c.tables) {
            const auto bytes = read_bytes(t.before);
            auto& table = whole_table(ours, t.kind);
            REQUIRE(bytes.size() == table.bytes().size());
            table.bytes() = bytes;
        }
        for (const auto& p : c.pokes) {
            (p.table == 0 ? ours.stars : (p.table == 1 ? ours.colonies : ours.ships)).w8(p.index, p.offset, p.value);
        }
        ours.rng.set_seed(c.seed);
        if (c.has_lists) {
            const auto first = sim::parse_command(c.orders.front());
            REQUIRE(first.has_value());
            const auto& ex = std::get<sim::ExchangeTech>(first->order);
            sim::TurnState probe = ours;
            probe.rng.set_seed(c.lists_seed);
            for (int s = 0; s < c.lists_extra; ++s) {
                (void)probe.rng.rnd(1);
            }
            const auto offers = sim::audience_offers(probe, rules->diplomacy, rules->research, first->player, ex.other);
            std::vector<std::pair<int, int>> got;
            for (const auto& [take, give] : offers.exchange) {
                got.emplace_back(take, give);
            }
            if (got != c.lists) {
                for (const auto& [t, g] : got) {
                    std::cout << " ours " << t << "->" << g;
                }
                std::cout << "\n";
                for (const auto& [t, g] : c.lists) {
                    std::cout << " orig " << t << "->" << g;
                }
                std::cout << "\n";
            }
            CHECK(got == c.lists);
            std::cout << "[" << c.name << "] exchange lists: " << got.size() << " lines, original " << c.lists.size()
                      << (got == c.lists ? ", equal" : ", DIFFER") << "\n";
        }
        sim::CommandResult last;
        for (const std::string& text : c.orders) {
            const auto command = sim::parse_command(text);
            REQUIRE(command.has_value());
            last = sim::apply_command(ours, *rules, *command);
            INFO(text << ": " << last.message);
            REQUIRE(last.ok());
        }
        for (const auto& p : c.expect_stars) {
            CHECK(ours.stars.u8(p.index, p.offset) == p.value);
        }
        std::size_t table_diffs = 0;
        for (const auto& t : c.tables) {
            const auto original = read_bytes(t.after);
            const auto& table = whole_table(ours, t.kind);
            std::size_t diff = 0;
            for (std::size_t k = 0; k < original.size() && k < table.bytes().size(); ++k) {
                if (original[k] != table.bytes()[k]) {
                    std::cout << "  [" << c.name << "] " << t.kind << " +0x" << std::hex << k << " ours "
                              << static_cast<int>(table.bytes()[k]) << " original " << static_cast<int>(original[k])
                              << std::dec << "\n";
                    ++diff;
                }
            }
            CHECK(diff == 0);
            table_diffs += diff;
        }
        if (!c.tables.empty()) {
            std::cout << "[" << c.name << "] whole tables (" << c.tables.size() << "): " << table_diffs
                      << " byte(s) differ\n";
        }
        const int record = ours.players.record_size();
        std::vector<std::string> wrong;
        const auto& mine = ours.players.bytes();
        for (std::size_t k = 0; k < mine.size(); ++k) {
            if (mine[k] != after[k] && c.ignore.count(static_cast<int>(k % static_cast<std::size_t>(record))) == 0) {
                wrong.push_back(std::format("p{} +0x{:X} ours {:02X} original {:02X}",
                                            k / static_cast<std::size_t>(record), k % static_cast<std::size_t>(record),
                                            mine[k], after[k]));
            }
        }
        for (const std::string& w : wrong) {
            std::cout << "  [" << c.name << "] " << w << "\n";
        }
        CHECK(wrong.empty());
        // The reply: no new message, or the one shown before, becomes the "not interested" reply.
        // Demands, gifts and exchanges write their answer straight into the message word: no comparison with the last
        // one.
        const bool direct = c.orders.back().starts_with("demand") || c.orders.back().starts_with("gift") ||
                            c.orders.back().starts_with("exchange") || c.orders.back().starts_with("spy-mode") ||
                            c.orders.back().starts_with("spies");
        const int shown = direct ? (last.reply == 0 ? c.msg_before : last.reply)
                                 : ((last.reply == 0 || last.reply == c.msg_before) ? 0x8A : last.reply);
        // 0x82 = the audience ended with "has to leave": the UI decides that from the relations, not the command.
        if (c.msg_after != 0x82) {
            CHECK(shown == c.msg_after);
        }
        std::cout << "[" << c.name << "] reply " << std::hex << last.reply << " shown " << shown << " original "
                  << c.msg_after << std::dec << ", " << wrong.size() << " byte(s) differ\n";
    }
}
