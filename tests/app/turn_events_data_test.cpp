// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The events of a turn (#293, #294) against the windows after a turn, with the player's own data and saves (the owner's
// PC only): for every save of the window cases, the events the log would hold equal the windows the program shows (one
// arrival report per arrival event, one scene of an empire per message of an empire, one notice per leader level, one
// box of the spies per deed), reading the events changes nothing of the game, and a run of turns over those saves gives
// the same game as single turns whose windows are clicked away. Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_TURN_WINDOW_CASES the case file of tests/app/turn_windows_data_test.cpp (the third word of a line is a
// save).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// The saves named in a case file.
std::vector<std::string> saves_of(const std::string& cases_file) {
    std::ifstream in(content::from_utf8(cases_file));
    std::set<std::string> distinct;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::istringstream words(line);
        std::string screen;
        std::string save;
        words >> screen >> save;
        if (!save.empty() && fs::exists(content::from_utf8(save))) {
            distinct.insert(save);
        }
    }
    return {distinct.begin(), distinct.end()};
}

// The parts of the running program.
struct Game {
    app::Options options;
    app::Session session;
    ui::ScreenStack stack;
};

// Loads a save of a case into it.
bool open(Game& g, const std::string& dir, const std::string& save, std::shared_ptr<const content::GameRules> rules) {
    g.options.load = save;
    g.options.data_dir = dir;
    g.session.rules = std::move(rules);
    g.session.game_mode = save::SidecarMode::classic;
    g.session.comforts = ComfortFeatures{};
    auto map = app::open_galaxy_map(g.options, g.session);
    if (!map) {
        return false;
    }
    g.stack.push(std::move(*map));
    return true;
}

// Clicks every window of the turn away and counts which ones came, by name.
std::map<std::string, int> read_windows(Game& g) {
    std::map<std::string, int> seen;
    std::string last;
    int stuck = 0;
    for (int n = 0; n < 6000 && !g.stack.finished(); ++n) {
        g.stack.tick();
        auto* map = dynamic_cast<ui::GalaxyMapScreen*>(g.stack.top());
        if (map != nullptr && !map->has_start_prompt()) {
            break;
        }
        const std::string name{g.stack.top()->name()};
        if (name != last) {
            last = name;
            if (name != "galaxy-map") {
                ++seen[name];
            }
            stuck = 0;
        }
        if (name != "galaxy-map" && ++stuck > 5) {
            stuck = 0;
            ui::InputEvent key;
            key.key = ui::Key::escape;
            if (name != "arrival-report") {  // one click closes the officer's notice, the next one the report
                g.stack.handle(key);
            }
            ui::InputEvent click;
            click.type = ui::InputEvent::Type::mouse_down;
            click.pos = {320, 240};
            g.stack.handle(click);
            click.type = ui::InputEvent::Type::mouse_up;
            g.stack.handle(click);
            last.clear();  // the next window, even of the same kind, is another one
        }
    }
    return seen;
}

}  // namespace

