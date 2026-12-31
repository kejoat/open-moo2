// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// An ambassador names what changes hands (#2040): a saved demand or present older than the treasury is settled before
// the audience is shown. Classic names and takes the saved sum, as the original does.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/turn_windows.hpp"
#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/audience_screen.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kMessage = 0x657, kGoodsMoney = 0x777, kMet = 0x584, kTreasury = 0x32;
constexpr int kDemand = 0x69, kPresent = 0x60;
constexpr std::uint8_t kMoneyFact = 0x90;

// A game of one person and three computer empires in which empire 1 asks for 500 BC (or gives them), the one who pays
// having `left`.
fs::path made(const fs::path& folder, int message, int left) {
    sim::NewGameSettings s;
    s.players = 4;
    s.galaxy_size = 1;
    s.tech_level = 1;
    auto game = save::build_new_game_save(test::make_input(s, 0x13572468, test::plain_picks()), "test");
    REQUIRE(game.has_value());
    auto state = save::to_turn_state(*game, "test");
    REQUIRE(state.has_value());
    state->stardate = 35060;
    state->reports_done = 0;
    state->players.w8(0, kMet + 1, 1);
    state->players.w8(1, kMet, 1);
    state->players.w32(0, kTreasury, message == kDemand ? left : 100);
    state->players.w32(1, kTreasury, message == kDemand ? 1000 : left);
    state->players.w16_of(1, kGoodsMoney, 0, 500);
    if (message == kDemand) {
        state->players.w16_of(0, kGoodsMoney, 1, 500);
    }
    state->players.w8_of(1, kMessage, 0, message);
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "test").has_value());
    const fs::path file = folder / "terms.GAM";
    REQUIRE(save::write_original_save_file(file, *game).has_value());
    return file;
}

std::int32_t money(const app::Session& session, int empire) {
    const auto state = save::to_turn_state(*session.save, "test");
    REQUIRE(state.has_value());
    return static_cast<std::int32_t>(state->players.u32(empire, kTreasury));
}

}  // namespace

