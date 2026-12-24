// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The rules of a campaign's maps (#1029): a map with a fixed seed stays the galaxy its author saw, whatever repairs of
// the galaxy generator a later program recommends.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "campaign_support.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_options.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;

namespace {

// Recommended repairs that change the galaxy and came after format 1.0. They stay out of its maps with a fixed seed: an
// author names them in "options". Whoever adds such a switch writes it down here, after reading docs/design/campaign.md
// (\"recommended\" grows with the program, a map with a fixed seed does not).
constexpr std::array<std::string_view, 0> kNotInFormat10{};

bool holds(const auto& list, std::string_view id) {
    return std::ranges::find(list, id) != list.end();
}

// The small campaign with other rules.
Campaign with_rules(const std::string& rules) {
    const ReadResult r = read_campaign(
        test::with(test::small_campaign(), "\"start\": \"first\",", "\"start\": \"first\", \"rules\": " + rules + ","));
    INFO(sentences_of(r.problems));
    REQUIRE(r.campaign);
    return *r.campaign;
}

}  // namespace

TEST_CASE("campaign options: a new repair of the galaxy generator is decided for maps with a fixed seed (#1029)",
          "[campaign][rules]") {
    const auto registry = sim::rule_option_registry();
    const auto recommended = sim::preset_options(registry, sim::RuleMode::remake, sim::RulePreset::recommended);
    for (const std::string& id : recommended) {
        if (changes_galaxy(id)) {
            INFO(id << " changes the galaxy of a seed and is recommended. It must not reach the maps of campaigns that "
                       "exist: write it into kNotInFormat10 of this file");
            CHECK(holds(generator_repairs(), id) != holds(kNotInFormat10, id));
        }
    }
    for (const std::string_view id : generator_repairs()) {
        INFO(id);
        CHECK(changes_galaxy(id));
        const sim::RuleOptionDef* def = sim::find_rule_option(registry, id);
        REQUIRE(def != nullptr);
        CHECK(sim::selectable_in(*def, sim::RuleMode::remake));
    }
    CHECK_FALSE(changes_galaxy("fix.ui.queue_moves"));
}

TEST_CASE("campaign options: a map with a fixed seed has the generator of its format, everything else is of today",
          "[campaign][rules]") {
    const Campaign c = with_rules(
        R"({ "preset": "recommended", "options": ["opt.galaxy.no_space_monsters", "-fix.ui.queue_moves"] })");
    Map map = c.station("first")->map;
    REQUIRE(map.seed);
    const std::vector<std::string> fixed = options_for(c, map);
    CHECK(std::ranges::is_sorted(fixed));
    for (const std::string& id : fixed) {
        INFO(id);
        CHECK((!changes_galaxy(id) || holds(generator_repairs(), id) || id == "opt.galaxy.no_space_monsters"));
    }
    for (const std::string_view id : generator_repairs()) {
        CHECK(holds(fixed, id));
    }
    CHECK(holds(fixed, "fix.combat.sphere_reach"));
    CHECK(holds(fixed, "opt.galaxy.no_space_monsters"));
    CHECK_FALSE(holds(fixed, "fix.ui.queue_moves"));
    // Another galaxy in every run: the rules of today.
    map.seed.reset();
    CHECK(options_for(c, map) == c.rule_options);
    CHECK_FALSE(holds(c.rule_options, "fix.ui.queue_moves"));

    // A program that recommends less or more for the generator makes the same map.
    Campaign other = c;
    std::erase(other.rule_options, "fix.galaxy.nebula_mark");
    other.rule_options.emplace_back("opt.galaxy.wide");
    map.seed = 7;
    CHECK(options_for(other, map) == fixed);

    // What the file takes away stays away, and "none" has no repair of the generator.
    CHECK_FALSE(
        holds(options_for(with_rules(R"({ "options": ["-fix.galaxy.nebula_mark"] })"), map), "fix.galaxy.nebula_mark"));
    const std::vector<std::string> none =
        options_for(with_rules(R"({ "preset": "none", "options": ["-fix.ui.queue_moves"] })"), map);
    CHECK(std::ranges::none_of(none, [](const std::string& id) { return changes_galaxy(id); }));
    CHECK(none.size() + 1 == sim::read_saved_options(sim::rule_option_registry(), {}).size());
}
