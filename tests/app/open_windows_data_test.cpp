// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated proof that a window after a turn that is open while the program is closed comes back after loading (#554,
// docs/design/battle-save.md). Owner's PC only: MOO2_LBX_DIR names the data folder, OPENMOO2_BATTLE_SAVE_CASES the case
// file of battle_save_data_test.cpp, whose saves of one human are taken.
//
// Each game gets news, reports of the program, a summary and a statement of another empire. All windows are read once
// straight through, and once with the program left and started again at every single one: the same windows must come,
// and the same game with the same state of the generator must be left.
//
// The second test does the same with the whole program and its input scripts (#576): the program is closed by the
// command `close` at every window, once before and once after the window's answer, and started again with slot 10.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/input_script.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_windows.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/guide_places.hpp"
#include "openmoo2/ui/landing_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "save_differences.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kMessageToMe = 0x657, kEliminated = 0x24;

struct Game {
    app::Options options;
    app::Session session;
    ui::ScreenStack stack;
    int ticks = 0;
    std::string script{};  // the input so far, for the whole program

    void run(int count) {
        for (int n = 0; n < count && !stack.finished(); ++n) {
            stack.tick();
            ++ticks;
        }
    }
    // One command of an input script, now.
    void give(const std::string& command) {
        const std::string line = "at " + std::to_string(ticks) + " " + command + "\n";
        const auto parsed = app::parse_input_script(line, "test");
        REQUIRE(parsed);
        for (const app::ScriptedEvent& e : parsed->events) {
            stack.handle(e.event);
        }
        script += line;
    }
    [[nodiscard]] std::string shown() { return std::string{stack.top()->name()}; }
    // The words an ambassador says; empty for another window.
    [[nodiscard]] std::uint32_t wording() {
        const auto* scene = dynamic_cast<const ui::AudienceScreen*>(stack.top());
        return scene != nullptr ? scene->view().pick.value_or(0) : 0;
    }
};

std::unique_ptr<Game> open(const fs::path& file, const std::string& data,
                           const std::shared_ptr<const content::GameRules>& rules, const fs::path& folder) {
    auto g = std::make_unique<Game>();
    g->options.load = content::to_utf8(file);
    g->options.data_dir = data;
    g->session.rules = rules;
    g->session.game_mode = save::SidecarMode::modern;
    g->session.program_mode = save::SidecarMode::modern;
    g->session.comforts = ComfortFeatures{};
    g->session.save_dir = folder;
    auto map = app::open_galaxy_map(g->options, g->session);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
    g->stack.push(std::move(*map));
    return g;
}

// A planet with a colony of the viewer that is the only colonised body of its star.
std::optional<std::uint16_t> lonely_colony(const app::Session& s) {
    for (const save::Star& star : s.save->stars) {
        int bodies = 0;
        std::optional<std::uint16_t> own;
        for (const std::uint16_t p : star.orbit) {
            if (p < s.save->planets.size() && s.save->planets[p].colony < s.save->colonies.size()) {
                ++bodies;
                const save::Colony& c = s.save->colonies[s.save->planets[p].colony];
                own = c.owner == s.viewer ? std::optional{p} : std::nullopt;
            }
        }
        if (bodies == 1 && own) {
            return own;
        }
    }
    return std::nullopt;
}

// The first empire that is still in the game besides the viewer.
int other_empire(const sim::TurnState& state, int viewer) {
    for (int e = 0; e < state.num_players; ++e) {
        if (e != viewer && state.players.u8(e, kEliminated) == 0) {
            return e;
        }
    }
    return -1;
}

// Puts the windows of a turn into the running game, as the turn's end does; false when the game has nobody to speak.
bool put_windows(Game& g, int message) {
    auto next = *g.session.save;
    auto state = save::to_turn_state(next, "windows");
    REQUIRE(state);
    const int viewer = g.session.viewer;
    const int other = other_empire(*state, viewer);
    if (other < 0) {
        return false;
    }
    state->players.w8(other, kMessageToMe + viewer, message);
    state->reports_done = 0;
    REQUIRE_FALSE(save::apply_turn_state(next, *state));
    g.session.save = std::make_shared<const save::SaveFile>(std::move(next));
    g.session.pending_news = {{.kind = 1, .intro = "Good evening", .text = "Something happened"},
                              {.kind = 2, .intro = "And", .text = "something else"}};
    g.session.pending_reports = {"The first report", "The second report"};
    g.session.pending_summary = true;
    auto map = app::build_galaxy_map(g.session, "windows");
    REQUIRE(map);
    app::arm_research_prompt(g.session, **map);
    g.stack.request(ui::Transition::restart(std::move(*map)));
    return true;
}

