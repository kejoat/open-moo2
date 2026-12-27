// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The exploring ships at work (#301) with the player's own data and saves (the owner's PC only): orders as commands,
// no star twice, an order by hand ends it, turns run until nothing is left, the Remake save. Runs when MOO2_LBX_DIR
// names the data folder and OPENMOO2_SCOUT_SAVES a folder with .GAM saves.
#include "openmoo2/app/scouts.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <set>
#include <variant>

#include "../save/synthetic_save.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// The warships of the session's save, the stars the scouts fly to, and how many scouts have an order.
std::vector<std::uint16_t> warships(const app::Session& session) {
    std::vector<std::uint16_t> out;
    for (std::size_t i = 0; i < session.save->ships.size(); ++i) {
        const save::Ship& s = session.save->ships[i];
        if (s.used() && s.owner == session.viewer && s.mode == 0 && s.raw[0x11] == 0) {
            out.push_back(static_cast<std::uint16_t>(i));
        }
    }
    return out;
}

std::set<int> stars_of(const app::Session& session) {
    std::set<int> out;
    for (const Scout& s : session.scouts) {
        const save::Ship& ship = session.save->ships[s.ship];
        if (ship.mode != 0) {
            out.insert(ship.star_or_trip % 500);
        }
    }
    return out;
}

std::size_t ordered(const app::Session& session) {
    return static_cast<std::size_t>(
        std::ranges::count_if(session.scouts, [&](const Scout& s) { return session.save->ships[s.ship].mode != 0; }));
}

}  // namespace

TEST_CASE("scouts: ships of real games explore (needs MOO2_LBX_DIR)", "[app][scouts][data]") {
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
    int sent = 0;
    int done = 0;
    int told = 0;
    for (const fs::path& path : saves) {
        app::Options options;
        options.load = content::to_utf8(path);
        options.data_dir = dir;
        app::Session session;
        session.rules = rules;
        session.game_mode = save::SidecarMode::modern;
        session.comforts = ComfortFeatures{};
        if (!app::open_galaxy_map(options, session) || !session.save) {
            continue;
        }
        session.game_mode = save::SidecarMode::modern;
        std::vector<std::uint16_t> ships = warships(session);
        if (ships.empty()) {
            continue;
        }
        ships.resize(std::min<std::size_t>(ships.size(), 3));
        INFO(path.filename().string());
        ++games;
        const std::size_t journal = session.journal.size();
        const app::ScoutReport report = app::toggle_scouts(session, ships);
        CHECK(report.started == static_cast<int>(ships.size()));
        CHECK(static_cast<std::size_t>(report.sent + report.done) == ships.size());
        CHECK(session.journal.size() == journal + static_cast<std::size_t>(report.sent));
        CHECK(session.scouts.size() == static_cast<std::size_t>(report.sent));
        CHECK(report.going == report.sent);
        CHECK(stars_of(session).size() == ordered(session));  // no star twice
        CHECK_FALSE(session.last_destination);                // the player's own key is left alone
        sent += report.sent;
        if (session.scouts.empty()) {
            continue;
        }
        // The lines of the Remake save give the same ships back.
        const std::vector<std::string> lines = app::scout_lines(session);
        const std::vector<Scout> before = session.scouts;
        session.sidecar = save::Sidecar{};
        session.sidecar->scouts = lines;
        app::restore_scouts(session);
        CHECK(session.scouts == before);
        // An order by hand ends it.
        const std::uint16_t first = session.scouts.front().ship;
        const auto star = static_cast<std::uint8_t>(session.save->ships[first].star_or_trip % 500);
        const sim::CommandResult by_hand =
            app::issue_command(session, sim::Command{.player = static_cast<sim::PlayerId>(session.viewer),
                                                     .order = sim::MoveShips{.ships = {first}, .star = star}});
        if (by_hand.ok()) {
            CHECK_FALSE(app::is_scout(session, first));
        }
        // The key again takes the order back.
        if (!session.scouts.empty()) {
            std::vector<std::uint16_t> rest;
            for (const Scout& s : session.scouts) {
                rest.push_back(s.ship);
            }
            const app::ScoutReport off = app::toggle_scouts(session, rest);
            CHECK(off.stopped == static_cast<int>(rest.size()));
            CHECK(session.scouts.empty());
            (void)app::toggle_scouts(session, rest);
        }
        // Turns go by: ships that arrive get their next star, until nothing is left or the ship is lost.
        for (int turn = 0; turn < 40 && !session.scouts.empty(); ++turn) {
            const std::size_t scouting = session.scouts.size();
            (void)app::end_turn(session);
            told += static_cast<int>(std::ranges::count_if(
                session.pending_reports, [](const std::string& r) { return r.starts_with("Exploring:"); }));
            CHECK(stars_of(session).size() == ordered(session));
            if (session.scouts.size() < scouting) {
                ++done;
            }
        }
        if (games >= 6) {
            break;
        }
    }
    WARN("games " << games << ", ships sent " << sent << ", orders ended " << done << ", boxes " << told);
    CHECK(games > 0);
    CHECK(sent > 0);
}

TEST_CASE("scouts: the words name the ships that go and those that do not (#1702)", "[app][scouts]") {
    app::Session session;
    session.language = Language::english;
    const app::ScoutReport mixed{.started = 3, .sent = 2, .done = 1, .going = 2};
    CHECK(app::scout_words(session, mixed) ==
          "Exploring: no star is left that 1 ship can reach safely. 2 ships are exploring by themselves.");
    // At a turn's start nobody pressed the key: only what is over.
    const app::ScoutReport turn{.sent = 2, .done = 1, .guarded = 1};
    CHECK(app::scout_words(session, turn) ==
          "Exploring: no star is left that 1 ship can reach safely. Guarded stars were left out.");
    CHECK(app::scout_words(session, {.started = 1, .sent = 1, .going = 1}) == "1 ship is exploring by itself");
    CHECK(app::scout_words(session, {.started = 2, .sent = 2, .going = 2}) == "2 ships are exploring by themselves");
    session.language = Language::german;
    CHECK(app::scout_words(session, {.started = 2, .sent = 1, .done = 1, .going = 1}) ==
          "Erkundung: Für 1 Schiff ist kein Stern mehr übrig, der sicher erreichbar ist. 1 Schiff erkundet "
          "selbstständig.");
}

// All ships of a design have one name, and the slot of a lost ship is used again.
TEST_CASE("scouts: a lost ship is forgotten with the switch off, too (#1469)", "[app][scouts]") {
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    app::Session session;
    session.game_mode = save::SidecarMode::modern;
    session.comforts = ComfortFeatures{};
    session.viewer = 0;
    save::Ship& ship = parsed->ships[3];
    ship.name = "Scout";
    ship.owner = ship.raw[0x63] = 0;
    ship.raw[0x11] = 0;
    // The turn begins with the ship between two stars, lost, or with another one in its place.
    const auto turn = [&](std::uint8_t mode, bool on) {
        ship.mode = ship.raw[0x64] = mode;
        session.save = std::make_shared<const save::SaveFile>(*parsed);
        session.comforts.scouts = on;
        (void)app::run_scouts(session);
        return app::is_scout(session, 3);
    };
    session.scouts = {{.empire = 0, .ship = 3, .name = scout_name("Scout")}};
    CHECK(turn(1, true));
    CHECK(turn(1, false));  // switched off it waits for the switch
    CHECK(turn(1, true));
    CHECK_FALSE(turn(5, false));  // lost
    CHECK_FALSE(turn(1, true));   // a new ship of the same design
}
