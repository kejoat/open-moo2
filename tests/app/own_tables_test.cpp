// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's own rule tables with numbers beyond a limit: the program opens, the numbers are limited and named, sums
// stop as with mods (#2078). Copies of the program's tables, no game data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../../src/app/src/fleet_handlers.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/rule_changes.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// A copy of the program's tables with more leaders of a kind than the game has places for.
fs::path tables_with_nine_leaders(const std::string& name) {
    const fs::path root = test::unique_root(name) / "rules";
    fs::remove_all(root);
    fs::create_directories(root.parent_path());
    fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", root, fs::copy_options::recursive);
    std::size_t changed = 0;
    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file() || entry.path().filename() != "leaders.rules") {
            continue;
        }
        std::ifstream in(entry.path(), std::ios::binary);
        std::string text{std::istreambuf_iterator<char>(in), {}};
        in.close();
        const std::string key = "value leaders.max_per_kind ";
        const std::size_t at = text.find(key);
        REQUIRE(at != std::string::npos);
        const std::size_t number = at + key.size();
        text.replace(number, text.find_first_not_of("0123456789", number) - number, "9");
        std::ofstream(entry.path(), std::ios::binary) << text;
        ++changed;
    }
    REQUIRE(changed == 1);
    return root;
}

}  // namespace

TEST_CASE("own rule tables beyond a limit: the program opens and says which number counts as what (#2078)",
          "[app][rules]") {
    const fs::path root = tables_with_nine_leaders("own-tables");

    app::Options options;
    options.rules_dir = content::to_utf8(root);
    std::vector<sim::KeptNumber> limited;
    const auto rules = app::load_rules(options, &limited);
    INFO((rules ? std::string{} : rules.error()));
    REQUIRE(rules.has_value());
    REQUIRE(limited.size() == 1);
    CHECK(limited.front().value == 9);
    CHECK(limited.front().highest < 9);
    CHECK(limited.front().used == limited.front().highest);
    CHECK(limited.front().where.find("leaders.rules:") != std::string::npos);
    for (const Language language : {Language::english, Language::german}) {
        const std::string text = app::limited_numbers_text(limited, language);
        CHECK(text.find("leaders.max_per_kind") != std::string::npos);
        CHECK(text.find("9") != std::string::npos);
    }
    app::Session session;
    session.rules = *rules;
    session.game_mode = save::SidecarMode::modern;
    CHECK(app::play_rules(session)->design.stop_sums);
    // The program's own tables: nothing to say, and sums as before.
    options.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    limited.clear();
    const auto shipped = app::load_rules(options, &limited);
    REQUIRE(shipped.has_value());
    CHECK(limited.empty());
    session.rules = *shipped;
    CHECK_FALSE(app::play_rules(session)->design.stop_sums);
}

// Every kind of number with a narrower limit: told once, with the number that is in the file and the one that counts.
TEST_CASE("own rule tables: every number beyond a narrower limit is named once, with what counts (#2078)",
          "[app][rules]") {
    const auto shipped = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(shipped.has_value());
    const RuleFile& base = *shipped->numbers;
    const std::int32_t first_branch = base.find("research.column_order")->at(0, 0);
    struct Case {
        std::string table;
        std::uint32_t row, col;
        std::int32_t value, used;
    };
    const std::vector<Case> cases{
        {"design.hull", 5, 0, 40000, 20000},  // beyond the 16 bits and the narrower price
        {"design.hull", 5, 0, 25000, 20000},
        {"design.hull", 2, 3, 40000, 127},
        {"design.drive", 2, 13, 500, 120},
        {"design.drive", 2, 25, 40000, 250},
        {"design.weapon", 5, 0, 5000, 125},
        {"design.weapon", 5, 0, 40000, 125},
        {"design.weapon", 5, 3, 40000, 32767},
        {"design.ai_hull_min", 2, 0, 40000, 32767},
        {"leaders.max_per_kind", 0, 0, 9, 4},
        {"leaders.max_total", 0, 0, 50, 8},
        {"research.column_order", 0, 1, first_branch, 0},  // twice; which one is missing depends on the table
        {"research.field", 4, 0, 0, 1},                    // no price: it would never be finished (#2087)
        {"research.field", 4, 1, 0, 0},                    // a branch without a repeatable field ends there (#2086)
    };
    for (const Case& c : cases) {
        CAPTURE(c.table, c.row, c.col, c.value);
        const std::vector<std::string> lines{std::format("{} {} {} {}", c.table, c.row, c.col, c.value)};
        auto numbers = with_rule_changes(base, lines);
        REQUIRE(numbers.has_value());
        std::vector<sim::KeptNumber> told;
        const sim::KeptNumbers running(&told);
        const auto read = content::game_rules_of(std::move(*numbers));
        INFO((read ? std::string{} : read.error()));
        REQUIRE(read.has_value());
        REQUIRE(told.size() == 1);
        CHECK(told.front().value == c.value);
        CHECK(told.front().where.find(c.table) != std::string::npos);
        CHECK(told.front().twice == (c.table == "research.column_order"));
        if (!told.front().twice) {
            CHECK(told.front().used == c.used);
        }
    }
}

// The player's own tables are beyond a limit: a mod's own bad number is refused all the same, a good one is taken.
TEST_CASE("own rule tables: a mod's number beyond a limit is still refused beside them (#2078)", "[app][rules]") {
    app::Options options;
    options.rules_dir = content::to_utf8(tables_with_nine_leaders("own-tables-mod"));
    const auto rules = app::load_rules(options);
    REQUIRE(rules.has_value());
    const auto one = [](const char* line) { return RuleChangeLines{std::vector<std::string>{line}}; };
    CHECK(rules->new_game_fault(one("design.hull 5 0 500")) == "");
    CHECK(rules->new_game_fault(one("design.weapon 5 0 5000")).find("design.weapon") != std::string::npos);
    CHECK(rules->new_game_fault(one("design.hull 5 0 25000")).find("design.hull") != std::string::npos);
}

// Without the player's data there is no box: nothing may reach for pictures (#2078).
TEST_CASE("own rule tables beyond a limit: a start without the player's data shows no box and goes on (#2078)",
          "[app][rules]") {
    app::Session session;
    CHECK(app::note_box(session, "words").next == nullptr);

    const fs::path dir = test::unique_root("own-tables-no-data");
    fs::create_directories(dir);
    std::ofstream(dir / "script.txt") << "at 20 key escape\n";
    app::Options o;
    o.rules_dir = content::to_utf8(tables_with_nine_leaders("own-tables-run"));
    o.headless = true;
    o.mute = true;
    o.skip_intro = true;
    o.window_size = {640, 480};
    o.input_script = (dir / "script.txt").string();
    o.save_dir = content::to_utf8(dir / "saves");
    o.settings_file = content::to_utf8(dir / "openmoo2.cfg");
    o.frames = 40;
    CHECK(app::run(o) == 0);
}