// Ticks until a window is open over the map and its fades are over; false when none comes.
bool next_window(Game& g) {
    for (int n = 0; n < 200; ++n) {
        g.run(1);
        if (g.shown() != "galaxy-map" && !g.stack.fading()) {
            return true;
        }
    }
    return false;
}

// Closes the open window with Escape, else with a click. The next one may come in the same place of the memory, so
// every tick is looked at: the map is on top between two of them.
void close_window(Game& g) {
    const auto closed = [&g, open = g.stack.top()] { return g.stack.top() != open || g.shown() == "galaxy-map"; };
    const auto wait = [&] {
        for (int n = 0; n < 5 && !closed(); ++n) {
            g.run(1);
        }
        return closed();
    };
    for (int n = 0; n < 40; ++n) {
        for (const char* command : {"key escape", "press 320 300", "release 320 300"}) {
            g.give(command);
            if (wait()) {
                return;
            }
        }
    }
    FAIL("the window " << g.shown() << " does not close");
}

struct Read {
    std::vector<std::string> windows{};
    save::Bytes game{};
};

// Reads the windows one after the other; `leave`: closes the program while each of them is open.
Read read_windows(std::unique_ptr<Game> g, const std::string& data,
                  const std::shared_ptr<const content::GameRules>& rules, const fs::path& folder, bool leave) {
    Read out;
    constexpr int kMost = 40;
    while (static_cast<int>(out.windows.size()) < kMost && next_window(*g)) {
        const std::string name = g->shown();
        if (name == "turn-box") {
            break;  // the last of them
        }
        const std::uint32_t wording = g->wording();
        if (leave) {
            const std::string error = app::write_auto_save(g->session);
            INFO(error);
            REQUIRE(error.empty());
            g.reset();
            g = open(folder / "SAVE10.omsave", data, rules, folder);
            INFO("window " << out.windows.size() + 1 << " " << name);
            REQUIRE(next_window(*g));
            CHECK(g->shown() == name);
            CHECK(g->wording() == wording);
            CHECK_FALSE(fs::exists(folder / "KEPT1.omsave"));
        }
        out.windows.push_back(name + " " + std::to_string(wording));
        close_window(*g);
    }
    auto bytes = save::serialize_save(*g->session.save, "windows");
    REQUIRE(bytes);
    out.game = *bytes;
    return out;
}

// Name and wording of the window that is open.
std::string window_of(Game& g) {
    return g.shown() + " " + std::to_string(g.wording());
}

// The cases of the test: the saves of one human in the case file, each once.
std::vector<fs::path> case_saves(const std::string& file) {
    std::vector<fs::path> seen;
    std::ifstream in(content::from_utf8(file));
    REQUIRE(in);
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::string name;
        if (!(words >> name) || name[0] == '#') {
            continue;
        }
        fs::path path = content::from_utf8(file).parent_path() / content::from_utf8(name);
        if (std::ranges::find(seen, path) == seen.end()) {
            seen.push_back(std::move(path));
        }
    }
    return seen;
}

// Runs the whole program on `from` with the script and the command `close` at its end; returns the slot it wrote, or
// `from` when nothing was read, answered or played: then nothing is written (#1122) and that is still the game.
fs::path play_and_close(const fs::path& from, const std::string& data, const fs::path& folder, const Game& g) {
    fs::create_directories(folder);
    const fs::path script = folder / "script.txt";
    std::ofstream(script, std::ios::binary) << g.script << "at " << g.ticks << " close\n";
    app::Options o;
    o.headless = true;
    o.mute = true;
    o.skip_intro = true;
    o.window_size = {640, 480};
    o.load = content::to_utf8(from);
    o.data_dir = data;
    o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    o.save_dir = content::to_utf8(folder);
    o.input_script = content::to_utf8(script);
    REQUIRE(app::run(o) == 0);
    fs::path slot = folder / "SAVE10.omsave";
    return fs::exists(slot) ? slot : from;
}

save::Bytes game_bytes(const Game& g) {
    const auto bytes = save::serialize_save(*g.session.save, "windows");
    REQUIRE(bytes);
    return *bytes;
}

}  // namespace

