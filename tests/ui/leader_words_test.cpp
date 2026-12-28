// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sentences about the leaders' skills (#469): the numbers of the rules, both languages, no promise for a skill
// without a known effect, and room for all of them on the card.
#include "openmoo2/ui/leader_words.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/leaders_screen.hpp"

using namespace openmoo2;

namespace {

sim::LeaderRules leader_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::LeaderRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

}  // namespace

TEST_CASE("leader words: every skill has a sentence in both languages", "[ui][leaders]") {
    const sim::LeaderRules rules = leader_rules();
    std::set<std::string> english;
    for (std::uint8_t skill = 0; skill < sim::kLeaderSkillCount; ++skill) {
        CAPTURE(skill);
        const ui::SkillHolder holder{.kind = rules.skills[skill][0] == 1 ? 0U : 1U, .level = 3, .at_post = true};
        const std::string en = ui::skill_words(rules, skill, holder, Language::english);
        const std::string de = ui::skill_words(rules, skill, holder, Language::german);
        CHECK_FALSE(en.empty());
        CHECK_FALSE(de.empty());
        CHECK(en != de);
        CHECK(en.find('?') == std::string::npos);
        CHECK(de.find('?') == std::string::npos);
        english.insert(en);
    }
    CHECK(english.size() == sim::kLeaderSkillCount - 1);  // only the two without a known effect say the same
    CHECK(ui::skill_words(rules, 54, {}, Language::english).empty());
}

TEST_CASE("leader words: the two skills against spies follow the bug fixes (#811, #812, #813)",
          "[ui][leaders][fixes]") {
    const auto words = [](std::vector<std::string> fixes, std::uint8_t skill, std::int32_t level, Language language,
                          bool at_post = true, std::size_t kind = 1) {
        sim::LeaderRules rules = leader_rules();
        sim::apply_rule_fixes(rules, fixes);
        return ui::skill_words(rules, skill, {.kind = kind, .level = level, .at_post = at_post}, language);
    };
    const std::string hunter = "fix.leaders.spy_hunter";
    const std::string guard = "fix.leaders.mind_reader_guard";
    const std::string full = "fix.leaders.mind_reader_level";
    constexpr std::uint8_t kPlainHunter = 0, kBetterHunter = 1, kPlainReader = 48, kBetterReader = 49;
    const auto en = Language::english;
    CHECK(words({}, kPlainHunter, 1, en) == "Telepaths cannot take over the colony.");
    CHECK(words({hunter}, kPlainHunter, 1, en) == "Keeps telepaths off; 4% a turn to catch a spy.");
    CHECK(words({guard}, kPlainHunter, 1, en) == "No effect in the game is known.");
    CHECK(words({hunter, guard}, kPlainHunter, 1, en) == "4% chance each turn to catch a spy.");
    CHECK(words({hunter, guard, full}, kBetterHunter, 1, en) == words({}, kBetterHunter, 1, en));
    CHECK(words({}, kPlainReader, 0, en) == "Defends against spies from the next level on.");
    CHECK(words({}, kPlainReader, 1, en) == "Defends against foreign spies with +2.");
    CHECK(words({full}, kPlainReader, 0, en) == "Defends against foreign spies with +2.");
    CHECK(words({full}, kBetterReader, 1, en) == "Defends against foreign spies with +6.");
    CHECK(words({guard}, kPlainReader, 0, en) == "Telepaths cannot take over the colony.");
    CHECK(words({guard, full}, kPlainReader, 0, en) == "Defends against spies (+2), keeps telepaths off the colony.");
    // In the pool or on the way the guard does not work yet, the defence does; a ship officer has no colony to guard.
    CHECK(words({guard, full}, kPlainReader, 0, en, false) ==
          "Defends against spies (+2), at a colony also against telepaths.");
    CHECK(words({guard}, kPlainReader, 0, en, false) == "Keeps telepaths off when posted to a colony.");
    CHECK(words({guard, full}, kPlainReader, 0, en, false, 0) == "Defends against foreign spies with +2.");
    CHECK(words({full}, kPlainReader, 0, en, false) == "Defends against foreign spies with +2.");
    for (const auto& fixes : {std::vector<std::string>{}, {hunter}, {guard}, {full}, {hunter, guard, full}}) {
        for (const std::uint8_t skill : {kPlainHunter, kBetterHunter, kPlainReader, kBetterReader}) {
            for (const bool at_post : {false, true}) {
                CHECK(words(fixes, skill, 1, Language::german, at_post) != words(fixes, skill, 1, en, at_post));
            }
        }
    }
}

