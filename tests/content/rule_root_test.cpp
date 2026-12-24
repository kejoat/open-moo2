// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Finding and loading the rule tables for the program (data/rules): the classic set of the repository, a damaged
// economy table and a missing folder, each with the message the player sees.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <string>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/rule_options.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {
// The rule tables of the repository.
fs::path repo_rules() {
    return fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules";
}
}  // namespace

TEST_CASE("rules: the program finds data/rules from a build folder inside the source tree", "[rules]") {
    const auto root = content::find_rule_root(fs::path(OPENMOO2_SOURCE_DIR) / "local" / "build" / "x" / "src");
    REQUIRE(root.has_value());
    CHECK(fs::equivalent(*root, repo_rules()));
}

TEST_CASE("rules: an explicit folder wins and must hold the classic set", "[rules]") {
    const auto good = content::find_rule_root({}, repo_rules());
    REQUIRE(good.has_value());
    const fs::path empty = test::unique_root("openmoo2-rules-empty");
    fs::create_directories(empty);
    const auto bad = content::find_rule_root({}, empty);
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().find("does not hold the set 'classic-1.31'") != std::string::npos);
}

TEST_CASE("rules: no rule folder gives an error that lists where it looked", "[rules]") {
    const fs::path nowhere = test::unique_root("openmoo2-rules-none");
    // The search goes seven folders up: it must not reach what lies around the test's own folder.
    const fs::path start = nowhere / "a" / "b" / "c" / "d" / "e" / "f" / "g" / "h";
    fs::create_directories(start);
    const auto r = content::find_rule_root(start);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().find("rule tables not found") != std::string::npos);
    CHECK(r.error().find((start / "data" / "rules").string()) != std::string::npos);
}

TEST_CASE("rules: the classic set gives the galaxy and the economy values", "[rules]") {
    const auto rules = content::load_game_rules(repo_rules());
    REQUIRE(rules.has_value());
    CHECK(rules->galaxy.planet_limit == 250);
    CHECK(rules->economy.building_upkeep[16] == 10);
}

TEST_CASE("rules: a damaged economy file is an error naming the table, file and shape", "[rules]") {
    const fs::path dir = test::unique_root("openmoo2-rules-bad");
    fs::create_directories(dir / "classic-1.31");
    fs::copy_file(repo_rules() / "classic-1.31" / "galaxy.rules", dir / "classic-1.31" / "galaxy.rules");
    std::ofstream(dir / "classic-1.31" / "economy.rules")
        << "openmoo2-rules 1\nruleset classic-1.31\ntable economy.mineral_industry 1 4\n 1 2 3 5\n";
    const auto rules = content::load_game_rules(dir);
    REQUIRE_FALSE(rules.has_value());
    CHECK(rules.error().find("economy.mineral_industry") != std::string::npos);
    CHECK(rules.error().find("economy.rules") != std::string::npos);
}

TEST_CASE("rules: the program refuses to start with a clear message when --rules points nowhere", "[rules]") {
    app::Options options;
    options.rules_dir = "no-such-folder";
    const auto rules = app::load_rules(options);
    REQUIRE_FALSE(rules.has_value());
    CHECK(rules.error().find("no-such-folder") != std::string::npos);
    options.rules_dir = (repo_rules()).string();
    CHECK(app::load_rules(options).has_value());
}

// Vanilla guarantee (ADR 0006): with no option on, in Classic ("None") and in Remake (all off), the game plays by the
// vanilla rule set; options change no table, so the sidecar's rule-set hash is the Classic rule set hash.
TEST_CASE("rule options: none on gives the vanilla rule-set hash", "[content][rules]") {
    const auto vanilla = content::load_game_rules(repo_rules());
    REQUIRE(vanilla);
    for (const sim::RuleMode mode : {sim::RuleMode::classic, sim::RuleMode::remake}) {
        const auto reg = sim::rule_option_registry();
        const auto none = sim::validate_rule_options(reg, mode, sim::preset_options(reg, mode, sim::RulePreset::none));
        REQUIRE(none);
        CHECK_FALSE(sim::rules_modified(*none));
        const auto again = content::load_game_rules(repo_rules());
        REQUIRE(again);
        CHECK(again->rules_hash == vanilla->rules_hash);
        CHECK(vanilla->rules_hash.size() == 64);
    }
}

TEST_CASE("rules: the program knows its own tables from the player's (#936)", "[rules]") {
    CHECK(content::shipped_rule_set(repo_rules()));
    const auto own = [](const fs::path& root) {
        const auto rules = content::load_game_rules(root);
        INFO((rules ? std::string{} : rules.error()));
        REQUIRE(rules.has_value());
        return rules->own;
    };
    CHECK_FALSE(own(repo_rules()));

    const fs::path tmp = test::unique_root("openmoo2-own-rules");
    fs::create_directories(tmp);
    fs::copy(repo_rules() / "classic-1.31", tmp / "classic-1.31", fs::copy_options::recursive);
    CHECK_FALSE(own(tmp));  // a copy
    const fs::path council = tmp / "classic-1.31" / "council.rules";
    const auto text_of = [](const fs::path& p) {
        std::ifstream in(p, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    };
    const std::string text = text_of(council);
    const auto put = [&council](const std::string& t) { std::ofstream(council, std::ios::binary) << t; };
    // The other line ends, as another system or a packer writes them.
    std::string plain = text, windows;
    std::erase(plain, '\r');
    for (const char c : plain) {
        windows += c == '\n' ? "\r\n" : std::string(1, c);
    }
    put(windows);
    CHECK_FALSE(own(tmp));
    put(plain);
    CHECK_FALSE(own(tmp));
    // One number changed.
    const std::string line = "value council.interval ";
    const std::size_t at = plain.find(line);
    REQUIRE(at != std::string::npos);
    std::string changed = plain;
    changed.insert(at + line.size(), "1");
    put(changed);
    CHECK(own(tmp));
    // A further file with a table of its own is no copy either.
    put(plain);
    std::ofstream(tmp / "classic-1.31" / "zz.rules") << "openmoo2-rules 1\nruleset classic-1.31\nvalue zz.more 1\n";
    CHECK(own(tmp));
    fs::remove_all(tmp);
}