TEST_CASE("open windows: the whole program closed at every window goes on with the same one (#576)",
          "[app][reports][open-windows][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    constexpr int kStatement = 1, kTreatyOffer = 0x1C, kMostGames = 3;
    enum class Case : std::uint8_t { statement, refuse, accept };
    int games = 0;
    int answered = 0;
    for (const fs::path& path : case_saves(file)) {
        if (games == kMostGames) {
            break;  // every window starts the program twice
        }
        bool taken = false;
        for (const Case which : {Case::statement, Case::refuse, Case::accept}) {
            INFO(path.filename().string() << " case " << static_cast<int>(which));
            const fs::path root = test::unique_root("openmoo2-close-windows");
            fs::create_directories(root);
            auto first = open(path, data, rules, root);
            if (app::hotseat_game(first->session) ||
                !put_windows(*first, which == Case::statement ? kStatement : kTreatyOffer)) {
                continue;
            }
            taken = true;
            REQUIRE(app::write_auto_save(first->session).empty());
            const fs::path start = root / "start.omsave";
            fs::rename(root / "SAVE10.omsave", start);
            const Read through = read_windows(open(start, data, rules, root), data, rules, root, false);
            // The windows one after the other. `at` is always a save the program itself wrote (but for the first one).
            fs::path at = start;
            std::size_t seen = 0;
            bool more = true;
            for (; more && seen <= through.windows.size(); ++seen) {
                INFO("window " << seen + 1);
                auto g = open(at, data, rules, root);
                if (!next_window(*g) || g->shown() == "turn-box") {
                    break;
                }
                REQUIRE(seen < through.windows.size());
                CHECK(window_of(*g) == through.windows[seen]);
                // Closed while it is open: the same window, the same words.
                g->run(10);
                at = play_and_close(at, data, root / ("open-" + std::to_string(seen)), *g);
                g = open(at, data, rules, root);
                REQUIRE(next_window(*g));
                CHECK(window_of(*g) == through.windows[seen]);
                // Answered or read, then closed at the next one, or on the map behind the last one.
                if (which == Case::accept && g->shown() == "audience") {
                    const auto asked = g->session.save;
                    for (int n = 0; n < 20 && g->session.save == asked; ++n) {
                        g->give("click 60 146");  // skips the entrance, opens the question, then the first answer
                        g->run(5);
                    }
                    REQUIRE(g->session.save != asked);
                    REQUIRE_FALSE(g->session.journal.empty());
                    ++answered;
                    // Closed while the empire replies: the offer is answered and does not come again.
                    const fs::path replied = play_and_close(at, data, root / "reply", *g);
                    auto after = open(replied, data, rules, root);
                    CHECK(after->session.journal == g->session.journal);
                    CHECK(save_test::differences(game_bytes(*after), game_bytes(*g), {}) == "");
                    if (next_window(*after)) {
                        CHECK_FALSE(after->shown() == "audience");
                    }
                    if (g->shown() == "audience") {
                        close_window(*g);
                    }
                } else {
                    close_window(*g);
                }
                more = next_window(*g) && g->shown() != "turn-box";
                g->run(10);
                at = play_and_close(at, data, root / ("next-" + std::to_string(seen)), *g);
            }
            CHECK(seen == through.windows.size());
            const auto end = open(at, data, rules, root);
            if (which != Case::accept) {
                CHECK(save_test::differences(game_bytes(*end), through.game, {}) == "");
            }
            const bool waits = next_window(*end);
            CHECK(waits == (end->shown() == "turn-box"));  // only the choice of a field may be left
            fs::remove_all(root);
        }
        games += taken ? 1 : 0;
    }
    CHECK(games > 0);
    CHECK(answered == games);
}

