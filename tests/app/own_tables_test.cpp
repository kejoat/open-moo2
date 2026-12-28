// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's own rule tables with numbers beyond a limit: the program opens, the numbers are limited and named, sums
// stop as with mods (#2078). Copies of the program's tables, no game data.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/content/paths.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

TEST_CASE("own rule tables beyond a limit: the program opens and says which number counts as what (#2078)",
          "[app][rules]") {
    const fs::path root = test::unique_root("own-tables") / "rules";
    fs::remove_all(root);
    fs::create_directories(root.parent_path());
    fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", root, fs::copy_options::recursive);
    // More leaders of a kind than the game has places for.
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
    CHECK(app::play_rules(session)->turn.design.stop_sums);
    // The program's own tables: nothing to say, and sums as before.
    options.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    limited.clear();
    const auto shipped = app::load_rules(options, &limited);
    REQUIRE(shipped.has_value());
    CHECK(limited.empty());
    session.rules = *shipped;
    CHECK_FALSE(app::play_rules(session)->turn.design.stop_sums);
}