TEST_CASE("leader words: the numbers are those of the rules", "[ui][leaders]") {
    const sim::LeaderRules rules = leader_rules();
    const auto at = [&](std::uint8_t skill, std::int32_t level, std::size_t kind = 1) {
        return ui::skill_words(rules, skill, {.kind = kind, .level = level, .at_post = true}, Language::english);
    };
    CHECK(at(12, 3) == "Raises food output by 40%.");
    CHECK(at(13, 3) == "Raises food output by 60%.");
    CHECK(at(10, 0) == "New leaders cost 60 BC less and come more often.");
    // The original prints 2, 7, 3 and 2 here; its rules use other numbers.
    CHECK(at(48, 0) == "Defends against spies from the next level on.");
    CHECK(at(48, 4) == "Defends against foreign spies with +8.");
    CHECK(at(43, 0) == "Morale is 10% higher.");
    CHECK(at(43, 2) == "Morale is 25% higher.");
    CHECK(at(30, 4, 0) == "The fleet flies 2 parsecs a turn farther.");
    CHECK(at(30, 3, 0) == "The fleet flies 1 parsec a turn farther.");
    // Commandos: on a ship for the landing, at a colony for its defence.
    CHECK(at(2, 1, 0) == "Landing troops get +10, boarding parties +4.");
    CHECK(at(3, 1, 0) == "Landing troops get +15, boarding parties +6.");
    CHECK(at(2, 1) == "Ground troops defend with +4.");
    CHECK(at(46, 5).find('5') == std::string::npos);  // no known effect, no number
}

TEST_CASE("leader words: the skill for more damage names every weapon it counts for (#1381, #760)", "[ui][leaders]") {
    constexpr std::uint8_t kMoreDamage = 34;
    const auto words = [](const std::vector<std::string>& switches, Language language) {
        sim::LeaderRules rules = leader_rules();
        sim::apply_rule_fixes(rules, switches);
        return ui::skill_words(rules, kMoreDamage, {.kind = 0, .level = 1, .at_post = true}, language);
    };
    CHECK(words({}, Language::english) == "The weapons of the ships do 10% more damage.");
    CHECK(words({}, Language::german).starts_with("Die Waffen der Schiffe wirken 10 % "));
    const std::vector<std::string> on{"opt.combat.officers_help_fighters"};
    CHECK(words(on, Language::english) == "The weapons of the fleet and its fighters do 10% more damage.");
}

TEST_CASE("leader words: what works at the post only says so", "[ui][leaders]") {
    const sim::LeaderRules rules = leader_rules();
    const ui::SkillHolder there{.kind = 1, .level = 0, .at_post = true, .star = "Here"};
    const ui::SkillHolder idle{.kind = 1, .level = 0};
    const ui::SkillHolder officer{.kind = 0, .level = 0};
    CHECK(ui::skill_words(rules, 12, there, Language::english) == "Here: Raises food output by 10%.");
    CHECK(ui::skill_words(rules, 12, idle, Language::english) ==
          "Raises food output by 10%. Takes effect at a colony.");
    CHECK(ui::skill_words(rules, 12, idle, Language::german) ==
          "Bringt 10 % mehr Nahrung. Wirkt erst bei einer Kolonie.");
    CHECK(ui::skill_words(rules, 52, officer, Language::english) ==
          "The beam weapons of the fleet hit better (+5). Takes effect aboard a ship.");
    CHECK(ui::skill_words(rules, 52, {.kind = 0, .level = 0, .at_post = true}, Language::english) ==
          "The beam weapons of the fleet hit better (+5).");
    CHECK(ui::skill_words(rules, 36, idle, Language::english) ==
          "Adds 5 research points every turn.");  // from the hire on
}

TEST_CASE("leader words: every sentence fits into two lines of the card (needs MOO2_LBX_DIR)", "[ui][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto fonts = assets.fonts();
    REQUIRE(fonts);
    sim::LeaderRules rules = leader_rules();
    SECTION("with the bug fixes that change the words") {
        const std::vector<std::string> fixes =
            GENERATE(std::vector<std::string>{"fix.leaders.spy_hunter"},
                     std::vector<std::string>{"fix.leaders.mind_reader_guard"},
                     std::vector<std::string>{"opt.combat.officers_help_fighters"},
                     std::vector<std::string>{"fix.leaders.spy_hunter", "fix.leaders.mind_reader_guard",
                                              "fix.leaders.mind_reader_level"});
        sim::apply_rule_fixes(rules, fixes);
    }
    SECTION("without them") {}
    const std::int32_t width = ui::LeadersLayout::for_width(1280, true).card_box().w - 46;
    const render::TextStyle style{.font = 2, .hspace = 1};
    for (const Language language : {Language::english, Language::german}) {
        for (std::uint8_t skill = 0; skill < sim::kLeaderSkillCount; ++skill) {
            for (std::int32_t level = 0; level < 6; ++level) {
                for (const std::size_t kind : {std::size_t{0}, std::size_t{1}}) {
                    if (rules.skills[skill][0] != 0 && (rules.skills[skill][0] == 1) != (kind == 0)) {
                        continue;
                    }
                    for (const bool at_post : {false, true}) {
                        const std::string text = ui::skill_words(
                            rules, skill, {.kind = kind, .level = level, .at_post = at_post, .star = "Moorabbinum XX"},
                            language);
                        CAPTURE(text);
                        const auto lines = ui::card_lines(**fonts, style, text, width);
                        CHECK(lines.size() <= 2);
                        CHECK(std::ranges::all_of(
                            lines, [&](const auto& l) { return render::text_width(**fonts, style, l) <= width; }));
                    }
                }
            }
        }
    }
}