TEST_CASE("open windows: the landing of a new colony comes back until its star has been named or not (#1145)",
          "[app][reports][open-windows][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    int games = 0;
    for (const fs::path& path : case_saves(file)) {
        INFO(path.filename().string());
        const fs::path folder = test::unique_root("openmoo2-open-landing");
        fs::create_directories(folder);
        auto g = open(path, data, rules, folder);
        const auto planet = app::hotseat_game(g->session) ? std::nullopt : lonely_colony(g->session);
        if (!planet || g->session.save->header.stardate_x10 == 35000) {
            fs::remove_all(folder);
            continue;
        }
        const auto again = [&] {
            const std::string error = app::write_auto_save(g->session);
            INFO(error);
            REQUIRE(error.empty());
            g.reset();
            g = open(folder / "SAVE10.omsave", data, rules, folder);
        };
        g->session.pending_landing = planet;
        auto map = app::build_galaxy_map(g->session, "landing");
        REQUIRE(map);
        app::arm_research_prompt(g->session, **map);
        g->stack.request(ui::Transition::restart(std::move(*map)));
        REQUIRE(next_window(*g));
        REQUIRE(g->shown() == "landing");
        again();  // closed during the scene
        REQUIRE(next_window(*g));
        REQUIRE(g->shown() == "landing");
        g->give("click 320 300");  // the prompt over the scene
        g->run(3);
        again();  // closed at the prompt
        REQUIRE(next_window(*g));
        REQUIRE(g->shown() == "landing");
        g->give("click 320 300");
        g->run(3);
        const auto unnamed = g->session.save;
        g->give("key escape");  // the prompt goes, the old name stays; the bare scene would not mind the key
        for (int n = 0; n < 100 && g->shown() == "landing"; ++n) {
            g->run(1);
        }
        CHECK(g->shown() != "landing");
        CHECK(g->session.save == unnamed);
        again();  // the question was answered: it does not come again
        CHECK_FALSE(g->session.pending_landing);
        ++games;
        fs::remove_all(folder);
    }
    CHECK(games > 0);
}

TEST_CASE("open windows: the landing names the colony as the player has just called its star (#1444)",
          "[app][reports][open-windows][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    int games = 0;
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const fs::path& path : case_saves(file)) {
            INFO(path.filename().string() << ", mode " << static_cast<int>(mode));
            const fs::path folder = test::unique_root("openmoo2-landing-name");
            fs::create_directories(folder);
            auto g = open(path, data, rules, folder);
            const auto planet = app::hotseat_game(g->session) ? std::nullopt : lonely_colony(g->session);
            if (!planet || g->session.save->header.stardate_x10 == 35000) {
                fs::remove_all(folder);
                continue;
            }
            g->session.game_mode = g->session.program_mode.emplace(mode);
            g->session.pending_landing = planet;
            auto map = app::build_galaxy_map(g->session, "landing");
            REQUIRE(map);
            app::arm_research_prompt(g->session, **map);
            g->stack.request(ui::Transition::restart(std::move(*map)));
            REQUIRE(next_window(*g));
            REQUIRE(g->shown() == "landing");
            const std::uint8_t star = g->session.save->planets[*planet].star;
            const std::string before = g->session.save->stars[star].name;
            g->give("click 320 300");
            g->run(3);
            const auto* scene = dynamic_cast<const ui::LandingScreen*>(g->stack.top());
            REQUIRE(scene != nullptr);
            REQUIRE(scene->overlay() != nullptr);  // the prompt
            for (std::size_t n = 0; n < before.size(); ++n) {
                g->give("key backspace");
            }
            for (const char* letter : {"q", "u", "i", "x"}) {
                g->give(std::string{"key "} + letter);
            }
            g->run(ui::kMarkRestTicks);  // Enter as somebody presses it who has seen the prompt (#1420)
            g->give("key enter");
            const std::string now = g->session.save->stars[star].name;
            REQUIRE(now != before);
            const ui::NoticeBoxScreen* box = nullptr;
            for (int n = 0; n < 200 && box == nullptr; ++n) {
                g->run(1);
                box = dynamic_cast<const ui::NoticeBoxScreen*>(g->stack.top());
            }
            REQUIRE(box != nullptr);
            CHECK(box->text().find(now + " ") != std::string::npos);
            CHECK(box->text().find(before) == std::string::npos);
            ++games;
            fs::remove_all(folder);
            break;  // one game of each mode
        }
    }
    CHECK(games == 2);
}