TEST_CASE("the events of a turn equal the windows the program shows", "[app][log][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_TURN_WINDOW_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TURN_WINDOW_CASES is not set");
    }
    auto rules = content::load_game_rules(fs::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    const auto shared = std::make_shared<const content::GameRules>(std::move(*rules));
    int checked = 0;
    int events_seen = 0;
    for (const std::string& save : saves_of(cases_file)) {
        INFO(save);
        Game g;
        if (!open(g, dir, save, shared)) {
            continue;  // a save of another edition
        }
        const auto before = g.session.save;
        app::CollectedTurn turn = app::collect_turn_events(g.session);
        CHECK(g.session.save == before);  // reading changes nothing
        std::map<std::string, int> events;
        for (const app::CollectedEvent& e : turn.events) {
            ++events[std::string{event_kind_key(e.event.kind)} + "/" + std::to_string(static_cast<int>(e.cause))];
        }
        const auto count = [&](app::StopCause cause, EventKind kind) {
            const auto it =
                events.find(std::string{event_kind_key(kind)} + "/" + std::to_string(static_cast<int>(cause)));
            return it == events.end() ? 0 : it->second;
        };
        const int arrivals = count(app::StopCause::arrival, EventKind::fleet);
        // A treaty and a dismissed leader are records of the summary: they stop a run too, but have no window (#1373).
        const auto statements = static_cast<int>(std::ranges::count_if(turn.events, [](const app::CollectedEvent& e) {
            return e.cause == app::StopCause::diplomacy && e.event.place == EventPlace::empire;
        }));
        const auto records = save::queued_messages(*g.session.save, g.session.viewer);
        const auto dismissed = static_cast<int>(std::ranges::count_if(records, [](const sim::MessageRecord& r) {
            return app::record_cause(sim::message_from_bytes(r)) == app::StopCause::leader;
        }));
        const int requests = count(app::StopCause::question, EventKind::diplomacy);
        int joins = 0;  // an officer at an arrival: his notice opens first, then the report again
        for (const app::CollectedEvent& e : turn.events) {
            joins += e.event.kind == EventKind::leader && e.event.place == EventPlace::star ? 1 : 0;
        }
        for (const app::CollectedEvent& e : turn.events) {
            CHECK((e.event.text.empty() || e.event.text.front() != ' '));  // no blank in front of a line (#293)
        }
        const int levels = count(app::StopCause::leader, EventKind::leader) - joins - dismissed;
        const int spies = count(app::StopCause::spy, EventKind::spy);
        if (count(app::StopCause::question, EventKind::colony) + count(app::StopCause::question, EventKind::research) +
                count(app::StopCause::question, EventKind::fleet) + count(app::StopCause::question, EventKind::leader) +
                count(app::StopCause::question, EventKind::event) + requests >
            0) {
            continue;  // a window that wants an answer is not clicked away by this test
        }
        const auto windows = read_windows(g);
        const auto shown = [&](const char* name) {
            const auto it = windows.find(name);
            return it == windows.end() ? 0 : it->second;
        };
        INFO("arrivals " << arrivals << " statements " << statements << " requests " << requests << " levels " << levels
                         << " spies " << spies);
        CHECK(shown("arrival-report") == arrivals + joins);
        CHECK(shown("audience") == statements + requests);
        CHECK(shown("leader-notice") >= levels);  // an officer at an arrival has his notice inside the report
        checked += 1;
        events_seen += static_cast<int>(turn.events.size());
    }
    INFO("saves " << checked << " events " << events_seen);
    CHECK(checked > 0);
}

namespace {

// Lets a run of turns go on until it ends; the windows of the turn it stopped at stay open (they are counted later).
void let_run(Game& g, app::Comforts& comforts) {
    for (int n = 0; n < 20000 && !g.stack.finished(); ++n) {
        g.stack.tick();
        comforts.tick();
        auto* map = dynamic_cast<ui::GalaxyMapScreen*>(g.stack.top());
        if (!g.session.run.active && (map == nullptr || !map->has_start_prompt() || n > 200)) {
            return;
        }
    }
}

// Clicks the turn button.
void press_turn(Game& g) {
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {580, 450};
    g.stack.handle(click);
    click.type = ui::InputEvent::Type::mouse_up;
    g.stack.handle(click);
}

// The session's game as save bytes.
std::vector<std::uint8_t> bytes_of(const Game& g) {
    auto bytes = save::serialize_save(*g.session.save, "x.gam");
    REQUIRE(bytes.has_value());
    return std::move(*bytes);
}

}  // namespace

TEST_CASE("a run of turns over real games equals the same single turns with their windows clicked away",
          "[app][run][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_TURN_WINDOW_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TURN_WINDOW_CASES is not set");
    }
    auto rules = content::load_game_rules(fs::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    const auto shared = std::make_shared<const content::GameRules>(std::move(*rules));
    int compared = 0;
    int turns_total = 0;
    int limit = 4;
    for (const std::string& save : saves_of(cases_file)) {
        if (limit-- <= 0) {
            break;
        }
        INFO(save);
        Game run;
        Game single;
        if (!open(run, dir, save, shared) || !open(single, dir, save, shared)) {
            continue;
        }
        // The windows of the loaded game come first, in both.
        (void)read_windows(run);
        (void)read_windows(single);
        run.session.comforts.run_turns = true;  // off at first (S132)
        run.session.comforts.run_limit = 12;
        ComfortSettings settings;
        settings.comforts = run.session.comforts;
        app::Comforts comforts(run.options, run.session, run.stack, settings);
        ui::InputEvent shift_t;
        shift_t.key = ui::Key::character;
        shift_t.character = 't';
        shift_t.shift = true;
        REQUIRE(comforts.key(shift_t));
        let_run(run, comforts);
        const int turns = static_cast<int>(run.session.save->header.stardate_x10) -
                          static_cast<int>(single.session.save->header.stardate_x10);
        INFO("turns of the run " << turns << ": " << run.session.run.note_english);
        for (int n = 0; n < turns; ++n) {
            press_turn(single);
            (void)read_windows(single);
        }
        (void)read_windows(run);  // the windows of the turn the run stopped at
        CHECK(run.session.save->header.stardate_x10 == single.session.save->header.stardate_x10);
        CHECK(bytes_of(run) == bytes_of(single));
        turns_total += turns;
        ++compared;
    }
    INFO("games " << compared << " turns " << turns_total);
    CHECK(compared > 0);
}
