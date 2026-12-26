// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated proof that a Classic turn with its windows leaves the game's random generator where the original leaves it
// (issue #269, docs/re/turn-reports.md "Draws of the windows"). Owner's PC only (the player's own data and saves).
// Runs when MOO2_LBX_DIR names the data folder and OPENMOO2_TURN_DRAW_CASES a local text file with one turn per line:
//
//   <name> <start.GAM> <after.GAM> [<command>; <command>...]        (paths absolute or relative to the case file)
//
// The turn is ended from `start` as the program does it, then the commands follow: what the player did in the windows,
// in the order in which they opened. "now" as the first command leaves the turn out: `start` was saved with windows
// still to show, which open when it is loaded. "zoom=N" as the first command ends the turn with the map zoomed to scale
// N (10, 15, 20: #1233). `after` is the save the original wrote on the map then; the seed, the date and every record
// must be equal.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// The first differing bytes as "record+0xNN ours/original".
std::string differences(const sim::RecordTable& ours, const sim::RecordTable& theirs, int count) {
    std::string out;
    int found = 0;
    for (int i = 0; i < count; ++i) {
        const auto a = ours.record(i);
        const auto b = theirs.record(i);
        for (std::size_t o = 0; o < a.size() && o < b.size(); ++o) {
            if (a[o] != b[o] && ++found <= 12) {
                out += std::format(" {}+0x{:X} {:02X}/{:02X}", i, o, a[o], b[o]);
            }
        }
    }
    return found == 0 ? out : std::format("{} bytes:{}", found, out);
}

}  // namespace

TEST_CASE("a turn and its windows draw what the original draws", "[app][reports][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_TURN_DRAW_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TURN_DRAW_CASES is not set");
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
        INFO("turn " << name);
        app::Options options;
        options.load = (cases_path.parent_path() / start).string();
        options.data_dir = dir;
        app::Session session;
        session.rules = shared_rules;
        auto map = app::open_galaxy_map(options, session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        session.turn_save_dir.clear();
        std::vector<std::string> orders;
        for (std::string text; std::getline(words, text, ';');) {
            text.erase(0, text.find_first_not_of(' '));
            if (!text.empty()) {
                orders.push_back(text);
            }
        }
        if (!orders.empty() && orders.front() == "now") {
            orders.erase(orders.begin());
        } else {
            if (!orders.empty() && orders.front().starts_with("zoom=")) {
                session.game_mode = save::SidecarMode::classic;  // the Remake never tells the turn
                session.map_camera.scale = static_cast<std::uint16_t>(std::stoi(orders.front().substr(5)));
                orders.erase(orders.begin());
            }
            REQUIRE(app::end_turn(session).empty());
        }
        for (const std::string& text : orders) {
            INFO(text);
            const auto command = sim::parse_command(text);
            REQUIRE(command.has_value());
            const sim::CommandResult r = app::issue_command(session, *command);
            INFO(r.message);
            REQUIRE(r.ok());
        }
        const auto want_save = save::read_save_file(cases_path.parent_path() / after);
        REQUIRE(want_save.has_value());
        CHECK(std::format("{:08x}", session.save->header.rng_seed) ==
              std::format("{:08x}", want_save->header.rng_seed));
        const auto ours = save::to_turn_state(*session.save, name);
        const auto want = save::to_turn_state(*want_save, after);
        REQUIRE(ours.has_value());
        REQUIRE(want.has_value());
        CHECK(ours->stardate == want->stardate);
        CHECK(static_cast<int>(ours->reports_done) == static_cast<int>(want->reports_done));
        CHECK(differences(ours->players, want->players, ours->num_players) == "");
        CHECK(differences(ours->colonies, want->colonies, ours->num_colonies) == "");
        CHECK(differences(ours->planets, want->planets, ours->num_planets) == "");
        CHECK(differences(ours->stars, want->stars, ours->num_stars) == "");
        CHECK(differences(ours->ships, want->ships, ours->num_ships) == "");
        CHECK(differences(ours->leaders, want->leaders, ours->leaders.count()) == "");
        ++checked;
    }
    CHECK(checked > 0);
}

// OPENMOO2_LEADER_BOX_SAVE: a game of an empire without a capitol, with a colony leader on offer in the first panel.
TEST_CASE("leaders screen: Classic draws at every opening of the box, the Remake never (#1399)",
          "[app][leaders][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string save = content::environment_variable("OPENMOO2_LEADER_BOX_SAVE");
    if (dir.empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_LEADER_BOX_SAVE is not set");
    }
    auto rules = content::load_game_rules(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    const auto shared_rules = std::make_shared<const content::GameRules>(std::move(*rules));
    for (const save::SidecarMode mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const bool classic = mode == save::SidecarMode::classic;
        CAPTURE(classic);
        app::Options options;
        options.load = save;
        options.data_dir = dir;
        app::Session session;
        session.rules = shared_rules;
        session.game_mode = mode;
        session.program_mode = mode;
        const auto map = app::open_galaxy_map(options, session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        const std::uint32_t before = session.save->header.rng_seed;
        auto opened = app::open_leaders_screen(session, std::nullopt);
        REQUIRE(opened);
        ui::ScreenStack stack;
        stack.push(std::move(*opened));
        const auto send = [&stack](ui::InputEvent::Type type, render::Point at, ui::Key pressed = ui::Key::other,
                                   char letter = 0) {
            stack.handle(
                {.type = type, .key = pressed, .character = letter, .pos = at, .button = ui::MouseButton::left});
            for (int k = 0; k < 90; ++k) {
                stack.tick();
            }
        };
        std::vector<sim::LeaderAction> done;
        for (int n = 0; n < 2; ++n) {  // twice asked, twice rejected
            send(ui::InputEvent::Type::mouse_down, {150, 90});
            send(ui::InputEvent::Type::mouse_up, {150, 90});
            REQUIRE(stack.top()->name() != "leaders");
            send(ui::InputEvent::Type::key_down, {}, ui::Key::character, 'r');
            REQUIRE(stack.top()->name() == "leaders");
        }
        for (const sim::LeaderStep& step : dynamic_cast<const ui::LeadersScreen&>(*stack.top()).steps()) {
            done.push_back(step.action);
        }
        CHECK(done == std::vector<sim::LeaderAction>(classic ? 2 : 0, sim::LeaderAction::ask));
        stack.handle({.type = ui::InputEvent::Type::key_down, .key = ui::Key::escape});
        CHECK((session.save->header.rng_seed != before) == classic);
    }
}
