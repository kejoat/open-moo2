// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Exploring ships (#301) with taking back (#302) and watching again (#300), on real games (MOO2_LBX_DIR and
// OPENMOO2_SCOUT_SAVES): E, STOP and an order by hand come back exactly, and the move orders the program gives at the
// start of a turn are in the replay.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// The first warships of the save.
std::vector<std::uint16_t> warships(const app::Session& s) {
    std::vector<std::uint16_t> out;
    for (std::size_t i = 0; i < s.save->ships.size() && out.size() < 6; ++i) {
        const save::Ship& ship = s.save->ships[i];
        if (ship.used() && ship.owner == s.viewer && ship.mode == 0 && ship.raw[0x11] == 0) {
            out.push_back(static_cast<std::uint16_t>(i));
        }
    }
    return out;
}

// Everything a step back has to restore.
struct Picture {
    app::ReplayBytes game{};
    std::vector<Scout> scouts{};
    std::vector<std::string> journal{};
    std::optional<std::uint16_t> destination{};
    friend bool operator==(const Picture&, const Picture&) = default;
};
// What undo has to restore: game, scouts, journal and destinations.
Picture picture(const app::Session& s) {
    return {app::replay_image(*s.save), s.scouts, s.journal, s.last_destination};
}

}  // namespace

TEST_CASE("undo and replay: exploring ships of real games (needs MOO2_LBX_DIR)", "[app][undo][replay][scouts][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string folder = content::environment_variable("OPENMOO2_SCOUT_SAVES");
    if (dir.empty() || folder.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_SCOUT_SAVES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded.has_value());
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    std::vector<fs::path> saves;
    for (const auto& entry : fs::directory_iterator(content::from_utf8(folder))) {
        if (entry.path().extension() == ".GAM") {
            saves.push_back(entry.path());
        }
    }
    std::ranges::sort(saves);
    int games = 0;
    int stops = 0;
    int by_hand = 0;
    int automatic = 0;
    for (const fs::path& path : saves) {
        app::Options options;
        options.load = content::to_utf8(path);
        options.data_dir = dir;
        app::Session s;
        s.rules = rules;
        s.program_mode = save::SidecarMode::modern;
        s.comforts = ComfortFeatures{};
        if (!app::open_galaxy_map(options, s) || s.game_mode != save::SidecarMode::modern || warships(s).empty()) {
            continue;
        }
        INFO(options.load);
        const std::vector<std::uint16_t> ships = warships(s);
        s.undo.reset();
        s.undo.observe(s);
        const Picture before = picture(s);
        const app::ScoutReport report = app::toggle_scouts(s, ships);
        s.undo.observe(s);
        if (report.sent == 0 || s.undo.size() == 0) {
            continue;  // nothing to reach, or an order drew a number
        }
        ++games;
        // E and back.
        CHECK(s.undo.take_back(s) == app::UndoWhat::exploring);
        CHECK(picture(s) == before);
        (void)app::toggle_scouts(s, ships);
        s.undo.observe(s);
        const Picture exploring = picture(s);
        // STOP gives no order; taking it back puts the ships back to exploring.
        std::vector<std::uint16_t> scouting;
        for (const Scout& scout : s.scouts) {
            scouting.push_back(scout.ship);
        }
        if (!scouting.empty()) {
            (void)app::toggle_scouts(s, scouting);
            s.undo.observe(s);
            CHECK(s.scouts.empty());
            CHECK(s.undo.take_back(s) == app::UndoWhat::exploring);
            CHECK(picture(s) == exploring);
            ++stops;
            // An order by hand ends exploring of that ship; taking it back gives both back.
            const std::uint16_t ship = s.scouts.front().ship;
            const auto star = static_cast<std::uint8_t>(s.save->ships[ship].star_or_trip % 500);
            if (app::issue_command(s, {.player = static_cast<sim::PlayerId>(s.viewer),
                                       .order = sim::MoveShips{.ships = {ship}, .star = star}})
                    .ok()) {
                s.undo.observe(s);
                CHECK_FALSE(app::is_scout(s, ship));
                if (s.undo.size() > 0) {
                    CHECK(s.undo.take_back(s).has_value());
                    CHECK(picture(s) == exploring);
                    ++by_hand;
                }
            }
        }
        // Turns go by: the program sends the ships that arrive on; the replay gives the same game.
        const std::size_t entries = s.replay.record()->entries.size();
        for (int turn = 0; turn < 12 && !s.scouts.empty(); ++turn) {
            REQUIRE(app::end_turn(s).empty());
        }
        for (std::size_t i = entries; i < s.replay.record()->entries.size(); ++i) {
            automatic += s.replay.record()->entries[i].kind == app::ReplayEntry::Kind::order ? 1 : 0;
        }
        auto player = app::ReplayPlayer::open(s);
        REQUIRE(player.has_value());
        while ((*player)->step()) {
        }
        CHECK((*player)->problem().empty());
        CHECK((*player)->at_end());
        CHECK(app::replay_image(*(*player)->session().save) == app::replay_image(*s.save));
        if (games >= 5 && automatic > 0) {
            break;
        }
    }
    WARN("games " << games << ", stops " << stops << ", orders by hand " << by_hand << ", automatic orders "
                  << automatic);
    CHECK(games > 0);
    CHECK(stops > 0);
    CHECK(by_hand > 0);
    CHECK(automatic > 0);
}