TEST_CASE("open windows: a window open while the program is closed comes back (#554)",
          "[app][reports][open-windows][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    constexpr int kStatement = 1, kTreatyOffer = 0x1C;
    REQUIRE_FALSE(sim::is_proposal_message(kStatement));
    REQUIRE(sim::is_proposal_message(kTreatyOffer));
    int games = 0;
    for (const fs::path& path : case_saves(file)) {
        const std::string name = path.filename().string();
        for (const int message : {kStatement, kTreatyOffer}) {
            INFO(name << " message " << message);
            const fs::path folder = test::unique_root("openmoo2-open-windows");
            fs::create_directories(folder);
            auto first = open(path, data, rules, folder);
            if (app::hotseat_game(first->session) || !put_windows(*first, message)) {
                continue;
            }
            const Read through = read_windows(std::move(first), data, rules, folder, false);
            auto second = open(path, data, rules, folder);
            REQUIRE(put_windows(*second, message));
            const Read left = read_windows(std::move(second), data, rules, folder, true);
            CHECK(left.windows == through.windows);
            CHECK(std::ranges::count(through.windows, std::string{"news 0"}) == 1);
            CHECK(std::ranges::count(through.windows, std::string{"notice-box 0"}) >= 2);
            CHECK(std::ranges::any_of(through.windows, [](const auto& w) { return w.starts_with("audience"); }));
            CHECK(save_test::differences(left.game, through.game, {}) == "");
            std::string all;
            for (const std::string& w : through.windows) {
                all += w + "; ";
            }
            WARN(name << " message " << message << ": " << all);
            ++games;
            fs::remove_all(folder);
        }
    }
    CHECK(games > 0);
}

