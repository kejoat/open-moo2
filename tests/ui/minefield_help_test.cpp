// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's help for the minefield (#759): its numbers are those of the rules and of the battle code, other rule
// tables change them, and every place that shows the record gets the text.
#include "openmoo2/ui/minefield_help.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/minefield.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/info_screen.hpp"

using namespace openmoo2;

namespace {

const std::array<std::string, 6> kHulls{"Qa", "Qb", "Qc", "Qd", "Qe", "Qf"};

bool has(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

sim::CombatRules classic() {
    auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    return rules->combat;
}

}  // namespace

TEST_CASE("minefield help: the numbers are those of the rules, in both languages", "[ui][minefield]") {
    // Measured in the original's own routine (2026-12-24): 150 to 550 in blows of 20, 75 to 275 at once.
    CHECK(sim::minefield_blows(sim::kMinefieldPlayed.least) == 160);
    CHECK(sim::minefield_blows(sim::kMinefieldPlayed.most) == 560);
    CHECK(sim::kMinefieldPlayed.range() == 401);
    CHECK(sim::kMinefieldPlayed.base() == 149);
    CHECK(sim::kMinefieldAutomatic.range() == 201);
    CHECK(sim::kMinefieldAutomatic.base() == 74);
    sim::CombatRules rules = classic();
    for (const Language language : {Language::english, Language::german}) {
        const std::string text = ui::minefield_help(rules, kHulls, language);
        CAPTURE(text);
        CHECK(has(text, language == Language::german ? "Qa 20 %, Qb 30 %, Qc 40 %, Qd 50 %, Qe 80 %, Qf 100 %."
                                                     : "Qa 20%, Qb 30%, Qc 40%, Qd 50%, Qe 80%, Qf 100%."));
        for (const char* number : {"160", "560", "20", "75", "275"}) {
            CHECK(has(text, number));
        }
    }
    // Own rule tables: another chance, one above 100, a class that is never hit.
    rules.net_chance[0] = 5;
    rules.net_chance[1] = 0;
    rules.net_chance[4] = 250;
    const std::string other = ui::minefield_help(rules, kHulls, Language::english);
    CHECK(has(other, "Qa 5%, Qc 40%, Qd 50%, Qe 100%, Qf 100%."));
    CHECK_FALSE(has(other, "Qb"));
}

TEST_CASE("minefield help: the help box and the descriptions take it, Classic keeps the data's (needs MOO2_LBX_DIR)",
          "[ui][minefield][data][classic]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const std::size_t record = sim::kBuildingHelpRecord[ui::kMinefieldBuilding];
    const auto before = assets.help_record(record);
    const auto pages = ui::load_help_pages(assets, record);
    REQUIRE(before);
    REQUIRE(pages);
    const std::string own = ui::minefield_help(classic(), kHulls, Language::english);
    REQUIRE(before->text != own);
    assets.set_own_help([&](std::size_t r) { return r == record ? std::optional{own} : std::nullopt; });
    CHECK(assets.help_record(record)->text == own);
    CHECK(assets.help_record(record)->title == before->title);
    CHECK(*assets.help_text(record) == own);
    const auto shown = ui::load_help_pages(assets, record);
    REQUIRE(shown);
    REQUIRE(shown->size() == pages->size());
    CHECK(shown->front().text == own);
    CHECK(shown->front().title == pages->front().title);
    CHECK(assets.help_record(record + 1)->text != own);
    // The reference of the Info screen reads the records itself and must show the same words (#2275).
    const auto in_reference = [&](const std::string& text) {
        const auto art = ui::load_info_art(assets, sim::InfoView{});
        REQUIRE(art);
        return std::ranges::any_of((*art)->reference.records, [&](const auto& r) { return r.text == text; });
    };
    CHECK(in_reference(own));
    // Unset, as in Classic: the data's text to the last letter.
    assets.set_own_help({});
    CHECK(assets.help_record(record)->text == before->text);
    CHECK(ui::load_help_pages(assets, record)->front().text == pages->front().text);
    CHECK_FALSE(in_reference(own));
}