TEST_CASE("ambassador terms: the sum named is the sum that changes hands (#2040, needs MOO2_LBX_DIR)", "[app][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto read = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(read.has_value());
    const auto rules = std::make_shared<const content::GameRules>(std::move(*read));
    const fs::path folder = test::unique_root("ambassador-terms", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    fs::create_directories(folder);
    struct Case {
        int message;
        int left;
        save::SidecarMode mode;
        Language language;
    };
    for (const Case c : {Case{kDemand, 80, save::SidecarMode::modern, Language::english},
                         Case{kDemand, 80, save::SidecarMode::modern, Language::german},
                         Case{kPresent, 80, save::SidecarMode::modern, Language::english},
                         Case{kDemand, 0, save::SidecarMode::modern, Language::english},
                         Case{kDemand, 80, save::SidecarMode::classic, Language::english}}) {
        CAPTURE(c.message, c.left, c.mode == save::SidecarMode::classic, c.language == Language::german);
        const bool classic = c.mode == save::SidecarMode::classic;
        app::Options options;
        options.data_dir = dir;
        options.load = content::to_utf8(made(folder, c.message, c.left));
        app::Session session;
        session.rules = rules;
        session.game_mode = c.mode;
        session.program_mode = c.mode;
        session.language = c.language;
        session.language_chosen = true;
        auto map = app::open_galaxy_map(options, session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        if (!session.sidecar) {
            session.sidecar.emplace();
        }
        // The switches of the game: the repair's in the Remake, none in Classic.
        session.sidecar->options =
            classic ? std::vector<std::string>{} : std::vector<std::string>{"fix.diplomacy.only_own_goods"};
        const std::int32_t mine = money(session, 0);
        auto window = app::message_window(session);
        if (c.left == 0) {
            CHECK_FALSE(window.has_value());  // nothing to ask for: nobody comes
            const auto state = save::to_turn_state(*session.save, "test");
            REQUIRE(state.has_value());
            CHECK(state->players.u8_of(1, kMessage, 0) == 0);
            CHECK(money(session, 0) == mine);
            continue;
        }
        REQUIRE(window.has_value());
        const auto* audience = dynamic_cast<const ui::AudienceScreen*>(window->next.get());
        REQUIRE(audience != nullptr);
        const auto named = audience->view().facts.find(kMoneyFact);
        REQUIRE(named != audience->view().facts.end());
        CHECK(named->second == (classic ? "500 BC" : "80 BC"));
        // A present is taken as the window opens; a demand waits for the answer.
        const sim::Command answer =
            c.message == kDemand
                ? sim::Command{.player = 0, .order = sim::AnswerEmpire{.empire = 1, .accept = true}}
                : sim::Command{.player = 0,
                               .order = sim::ReadReport{.kind = sim::ReadReport::Kind::message, .number = 1}};
        if (c.message == kDemand) {
            REQUIRE(app::issue_command(session, answer).ok());
        }
        CHECK(money(session, 0) == (c.message == kPresent ? mine + 80 : classic ? 0 : mine - 80));
        CHECK_FALSE(app::issue_command(session, answer).ok());  // never twice
    }
}

TEST_CASE(
    "ambassador terms: the year, the system and other marks in audience replies (#2401, #2662, needs "
    "MOO2_LBX_DIR)",
    "[app][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto read = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(read.has_value());
    const auto rules = std::make_shared<const content::GameRules>(std::move(*read));
    const fs::path folder = test::unique_root("ambassador-year", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    fs::create_directories(folder);
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        for (const Language language : {Language::english, Language::german}) {
            CAPTURE(mode == save::SidecarMode::classic, language == Language::german);
            app::Options options;
            options.data_dir = dir;
            options.load = content::to_utf8(made(folder, 0, 100));
            app::Session session;
            session.rules = rules;
            session.game_mode = mode;
            session.program_mode = mode;
            session.language = language;
            session.language_chosen = true;
            auto map = app::open_galaxy_map(options, session);
            INFO((map ? std::string{} : map.error()));
            REQUIRE(map.has_value());
            auto scene = app::open_audience_screen(session, 1);
            INFO((scene ? std::string{} : scene.error()));
            REQUIRE(scene.has_value());
            const auto* audience = dynamic_cast<const ui::AudienceScreen*>(scene->get());
            REQUIRE(audience != nullptr);
            // The date is written as the data's language does it, whatever the program speaks.
            const std::string year = session.assets->language() == 0 ? "3506.0" : "3506,0";
            constexpr int kPeace = 0x87, kShipsNearUs = 0x92;
            const auto count = [&](int message, const std::string& what) {
                return std::ranges::count_if(audience->art().replies.at(message), [&](const std::string& words) {
                    return words.find(what) != std::string::npos;
                });
            };
            CHECK(count(kPeace, year) == 1);
            CHECK(count(kShipsNearUs, "\x93") > 5);  // the mark the scene fills with the system of the answer
            for (const auto& [message, wordings] : audience->art().replies) {
                CAPTURE(message);
                const bool about_star = message == kShipsNearUs || message == 0x97;
                CHECK((count(message, "\x93") > 0) == about_star);
            }
            // Look before the decoder drops unknown marks. Report only numbers, never the game's words (#2662).
            // The offer of a joint war names nobody, so nothing of it can be missing (#2662).
            constexpr int kJointWar = 0x7D;
            const auto joint = ui::load_diplomacy_message(*session.assets, kJointWar);
            REQUIRE(joint.has_value());
            CHECK(std::ranges::none_of(joint->slots, [](const std::string& words) {
                return std::ranges::any_of(words, [](char c) {
                    const auto code = static_cast<unsigned char>(c);
                    return code >= 0x84 && code <= 0x95;
                });
            }));
            constexpr int kGiftThanks =
                0x89;  // nobody says it: only an empire a person has given nothing to would (#831)
            for (int message = 0x82; message <= 0xAF; ++message) {
                if (message == kGiftThanks) {
                    continue;
                }
                CAPTURE(message);
                const auto entry = ui::load_diplomacy_message(*session.assets, message);
                REQUIRE(entry.has_value());
                REQUIRE(entry->used_slots <= entry->slots.size());
                std::set<int> codes;
                for (std::size_t slot = 0; slot < entry->used_slots; ++slot) {
                    for (const char c : entry->slots[slot]) {
                        const auto code = static_cast<unsigned char>(c);
                        if (code >= 0x80 && code <= 0x95) {
                            codes.insert(code);
                        }
                    }
                }
                CAPTURE(codes);
                for (const int code : codes) {
                    CAPTURE(code);
                    const bool name = code <= 0x83;
                    const bool star = (code == 0x86 || code == 0x93) && (message == kShipsNearUs || message == 0x97);
                    const bool item = (code == 0x90 || code == 0x95) && message == 0xAA;
                    // The original expands 0x8F to nothing.
                    CHECK((name || star || item || code == 0x8F ||
                           audience->view().facts.contains(static_cast<std::uint8_t>(code))));
                }
            }
        }
    }
}
