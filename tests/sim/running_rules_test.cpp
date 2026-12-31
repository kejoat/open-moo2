// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which rules of a running game may change (#1094): every switch has a mark, a preset touches only the open ones, a
// save says what its game has never seen, and what a change has to put right.
#include "openmoo2/sim/running_rules.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_lines.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2::sim;
using Ids = std::vector<std::string>;

namespace {

bool holds(const Ids& ids, std::string_view id) {
    return std::ranges::find(ids, id) != ids.end();
}

Ids recommended() {
    return preset_options(rule_option_registry(), RuleMode::remake, RulePreset::recommended);
}

}  // namespace

TEST_CASE("running rules: the page tells as many switches and marks as there are (#2328)", "[sim][rules][running]") {
    std::ifstream in(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "docs" / "design" / "rule-options.md",
                     std::ios::binary);
    REQUIRE(in);
    const std::string page{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    const auto registry = rule_option_registry();
    const auto marked = [&](RunningMark mark) {
        return std::ranges::count_if(registry, [&](const RuleOptionDef& d) { return running_mark(d.id) == mark; });
    };
    for (const std::string& words :
         {std::format("{} entries today", registry.size()),
          std::format("can be switched both ways, {} today", marked(RunningMark::open)),
          std::format("`game_made` (it counts only while a game is made, {})", marked(RunningMark::game_made)),
          std::format("would not fit the other rule, {})", marked(RunningMark::does_not_fit)),
          std::format("changes nothing in the Remake, {})", marked(RunningMark::no_effect)),
          std::format("`remake_always` in the registry, {} today",
                      std::ranges::count_if(registry, &RuleOptionDef::remake_always))}) {
        CAPTURE(words);
        CHECK(page.find(words) != std::string::npos);
    }
}

TEST_CASE("running rules: every switch has a mark; without one it is locked and this test fails (#1094)",
          "[sim][rules][running]") {
    INFO(
        "A new switch: read every place that asks it, then give it a mark in src/sim/src/running_rules.cpp "
        "(docs/design/rule-options.md \"Rules of a running game\"). In doubt it is locked.");
    CHECK(check_running_marks(rule_option_registry()).empty());
    // One that nobody has judged.
    std::vector<RuleOptionDef> more(rule_option_registry().begin(), rule_option_registry().end());
    more.push_back({"opt.zone.new", RuleOptionKind::opt, false, true, "N", "N", "h", "h"});
    CHECK(running_mark("opt.zone.new") == RunningMark::not_judged);
    CHECK(check_running_marks(more).find("opt.zone.new") != std::string::npos);
    // A mark that is left over.
    more.assign(rule_option_registry().begin() + 1, rule_option_registry().end());
    CHECK(check_running_marks(more).find("belongs to no switch") != std::string::npos);
}

TEST_CASE("rules: every switch has one short sentence in both languages (S150)", "[sim][rules][running]") {
    INFO(
        "A new switch: write what it does in one sentence of at most about 85 letters into src/sim/src/rule_lines.cpp; "
        "the test with the player's data measures it.");
    CHECK(check_rule_lines(rule_option_registry()).empty());
    CHECK(rule_line("fix.no.such_switch") == nullptr);
    for (const RuleOptionDef& d : rule_option_registry()) {
        INFO(d.id);
        CHECK(rule_line(d.id)->en.ends_with('.'));
        CHECK(rule_line(d.id)->de.ends_with('.'));
        CHECK(rule_line(d.id)->en.size() <= 92);
    }
}

// One thing, one word (docs/design/menus.md, "Words"): no rule text brings back the other ones (#1936).
TEST_CASE("rule texts: a thing has one name in every switch", "[sim][rules]") {
    constexpr std::array<std::string_view, 12> kNot{"Schnellkampf",        "schnellen Kampf", "schnellen Kämpfen",
                                                    "einfachen Kämpfen",   "Einfache Kämpfe", "einfache Kämpfe",
                                                    "automatischen Kampf", "Schlacht",        "Computerspieler",
                                                    "schwarzes Loch",      "quick battle",    "automatic battle"};
    for (const RuleOptionDef& d : rule_option_registry()) {
        const RuleLine* const line = rule_line(d.id);
        REQUIRE(line != nullptr);
        for (const std::string_view text : {d.name_en, d.name_de, d.help_en, d.help_de, line->en, line->de}) {
            for (const std::string_view word : kNot) {
                INFO(d.id << ": " << text);
                CHECK(text.find(word) == std::string_view::npos);
            }
        }
    }
}

TEST_CASE("running rules: the ways of one rule are open or locked together (#1094, #756)", "[sim][rules][running]") {
    const auto registry = rule_option_registry();
    for (const RuleChoice& choice : rule_choices()) {
        INFO(choice.name_en);
        const std::string_view one = choice.ways[1].id;
        const std::string_view other = choice.ways[2].id;
        CHECK(running_mark(one) == running_mark(other));
        // From one way to the other, by a click and by a preset: never both.
        Ids rules{std::string{one}};
        set_rule_choice(rules, choice, 2);
        CHECK(rule_changes({std::string{one}}, rules).on == Ids{std::string{other}});
        CHECK(rule_changes({std::string{one}}, rules).off == Ids{std::string{one}});
        // A choice that is locked in a running game stays as the game has it (#1887).
        const bool open = running_mark(one) == RunningMark::open;
        CHECK(with_open_ones(registry, {std::string{one}}, rules) == (open ? rules : Ids{std::string{one}}));
        CHECK(validate_rule_options(registry, RuleMode::remake, rules).has_value());
    }
}

TEST_CASE("running rules: what the making of a game has settled is locked (#1094)", "[sim][rules][running]") {
    for (const RuleOptionDef& d : rule_option_registry()) {
        INFO(d.id);
        if (d.id.starts_with("opt.galaxy.") || d.id.starts_with("fix.galaxy.")) {
            CHECK(running_mark(d.id) != RunningMark::open);
        }
    }
    CHECK(running_mark("fix.galaxy.nebula_mark") == RunningMark::does_not_fit);
    CHECK(running_mark("opt.galaxy.no_orion") == RunningMark::does_not_fit);
    CHECK(running_mark("fix.invaders.tables_in_save") == RunningMark::does_not_fit);
    CHECK(running_mark("opt.newgame.post_warp_start") == RunningMark::game_made);
    CHECK(running_mark("opt.newgame.room_for_ships") == RunningMark::game_made);
    CHECK(running_mark("fix.ai.plan_owner") == RunningMark::open);
    CHECK(running_mark("fix.colony.refit_taken_back") == RunningMark::open);
}

TEST_CASE("running rules: a preset changes the open ones only (#1094)", "[sim][rules][running]") {
    const auto registry = rule_option_registry();
    const Ids now{"fix.galaxy.nebula_mark", "fix.ui.score_icons", "opt.galaxy.wide"};
    CHECK(with_open_ones(registry, now, {}) == Ids{"fix.galaxy.nebula_mark", "opt.galaxy.wide"});
    const Ids all = with_open_ones(registry, now, recommended());
    CHECK(holds(all, "opt.galaxy.wide"));
    CHECK(holds(all, "fix.colony.refit_taken_back"));
    CHECK_FALSE(holds(all, "fix.galaxy.generator_quirks"));  // recommended, but this galaxy was made without it
    CHECK(std::ranges::is_sorted(all));
    const RuleChanges changes = rule_changes(now, {"fix.ui.score_icons", "fix.ui.spy_points", "opt.galaxy.wide"});
    CHECK(changes.on == Ids{"fix.ui.spy_points"});
    CHECK(changes.off == Ids{"fix.galaxy.nebula_mark"});
    CHECK(changes.size() == 2);
    CHECK(rule_changes(now, now).empty());
}

TEST_CASE("running rules: a save brings back every single change as it was made (#1094, #1030, #1062)",
          "[sim][rules][running]") {
    const auto registry = rule_option_registry();
    for (const Ids& start : {recommended(), Ids{}, Ids{"fix.colony.base_needs_place"}}) {
        for (const RuleOptionDef& d : registry) {
            if (running_mark(d.id) != RunningMark::open) {
                continue;
            }
            Ids changed = start;
            if (holds(start, d.id)) {
                std::erase(changed, d.id);
            } else {
                changed.emplace_back(d.id);
                std::ranges::sort(changed);
            }
            INFO(d.id << ", " << start.size() << " at first");
            const Ids saved = saved_options(registry, changed);
            CHECK(read_saved_options(registry, saved) == changed);
            CHECK(newer_options(registry, saved).empty());
        }
    }
}

TEST_CASE("running rules: what came after a game was begun is new to it and off (#1094)", "[sim][rules][running]") {
    const auto registry = rule_option_registry();
    // The program of before did not know one of today's repairs.
    constexpr std::string_view kLater = "fix.colony.refit_taken_back";
    const std::vector<RuleOptionDef> today(registry.begin(), registry.end());
    std::vector<RuleOptionDef> before = today;
    std::erase_if(before, [&](const RuleOptionDef& d) { return d.id == kLater; });
    const Ids then = preset_options(before, RuleMode::remake, RulePreset::recommended);
    for (const Ids& game : {then, Ids{}, Ids{"fix.ui.spy_points"}}) {
        const Ids saved = saved_options(before, game);
        INFO(game.size());
        CHECK_FALSE(holds(read_saved_options(today, saved), kLater));  // nothing changes by itself
        CHECK(newer_options(today, saved) == Ids{std::string{kLater}});
        // Saved again before the player has looked: still new. Once seen, never again.
        const Ids on = read_saved_options(today, saved);
        CHECK(newer_options(today, saved_options(today, on, {std::string{kLater}})) == Ids{std::string{kLater}});
        CHECK(newer_options(today, saved_options(today, on)).empty());
    }
    // A save from before #1094 does not name what it leaves out: a preset of its day has nothing left out on purpose,
    // a game begun with "None" has.
    CHECK(newer_options(today, then) == Ids{std::string{kLater}});
    CHECK(newer_options(today, {}).empty());
    CHECK(newer_options(today, {"fix.ui.spy_points", "-fix.ui.lone_repeat"}).empty());
}

TEST_CASE("running rules: an attack of a monster that was told is not told again (#1094)", "[sim][rules][running]") {
    constexpr int kSlot = 20, kToldWord = 7;
    TurnState state;
    state.num_players = 0;
    const auto attacked = [&] {
        state.events.w8(kSlot, 1, ev_run_news);
        state.events.w16(kSlot, 3, 5);
        state.events.w16(kSlot, 5, 0xFFFF);
        state.events.w16(kSlot, kToldWord, 0xFFFF);
    };
    attacked();
    const TurnRules rules;
    settle_changed_rules(state, rules, {.on = {"fix.ui.spy_points"}});
    CHECK(state.events.i16(kSlot, kToldWord) == -1);  // another switch: nothing to do
    settle_changed_rules(state, rules, {.off = {"fix.events.monster_news"}});
    CHECK(state.events.i16(kSlot, kToldWord) == -1);
    settle_changed_rules(state, rules, {.on = {"fix.events.monster_news"}});
    CHECK(state.events.i16(kSlot, kToldWord) == 0);
}

// A switch that only Classic asks changes nothing in a Remake game: locked, and its text says where it counts (#1821).
TEST_CASE("running rules: what only Classic asks has no effect in the Remake and says so (#1821)", "[sim][rules]") {
    for (const char* id :
         {"fix.events.arrival_without_zoom", "fix.ui.load_list_month", "fix.ui.load_slot_number", "fix.ui.map_stays",
          "fix.ui.race_selection_custom_button", "fix.ui.right_button_after_load"}) {
        INFO(id);
        CHECK(running_mark(id) == RunningMark::no_effect);
        const RuleOptionDef* rule = find_rule_option(rule_option_registry(), id);
        REQUIRE(rule != nullptr);
        if (!classic_only(id)) {
            CHECK(rule->help_en.find("Only in Classic") != std::string_view::npos);
            CHECK(rule->help_de.find("Nur in Classic") != std::string_view::npos);
        }
    }
}