// The colony table of the game is full, or everything free is kept for others (#1382): YES to the question of a ship
// founds nothing. The player reads why, the ship waits, the windows of the turn go on, and the next turn asks again.
TEST_CASE("open windows: settlers without a free colony record are told so and the turn goes on (#1382)",
          "[app][reports][open-windows][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    constexpr int kFree = -1, kPlanetKind = 4, kPlanet = 3, kController = 0x37, kDeclined = 0x35, kExplored = 0x33,
                  kNew = 0x80;
    struct Place {
        int star = kFree, planet = kFree;
    };
    // A star with a free planet of the kind a colony wants.
    const auto place = [&](const sim::TurnState& ts) {
        Place out;
        for (int p = 0; p < ts.num_planets && out.planet == kFree; ++p) {
            if (ts.planets.i16(p, 0) == kFree && ts.planets.u8(p, kPlanetKind) == kPlanet) {
                out = {ts.planets.u8(p, 2), p};
            }
        }
        return out;
    };
    int games = 0;
    for (const fs::path& path : case_saves(file)) {
        if (games == 2) {
            break;
        }
        // As the ship's order names its planet; with a choice of the planet; with a record left; in Classic.
        enum class Way : std::uint8_t { ordered, chosen, room, classic };
        for (const Way way : {Way::ordered, Way::chosen, Way::room, Way::classic}) {
            INFO(path.filename().string() << " way " << static_cast<int>(way));
            const fs::path folder = test::unique_root("openmoo2-no-room");
            fs::create_directories(folder);
            auto g = open(path, data, rules, folder);
            auto next = *g->session.save;
            auto state = save::to_turn_state(next, "no room");
            REQUIRE(state);
            const Place to = place(*state);
            const int viewer = g->session.viewer;
            const int ship = state->num_ships;
            if (app::hotseat_game(g->session) || to.planet == kFree || state->stardate == 35000 ||
                ship + 1 >= state->ships.count()) {
                fs::remove_all(folder);
                break;
            }
            games += way == Way::ordered ? 1 : 0;
            state->num_ships = ship + 2;
            for (int k = 0; k < state->ships.record_size(); ++k) {
                state->ships.w8(ship, k, 0);
                state->ships.w8(ship + 1, k, 0);
            }
            // Beside it a warship finished in this turn: it counts and leaves once nothing asks any more.
            state->ships.w8(ship + 1, 0x63, viewer);
            state->ships.w16(ship + 1, 0x65, to.star);
            state->ships.w16(ship + 1, 0x74, 0xFFFF);
            state->ships.w8(ship + 1, kNew, 1);
            state->ships.w8(ship, 0x11, 1);  // a colony ship in orbit
            state->ships.w8(ship, 0x63, viewer);
            state->ships.w16(ship, 0x65, to.star);
            state->ships.w16(ship, 0x74, 0xFFFF);
            state->ships.w16(ship, 0x1C, way == Way::chosen ? 0xFFFF : to.planet);
            state->ships.w8(ship, 0x24, way == Way::chosen ? 0 : 1);
            state->stars.w8(to.star, kController, viewer);
            state->stars.add_to_mask(to.star, kExplored, static_cast<int>(sim::layout_of(state->players).bit(viewer)));
            state->stars.set_mask(to.star, kDeclined, 0);
            state->colonise_done.fill(0);
            state->reports_done = 0;
            for (int c = 0; c < state->colonies.count(); ++c) {
                if (state->colonies.i16(c, 2) == kFree || c >= state->num_colonies) {
                    state->colonies.w8(c, 1, way == Way::room ? viewer : 0xFF);
                }
            }
            REQUIRE_FALSE(save::apply_turn_state(next, *state));
            g->session.save = std::make_shared<const save::SaveFile>(std::move(next));
            g->session.pending_summary = true;
            g->session.program_mode = way == Way::classic ? save::SidecarMode::classic : save::SidecarMode::modern;
            g->session.game_takes_program_mode();
            auto map = app::build_galaxy_map(g->session, "no room");
            REQUIRE(map);
            app::arm_research_prompt(g->session, **map);
            g->stack.request(ui::Transition::restart(std::move(*map)));
            g->session.undo.observe(g->session);
            // The windows before the question are closed, the question gets its YES.
            bool asked = false;
            for (int n = 0; n < 40 && !asked && next_window(*g); ++n) {
                asked = g->shown() == (way == Way::chosen ? "planet-choice" : "confirm-box");
                if (!asked) {
                    close_window(*g);
                }
            }
            REQUIRE(asked);
            if (way == Way::chosen) {
                // The planet is taken by its picture; where it lies depends on the system, so the box is searched, all
                // but its button CLOSE.
                ui::GuideAnswer close;
                g->stack.top()->guide_place({.part = ui::GuidePart::button, .button = ui::GuideButton::back}, close);
                REQUIRE(close.field.w > 0);
                for (int y = 60; y < 420 && g->shown() == "planet-choice"; y += 4) {
                    for (int x = 60; x < 580 && g->shown() == "planet-choice"; x += 4) {
                        if (close.field.contains({x, y})) {
                            continue;
                        }
                        const std::string at = std::to_string(x) + " " + std::to_string(y);
                        g->give("press " + at);
                        g->give("release " + at);
                        g->run(2);
                        if (g->shown() == "notice-box") {
                            g->give("key escape");
                            g->run(2);
                        }
                    }
                }
                REQUIRE(g->shown() == "confirm-box");
            }
            g->give("key y");
            CHECK(next_window(*g));
            const int colony = [&] {
                const auto now = save::to_turn_state(*g->session.save, "no room");
                REQUIRE(now);
                return static_cast<int>(now->planets.i16(to.planet, 0));
            }();
            if (way == Way::room) {
                CHECK(colony >= 0);
                CHECK(g->shown() == "landing");
                fs::remove_all(folder);
                continue;
            }
            CHECK(colony == kFree);  // nothing founded, the ship still waits
            CHECK(g->session.save->ships[static_cast<std::size_t>(ship)].used());
            if (way == Way::classic) {
                // The original's code goes on without a word (#1610): the summary comes, and the star asks no more.
                CHECK(g->shown() == "turn-summary");
                close_window(*g);
                for (int n = 0; n < 40 && next_window(*g) && g->shown() != "turn-box"; ++n) {
                    CHECK(g->shown() != "planet-choice");
                    CHECK(g->shown() != "confirm-box");
                    CHECK(g->shown() != "notice-box");
                    close_window(*g);
                }
                fs::remove_all(folder);
                continue;
            }
            CHECK(g->shown() == "notice-box");
            g->session.undo.observe(g->session);
            CHECK(g->session.undo.size() == 0);  // before a later message could end the chain (#1921)
            bool summary = false;
            for (int n = 0; n < 40 && g->shown() != "turn-box"; ++n) {
                CHECK(g->shown() != "planet-choice");  // the same star does not ask twice
                CHECK(g->shown() != "confirm-box");
                summary = summary || g->shown() == "turn-summary";
                close_window(*g);
                if (!next_window(*g)) {
                    break;
                }
            }
            CHECK(summary);
            CHECK(g->session.save->ships[static_cast<std::size_t>(ship) + 1].raw[kNew] == 0);
            // The marks of these windows are no order of the player: nothing to take back (#1919).
            g->session.undo.observe(g->session);
            CHECK(g->session.undo.size() == 0);
            // Another turn asks again.
            auto later = *g->session.save;
            auto then = save::to_turn_state(later, "no room");
            REQUIRE(then);
            ++then->stardate;
            then->reports_done = 0;
            then->colonise_done.fill(0);  // the turn does it
            CHECK(sim::next_colonise_question(*then, static_cast<sim::PlayerId>(viewer)).has_value());
            fs::remove_all(folder);
        }
    }
    CHECK(games > 0);
}
