// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sample "the-caravan" (#2488) in the running program, its three maps in a row in both languages: what the player
// has at the end of a map comes along with the names of his data on a page before the briefing, also when the program
// ends between two maps, and he plays on with it. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/campaign/bag.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "story_program.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kTreasury = 0x32, kExperience = 0x24, kStatus = 0x39, kEmployer = 0x3A;

sim::TurnState state_of(const app::Session& s) {
    auto state = save::to_turn_state(*s.save, "s");
    REQUIRE(state.has_value());
    return std::move(*state);
}
std::int64_t money(const app::Session& s) {
    return static_cast<std::int32_t>(state_of(s).players.u32(0, kTreasury));
}
// How often a leader stands in the lists of the empires, whether he serves or only offers.
std::vector<int> employers(const app::Session& s, int leader) {
    const sim::TurnState state = state_of(s);
    return {state.leaders.i8(leader, kEmployer), state.leaders.u8(leader, kStatus),
            state.leaders.u16(leader, kExperience)};
}
// The player has so much and these leaders at the end of the map.
void at_the_end(app::Session& s, std::int64_t treasury, const std::vector<campaign::BagLeader>& leaders) {
    auto game = std::make_shared<save::SaveFile>(*s.save);
    auto state = save::to_turn_state(*game, "s");
    REQUIRE(state.has_value());
    state->players.w32(0, kTreasury, treasury);
    for (const campaign::BagLeader& l : leaders) {
        state->leaders.w8(l.number, kStatus, 0);
        state->leaders.w8(l.number, kEmployer, 0);
        state->leaders.w16(l.number, kExperience, l.experience);
    }
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "s").has_value());
    s.save = game;
}

// Every technology that a research field holds, but for the endless levels.
void know_everything(app::Session& s) {
    constexpr int kTech = 0x117, kFirstLevel = 204;
    auto game = std::make_shared<save::SaveFile>(*s.save);
    auto state = save::to_turn_state(*game, "s");
    REQUIRE(state.has_value());
    for (int t = 1; t < kFirstLevel; ++t) {
        state->players.w8(0, kTech + t, 3);
    }
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "s").has_value());
    s.save = game;
}

}  // namespace

TEST_CASE("campaign bag: the sample with three maps in a row, with the player's data (#2488, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package = test::sample_campaign("the-caravan");
    CHECK(package->warnings.empty());
    const auto won = [](sim::MissionState& state) { state.result = "won"; };
    auto level = campaign::Level::normal;
    SECTION("Normal") {}
    SECTION("Hard") {
        level = campaign::Level::hard;
    }
    const int pass = level == campaign::Level::hard ? 200 : 250;
    const int coast = 500 - pass + 60;
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        CAPTURE(german);
        const std::string leaders = render::utf8_to_font_text(german ? "Anführer: " : "leaders: ");
        const std::string_view page = german ? "Was mitkommt: " : "What comes along: ";
        const fs::path saves = test::unique_root("campaign-caravan") / "saves";
        fs::remove_all(saves);
        std::int64_t usual = 0;
        {
            test::StoryProgram p{dir, saves, language};
            p.start(package, level);
            p.read();
            INFO(p.read_all);
            CHECK(p.read_all.find(page) == std::string::npos);  // nothing yet
            usual = money(p.session);
            REQUIRE(app::end_turn(p.session).empty());
            at_the_end(p.session, 500, {{7, 80}, {20, 400}, {33, 20}});
            p.end_map_as(won);
            // The program ends here, before the result is read to its end.
        }
        test::StoryProgram p{dir, saves, language};
        p.go_on();
        p.read();
        REQUIRE(p.session.campaign);
        REQUIRE(p.session.campaign->run.station == "pass");
        INFO(p.read_all);
        const std::size_t told = p.read_all.find(page);
        REQUIRE(told != std::string::npos);
        const std::string briefing =
            package->texts.find("pass.briefing", german ? "de" : "en").substr(0, 20);  // its first words
        CHECK(told < p.read_all.find(briefing));
        CHECK(p.read_all.find(german ? "Schwierigkeitsgrad" : "difficulty") != std::string::npos);
        CHECK(p.read_all.find("- " + std::to_string(pass) + " ") != std::string::npos);
        CHECK(p.read_all.find("- 2 " + leaders) != std::string::npos);
        CHECK(money(p.session) == usual + pass);
        CHECK(employers(p.session, 20) == std::vector<int>{0, 0, 400});
        CHECK(employers(p.session, 7) == std::vector<int>{0, 0, 80});
        const std::vector<int> behind = employers(p.session, 33);
        CHECK((behind[0] != 0 || behind[1] != 0));

        for (int turn = 0; turn < 3; ++turn) {  // and the game goes on with them
            REQUIRE(app::end_turn(p.session).empty());
        }
        CHECK(employers(p.session, 20)[2] > 400);
        at_the_end(p.session, 60, {});
        know_everything(p.session);  // as at the end of a long map: too many to be named one by one
        p.read_all.clear();
        p.end_map_as(won);
        p.read();
        REQUIRE(p.session.campaign->run.station == "coast");
        INFO(p.read_all);
        CHECK(p.read_all.find("- " + std::to_string(coast) + " ") != std::string::npos);
        CHECK(p.read_all.find("- 3 " + leaders) != std::string::npos);
        CHECK(p.read_all.find(german ? " Technologien\n" : " technologies\n") != std::string::npos);
        CHECK(p.session.campaign->along.technologies.size() > 100);
        CHECK(money(p.session) == usual + coast);
        CHECK(employers(p.session, 33) == std::vector<int>{0, 0, 20});
        REQUIRE(app::end_turn(p.session).empty());
    }
}
