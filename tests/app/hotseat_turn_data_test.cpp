// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated proof that a game of several humans at one computer goes on like the original's (#291,
// docs/re/hotseat.md "Verification"). Owner's PC only. Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_HOTSEAT_TURN_CASES a local text file with one stretch of play per line:
//
//   <name> <start.GAM> <after.GAM> <step>[; <step>]...        (paths absolute or relative to the case file)
//
// `free:0xFROM[-0xTO]` before the steps leaves more bytes of the file out (the reason stands in the case file).
// Steps: `seat N` the human N sits down, `done` he ends his turn (the last one's `done` runs the turn), `skip N` the
// generator makes N steps (what the scene of a talk draws, docs/re/hotseat.md "Talks of two humans"), anything else is
// a command (sim::parse_command). Both saves were written by the original on the map of a human: every record, the
// seed, the date and every byte behind the ship table must be equal, but for the places listed in `kFree`.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/rng.hpp"
#include "openmoo2/ui/screen.hpp"
#include "save_differences.hpp"

using namespace openmoo2;

TEST_CASE("hotseat: the turns of several humans equal the original's", "[app][hotseat][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_HOTSEAT_TURN_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_TURN_CASES is not set");
    }
    const std::filesystem::path cases_path = content::from_utf8(cases_file);
    std::ifstream cases(cases_path);
    REQUIRE(cases);
    auto rules = content::load_game_rules(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    const auto shared_rules = std::make_shared<const content::GameRules>(std::move(*rules));
    int checked = 0;
    for (std::string line; std::getline(cases, line);) {
        std::istringstream words(line);
        std::string name, start, after;
        words >> name >> start >> after;
        if (name.empty() || name[0] == '#') {
            continue;
        }
        INFO("case " << name);
        app::Options options;
        options.load = (cases_path.parent_path() / start).string();
        options.data_dir = dir;
        app::Session session;
        session.rules = shared_rules;
        session.game_mode = save::SidecarMode::classic;
        session.program_mode = save::SidecarMode::classic;
        auto first = app::open_galaxy_map(options, session);
        INFO((first ? std::string{} : first.error()));
        REQUIRE(first);
        std::vector<save_test::Range> left_out;
        for (std::string text; std::getline(words, text, ';');) {
            text.erase(0, text.find_first_not_of(' '));
            if (text.starts_with("free:")) {
                left_out.push_back(save_test::free_range(text.substr(5)));
                continue;
            }
            INFO(text);
            if (text.starts_with("seat ")) {
                const auto map =
                    app::take_seat(session, static_cast<std::uint16_t>(std::stoi(text.substr(5))), session.save_name);
                INFO((map ? std::string{} : map.error()));
                REQUIRE(map);
            } else if (text.starts_with("skip ")) {
                auto next = std::make_shared<save::SaveFile>(*session.save);
                sim::Rng rng(next->header.rng_seed);
                for (int k = std::stoi(text.substr(5)); k > 0; --k) {
                    (void)rng.next_raw();
                }
                next->header.rng_seed = rng.seed();
                session.save = std::move(next);
            } else if (text == "done") {
                if (app::finish_seat(session)) {
                    const std::string err = app::end_turn(session);
                    INFO(err);
                    REQUIRE(err.empty());
                }
            } else if (!text.empty()) {
                const auto command = sim::parse_command(text);
                REQUIRE(command.has_value());
                const sim::CommandResult r = app::issue_command(session, *command);
                INFO(r.message);
                REQUIRE(r.ok());
            }
        }
        const auto want = save::read_save_file(cases_path.parent_path() / after);
        REQUIRE(want.has_value());
        const auto ours = save::serialize_save(*session.save);
        const auto theirs = save::serialize_save(*want);
        REQUIRE(ours.has_value());
        REQUIRE(theirs.has_value());
        CHECK(save_test::differences(*ours, *theirs, left_out) == "");
        ++checked;
    }
    CHECK(checked > 0);
}
