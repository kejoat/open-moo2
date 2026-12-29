// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated (#1471): every file of the player's data is taken away in turn while the windows after a turn wait. No
// window is lost without a word, none comes twice, what asks something comes when the file is back, and the same game
// is left as with whole data. Owner's PC only: MOO2_LBX_DIR names the data folder, OPENMOO2_BATTLE_SAVE_CASES the case
// file of battle_save_data_test.cpp, whose first game of one human is taken.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/turn_windows.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/audio/stream.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_windows.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "save_differences.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kMessageTo = 0x657, kEliminated = 0x24, kBreakthrough = 0x30, kQueue = 0x115;
constexpr int kStatement = 1, kTreatyOffer = 0x1C;

struct Game {
    app::Options options;
    app::Session session;
    ui::ScreenStack stack;
};

std::unique_ptr<Game> open(const fs::path& file, const fs::path& data,
                           const std::shared_ptr<const content::GameRules>& rules, const fs::path& folder,
                           save::SidecarMode mode = save::SidecarMode::modern) {
    auto g = std::make_unique<Game>();
    g->options.load = content::to_utf8(file);
    g->options.data_dir = content::to_utf8(data);
    g->session.rules = rules;
    g->session.game_mode = mode;
    g->session.program_mode = mode;
    g->session.language = Language::english;
    g->session.language_chosen = true;
    g->session.comforts = mode == save::SidecarMode::modern ? ComfortFeatures{} : ComfortFeatures::none();
    g->session.comforts.turn_warning = false;
    g->session.save_dir = folder;
    g->stack.set_fade_speed(0);
    auto map = app::open_galaxy_map(g->options, g->session);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
    g->stack.push(std::move(*map));
    g->session.finish_edition_check(false);  // it reads the files that are taken away
    return g;
}

// The other kinds: two empires with words, a leader, a spy, colonies without orders, and what the program itself tells.
void add_the_others(app::Session& s, sim::TurnState& state, const std::vector<int>& others) {
    const int me = s.viewer;
    state.players.w8(others[0], kMessageTo + me, kStatement);
    state.players.w8(others[1], kMessageTo + me, kTreatyOffer);
    // A leader of the empire with a new level, and what its own spy has stolen.
    constexpr int kLeader = 5;
    state.leaders.w8(kLeader, 0x39, 0);
    state.leaders.w16(kLeader, 0x35, -1);
    state.leaders.w8(kLeader, 0x3A, me);
    state.leaders.w8(kLeader, 0x38, 1);
    state.spy_reports.assign(1, {});
    state.spy_reports[0][0] = 1;
    state.spy_reports[0][1] = static_cast<std::uint8_t>(me);
    state.spy_reports[0][4] = 0xFF;
    state.spy_reports[0][5] = static_cast<std::uint8_t>(others[0]);
    state.spy_reports[0][6] = 20;
    int idle = 0;  // two colonies without orders, the first of them with conquered people nobody has decided about
    for (int c = 0; c < state.num_colonies && idle < 2; ++c) {
        if (state.colonies.i8(c, 0) == me && state.colonies.u8(c, 6) == 0) {
            state.colonies.w16(c, kQueue, 0xFFFF);
            if (++idle == 1) {
                state.colonies.w8(c, 0x12F, 4);
                state.colonies.w32(c, 0x0C, state.colonies.u32(c, 0x0C) | 0x400U);
            }
        }
    }
    REQUIRE(idle > 0);
    s.pending_invaders = sim::InvaderNotice{.room = true, .line = 1};
    s.pending_news = {{.kind = 1, .intro = "Good evening", .text = "Something happened"}};
    s.pending_reports = {"The first report", "The second report"};
    s.pending_summary = true;
}

// Every kind of window after a turn that the game can have at once, or three arrivals alone, behind which nothing else
// asks for the map again; false when there are no two other empires.
bool put_windows(Game& g, bool arrivals_alone) {
    app::Session& s = g.session;
    auto next = std::make_shared<save::SaveFile>(*s.save);
    auto state = save::to_turn_state(*next, "chain");
    REQUIRE(state);
    const int me = s.viewer;
    std::vector<int> others;
    for (int e = 0; e < state->num_players; ++e) {
        state->players.w8(e, kMessageTo + me, 0);
        if (e != me && state->players.u8(e, kEliminated) == 0) {
            others.push_back(e);
        }
    }
    if (others.size() < 2) {
        return false;
    }
    state->players.w8(me, kBreakthrough, 0);
    state->players.w8(me, 0x8BA, 0);
    if (state->players.u8(me, 0x321) == 0) {
        state->players.w8(me, 0x321, 29);
    }
    for (int star = 0; star < state->num_stars; ++star) {  // three arrivals
        state->stars.w8(star, 0x28, 0);
        state->stars.w8(star, 0x34, star < 3 ? 1 << me : 0);
    }
    for (int c = 0; c < state->num_colonies; ++c) {  // nobody waits for orders yet
        if (state->colonies.i8(c, 0) == me && state->colonies.i16(c, kQueue) == -1) {
            state->colonies.w16(c, kQueue, 0xFFFE);
        }
    }
    state->spy_reports.clear();
    for (int l = 0; l < state->leaders.count(); ++l) {
        if (state->leaders.u8(l, 0x3A) == me) {
            state->leaders.w8(l, 0x38, 0);
        }
    }
    s.pending_invaders.reset();
    s.pending_news.clear();
    s.pending_reports.clear();
    s.pending_summary = false;
    if (!arrivals_alone) {
        add_the_others(s, *state, others);
    }
    state->reports_done = 0;
    REQUIRE_FALSE(save::apply_turn_state(*next, *state));
    s.save = next;
    auto map = app::build_galaxy_map(s, "chain");
    REQUIRE(map);
    app::arm_research_prompt(s, **map);
    g.stack.request(ui::Transition::restart(std::move(*map)));
    return true;
}

struct Read {
    std::map<std::string, int> windows{};
    int count = 0;
    int held = 0;       // questions that waited for the file
    bool told = false;  // the player was told that a window is missing
    save::Bytes game{};
    [[nodiscard]] int of(const std::string& name) const {
        const auto it = windows.find(name);
        return it != windows.end() ? it->second : 0;
    }
};

// The build queues of the colonies that have nothing to build: a colony whose screen was never shown keeps them empty.
std::vector<save_test::Range> empty_queues(const save::Bytes& game) {
    constexpr std::size_t kColonies = 0x25D, kColony = 0x169, kQueueBytes = 14, kColonyCount = 250;
    std::vector<save_test::Range> out;
    for (std::size_t c = 0; c < kColonyCount && kColonies + (c + 1) * kColony <= game.size(); ++c) {
        const std::size_t at = kColonies + c * kColony + kQueue;
        if (game[at] == 0xFF && game[at + 1] == 0xFF) {
            out.push_back({at, at + kQueueBytes, "a colony left without a project"});
        }
    }
    return out;
}

// Closes the window on top with Escape, else with a click.
void close_window(Game& g) {
    const ui::Screen* open = g.stack.top();
    const std::string name{open->name()};
    const auto there = [&] { return !g.stack.finished() && g.stack.top() == open; };
    for (int k = 0; k < 200 && there(); ++k) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::escape;
        g.stack.handle(e);
        for (int t = 0; t < 10 && there(); ++t) {
            g.stack.tick();
        }
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent click;
            click.type = type;
            click.button = ui::MouseButton::left;
            click.pos = {320, 300};
            if (there()) {
                g.stack.handle(click);
            }
        }
    }
    INFO("window " << name);
    REQUIRE_FALSE(there());
}

// Reads the windows as a player does: a notice about the file brings it back, and TURN asks again.
Read read_windows(Game& g, const fs::path& away, const fs::path& file) {
    Read out;
    app::Session& s = g.session;
    const auto date = s.save->header.stardate_x10;
    int quiet = 0;
    for (int n = 0; n < 4000 && quiet < 5; ++n) {
        g.stack.tick();
        REQUIRE_FALSE(g.stack.finished());  // the map never goes
        out.told = out.told || !s.lost_told.empty();
        if (!s.data_notice.empty()) {
            INFO(s.data_notice);
            CHECK(s.data_notice.find(content::to_utf8(file.filename())) != std::string::npos);
            s.data_notice.clear();
        }
        auto* map = dynamic_cast<ui::GalaxyMapScreen*>(g.stack.top());
        if (map != nullptr && s.windows_held) {
            ++out.held;
            if (out.held > 1 && fs::exists(away)) {
                test::rename_when_free(away, file);  // the first TURN finds it still away
            }
            REQUIRE(out.held < 10);
            CHECK(map->press_turn().kind == ui::Transition::Kind::stay);
            continue;
        }
        if (map != nullptr) {
            quiet = map->has_start_prompt() ? 0 : quiet + 1;
            continue;
        }
        const std::string name{g.stack.top()->name()};
        if (name == "turn-box") {
            break;
        }
        quiet = 0;
        ++out.windows[name];
        ++out.count;
        REQUIRE(out.count < 60);
        close_window(g);
    }
    CHECK(s.save->header.stardate_x10 == date);  // no turn has run
    CHECK_FALSE(app::waiting_windows(s));
    // A colony that was left without a project (#1803) keeps the reports open: it is asked for again after a load.
    const auto state = save::to_turn_state(*s.save, "chain");
    REQUIRE(state);
    // So does a question about conquered people that was closed without an answer.
    CHECK((save::reports_done(*s.save, s.viewer) || sim::next_idle_colony(*state, s.viewer).has_value() ||
           sim::next_conquered_colony(*state, s.viewer).has_value()));
    auto bytes = save::serialize_save(*s.save, "chain");
    REQUIRE(bytes);
    out.game = *bytes;
    return out;
}

// Nothing of the folder is in memory any more; the map that stands there keeps its pictures. `gone` is moved away.
void forget_data(Game& g, const fs::path& data, const fs::path& gone = {}) {
    g.session.assets.reset();
    if (!gone.empty()) {
        test::rename_when_free(gone, gone.string() + ".away");
    }
    g.session.files = std::make_unique<content::DataFiles>(data);
    app::open_assets(g.session);
}

// The files that were read since forget_data(): they are in memory and open without being there.
std::vector<std::string> files_read(Game& g, const fs::path& data, const std::vector<std::string>& names) {
    std::vector<std::string> out;
    for (const std::string& name : names) {
        test::rename_when_free(data / name, data / (name + ".away"));
        if (g.session.files->archive(name)) {
            out.push_back(name);
        }
        test::rename_when_free(data / (name + ".away"), data / name);
    }
    return out;
}

std::string joined(const std::set<std::string>& all) {
    std::string out;
    for (const std::string& one : all) {
        out += one + " ";
    }
    return out;
}

// The files of the player's data but the music, copied into the new folder `data`; gives their names.
std::vector<std::string> copy_data(const std::string& dir, const fs::path& data) {
    fs::create_directories(data);
    std::vector<std::string> names;
    for (const auto& entry : fs::directory_iterator(content::from_utf8(dir))) {
        const std::string name = content::to_upper_ascii(content::to_utf8(entry.path().filename()));
        if (entry.is_regular_file() && name.ends_with(".LBX") && !name.starts_with("STREAM")) {  // no music
            fs::copy_file(entry.path(), data / name);
            names.push_back(name);
        }
    }
    std::ranges::sort(names);
    return names;
}

// The first game of one human in the case file that takes the windows.
std::unique_ptr<Game> first_game(const std::string& cases, const fs::path& data,
                                 const std::shared_ptr<const content::GameRules>& rules, const fs::path& folder,
                                 save::SidecarMode mode = save::SidecarMode::modern) {
    std::ifstream in(content::from_utf8(cases));
    std::unique_ptr<Game> found;
    for (std::string line; !found && std::getline(in, line);) {
        std::istringstream words(line);
        std::string name;
        if (!(words >> name) || name[0] == '#') {
            continue;
        }
        auto g = open(content::from_utf8(cases).parent_path() / content::from_utf8(name), data, rules, folder, mode);
        if (!app::hotseat_game(g->session) && put_windows(*g, true)) {
            found = std::move(g);
        }
    }
    INFO("a game of one human in " << cases);
    REQUIRE(found != nullptr);
    return found;
}

// Three arrivals wait, and before them a colony ship at a free planet, for which the empire has no colony record left.
// `ordered`: the ship was sent to that planet; else the player chooses one. `arrived`: it is the first one at that
// star, so a report of its arrival waits as well. `place`: a colony record is left after all. Returns the star.
int put_settlers(Game& g, bool ordered, bool arrived = false, bool place = false) {
    app::Session& s = g.session;
    auto next = std::make_shared<save::SaveFile>(*s.save);
    auto state = save::to_turn_state(*next, "settlers");
    REQUIRE(state);
    const int me = s.viewer;
    int star = -1;
    int planet = -1;
    for (int n = 3; n < state->num_stars && planet < 0; ++n) {
        for (int k = 0; k < 5 && planet < 0; ++k) {
            const int p = state->stars.i16(n, 0x4A + 2 * k);
            if (p >= 0 && state->planets.u8(p, 4) == 3 && state->planets.i16(p, 0) == -1) {
                star = n;
                planet = p;
            }
        }
    }
    REQUIRE(planet >= 0);
    for (int n = 0; n < state->num_stars; ++n) {
        state->stars.w8(n, 0x37, n == star ? me : 0xFF);
    }
    state->stars.w8(star, 0x33, state->stars.u8(star, 0x33) | (1 << me));  // visited
    state->stars.w8(star, 0x35, 0);
    if (arrived) {
        state->stars.w8(star, 0x28, 0);  // nothing is found there
        state->stars.w8(star, 0x34, state->stars.u8(star, 0x34) | (1 << me));
    }
    std::ranges::fill(state->colonise_done, std::uint8_t{0});
    for (int c = 0; c < state->colonies.count(); ++c) {
        if (state->colonies.i8(c, 1) == me) {
            state->colonies.w8(c, 1, 0xFF);
        }
    }
    for (int c = 0; place && c < state->colonies.count(); ++c) {
        if (state->colonies.u8(c, 0) == 0xFF) {
            state->colonies.w8(c, 1, me);
            break;
        }
    }
    int ship = 0;
    while (ship < state->num_ships && (state->ships.u8(ship, 0x63) != me || state->ships.u8(ship, 0x64) > 2)) {
        ++ship;
    }
    REQUIRE(ship < state->num_ships);
    state->ships.w8(ship, 0x11, 1);
    state->ships.w8(ship, 0x64, 0);
    state->ships.w16(ship, 0x65, star);
    state->ships.w16(ship, 0x1C, ordered ? planet : 0xFFFF);
    state->ships.w16(ship, 0x24, ordered ? 1 : 0);
    state->reports_done = 0;
    REQUIRE_FALSE(save::apply_turn_state(*next, *state));
    s.save = next;
    auto map = app::build_galaxy_map(s, "settlers");
    REQUIRE(map);
    app::arm_research_prompt(s, **map);
    g.stack.request(ui::Transition::restart(std::move(*map)));
    return star;
}

// Clicks through the box with the planets until one of them asks for a yes.
void pick_planet(Game& g) {
    for (int y = 160; y <= 330; y += 12) {
        for (int x = 170; x <= 470 && g.stack.top()->name() == "planet-choice"; x += 12) {
            ui::InputEvent click;
            click.type = ui::InputEvent::Type::mouse_down;
            click.button = ui::MouseButton::left;
            click.pos = {x, y};
            g.stack.handle(click);
            click.type = ui::InputEvent::Type::mouse_up;
            g.stack.handle(click);
            if (g.stack.top()->name() == "notice-box") {  // nothing can be founded there
                close_window(g);
            }
        }
    }
    REQUIRE(g.stack.top()->name() == "confirm-box");
}

}  // namespace

TEST_CASE("window chain: settlers without a place wait, and the other windows follow (#1610)", "[app][reports][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (dir.empty() || cases.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    const fs::path folder = test::unique_root("openmoo2-settlers");
    fs::create_directories(folder);
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        for (const bool ordered : {true, false}) {
            const bool classic = mode == save::SidecarMode::classic;
            CAPTURE(classic, ordered);
            auto g = first_game(cases, content::from_utf8(dir), rules, folder, mode);
            put_settlers(*g, ordered);
            std::map<std::string, int> seen;
            const auto ships = g->session.save->ship_count;
            const auto date = g->session.save->header.stardate_x10;
            int quiet = 0;
            for (int n = 0; n < 2000 && quiet < 5; ++n) {
                g->stack.tick();
                REQUIRE_FALSE(g->stack.finished());
                const std::string name{g->stack.top()->name()};
                if (name == "galaxy-map") {
                    quiet = dynamic_cast<ui::GalaxyMapScreen&>(*g->stack.top()).has_start_prompt() ? 0 : quiet + 1;
                    continue;
                }
                if (name == "turn-box") {
                    break;
                }
                quiet = 0;
                ++seen[name];
                REQUIRE(seen[name] < 10);
                if (name == "planet-choice") {
                    pick_planet(*g);
                }
                if (g->stack.top()->name() == "confirm-box") {
                    ui::InputEvent yes;
                    yes.type = ui::InputEvent::Type::key_down;
                    yes.key = ui::Key::character;
                    yes.character = 'y';
                    g->stack.handle(yes);
                } else {
                    close_window(*g);
                }
            }
            CHECK(seen[ordered ? "confirm-box" : "planet-choice"] == 1);  // asked once, not again in this turn
            CHECK(seen["notice-box"] == (classic ? 0 : 1));               // the Remake says why
            CHECK(seen["arrival-report"] == 3);
            CHECK(g->session.save->ship_count == ships);
            CHECK(g->session.save->header.stardate_x10 == date);
            CHECK_FALSE(app::waiting_windows(g->session));
        }
    }
    fs::remove_all(folder);
}

TEST_CASE("window chain: who settles sees the map as it is behind the next windows (#1780)", "[app][reports][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (dir.empty() || cases.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    const fs::path folder = test::unique_root("openmoo2-settlers-map");
    fs::create_directories(folder);
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    struct Case {
        bool ordered = false;  // the ship was sent to the planet; else the player picks one
        bool yes = false;
    };
    for (const Case c : {Case{true, true}, Case{true, false}, Case{false, true}}) {
        CAPTURE(c.ordered, c.yes);
        auto g = first_game(cases, content::from_utf8(dir), rules, folder, save::SidecarMode::classic);
        app::Session& s = g->session;
        // What a turn would have left: no star has an owner on the map.
        auto held = std::make_shared<sim::HeldMap>();
        held->owners.assign(s.save->stars.size(), sim::kNoOwner);
        s.new_ships_unread.map = held;
        const int star = put_settlers(*g, c.ordered, false, true);
        const auto asks = [&g] {
            const std::string name{g->stack.top()->name()};
            return name == "planet-choice" || name == "confirm-box";
        };
        for (int n = 0; n < 2000 && !asks(); ++n) {
            g->stack.tick();
            if (!asks() && g->stack.top()->name() != "galaxy-map") {
                close_window(*g);
            }
        }
        if (!c.ordered) {
            pick_planet(*g);
        }
        REQUIRE(g->stack.top()->name() == "confirm-box");
        CHECK(s.new_ships_unread.map);
        ui::InputEvent answer;
        answer.type = ui::InputEvent::Type::key_down;
        answer.key = ui::Key::character;
        answer.character = c.yes ? 'y' : 'n';
        g->stack.handle(answer);
        g->stack.tick();
        CHECK(static_cast<bool>(s.new_ships_unread.map) == !c.yes);
        const auto map = app::build_galaxy_map(s, "settled");
        REQUIRE(map);
        const auto& shown = dynamic_cast<const ui::GalaxyMapScreen&>(**map).view();
        CHECK((shown.stars.at(static_cast<std::size_t>(star)).name_tone == sim::NameTone::owner) == c.yes);
    }
    fs::remove_all(folder);
}

TEST_CASE("window chain: after the choice of a planet no report of the arrival at that star comes (#1753)",
          "[app][reports][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (dir.empty() || cases.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    const fs::path folder = test::unique_root("openmoo2-settlers-report");
    fs::create_directories(folder);
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    // How many reports of an arrival come. The choice is left with Escape, the question about an ordered planet with
    // NO.
    // `hero_first`: the switch that tells of a hero found before everything else, on by default (#817).
    const auto reports = [&](save::SidecarMode mode, bool ordered, bool arrived, bool hero_first) {
        auto g = first_game(cases, content::from_utf8(dir), rules, folder, mode);
        if (!g->session.sidecar) {
            g->session.sidecar.emplace();
        }
        g->session.sidecar->options.clear();
        if (hero_first) {
            g->session.sidecar->options.emplace_back("fix.leaders.discovery_first");
        }
        put_settlers(*g, ordered, arrived);
        // The arrivals that are not told yet, in the running game and in the one a save would hold now.
        const auto untold = [&g](const save::SaveFile& game) {
            auto state = save::to_turn_state(game, "arrivals");
            REQUIRE(state);
            int n = 0;
            for (int s = 0; s < state->num_stars; ++s) {
                n += sim::arrival_at(*state, static_cast<sim::PlayerId>(g->session.viewer), s) ? 1 : 0;
            }
            return n;
        };
        const int waiting = untold(*g->session.save);
        std::map<std::string, int> seen;
        int quiet = 0;
        for (int n = 0; n < 2000 && quiet < 5; ++n) {
            g->stack.tick();
            REQUIRE_FALSE(g->stack.finished());
            const std::string name{g->stack.top()->name()};
            if (name == "galaxy-map") {
                quiet = dynamic_cast<ui::GalaxyMapScreen&>(*g->stack.top()).has_start_prompt() ? 0 : quiet + 1;
                continue;
            }
            if (name == "turn-box") {
                break;
            }
            quiet = 0;
            ++seen[name];
            INFO(name);
            REQUIRE(seen[name] < 10);
            if (name == "planet-choice") {
                CHECK(seen["arrival-report"] == 0);  // no arrival is told before
                CHECK(untold(*g->session.save) == waiting - (arrived ? 1 : 0));
                // The Remake can be left while the choice is open: a save goes back behind it, and the choice comes
                // again with what was found there. An original save has no such place.
                CHECK(untold(*app::game_to_save(g->session)) ==
                      (mode == save::SidecarMode::modern || !arrived ? waiting : waiting - 1));
            }
            if (name == "confirm-box") {
                ui::InputEvent no;
                no.type = ui::InputEvent::Type::key_down;
                no.key = ui::Key::character;
                no.character = 'n';
                g->stack.handle(no);
            } else if (name == "arrival-report") {  // Escape shows the facts of its last planet in Classic
                for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                    ui::InputEvent click;
                    click.type = type;
                    click.button = ui::MouseButton::left;
                    click.pos = {20, 20};
                    g->stack.handle(click);
                }
            } else {
                close_window(*g);
            }
        }
        CHECK(seen[ordered ? "confirm-box" : "planet-choice"] == 1);
        CHECK_FALSE(app::waiting_windows(g->session));
        return seen["arrival-report"];
    };
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        for (const bool hero_first : {false, true}) {
            CAPTURE(mode == save::SidecarMode::classic, hero_first);
            // The question with yes and no tells nothing of the star.
            CHECK(reports(mode, true, true, hero_first) == reports(mode, true, false, hero_first) + 1);
            CHECK(reports(mode, false, true, hero_first) == reports(mode, false, false, hero_first));
        }
    }
    fs::remove_all(folder);
}

TEST_CASE("window chain: the film of a wave that is missing or damaged is told (#1611)", "[app][reports][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (dir.empty() || cases.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    const fs::path folder = test::unique_root("openmoo2-wave", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    const fs::path data = folder / "data";
    (void)copy_data(dir, data);
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    audio::NullSink silent;
    const fs::path film = data / "ANATKFIN.LBX";
    for (const std::string what : {"whole", "damaged", "missing"}) {
        INFO(what);
        if (what == "damaged") {
            std::ofstream(film, std::ios::binary | std::ios::trunc) << "no film at all";
        } else if (what == "missing") {
            fs::remove(film);
        }
        auto g = first_game(cases, data, rules, folder);
        g->session.audio_sink = &silent;
        g->session.pending_invaders = sim::InvaderNotice{.room = false, .line = 1};
        const Read r = read_windows(*g, data / "none.away", data / "none");
        CHECK(r.of("event-clip") == (what == "whole" ? 1 : 0));
        CHECK(r.of("notice-box") == (what == "whole" ? 0 : 1));
        CHECK(r.told == (what != "whole"));
        CHECK(r.of("arrival-report") == 3);
    }
    fs::remove_all(folder);
}

TEST_CASE("window chain: the research choice opens without its scientist, Classic waits for him (#1803)",
          "[app][reports][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (dir.empty() || cases.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    const fs::path folder = test::unique_root("openmoo2-scientist", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    const fs::path data = folder / "data";
    const std::vector<std::string> names = copy_data(dir, data);
    for (const std::string& name : names) {
        if (name.starts_with("SR_R") && name.ends_with("_SC.LBX")) {
            fs::remove(data / name);
        }
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        const bool classic = mode == save::SidecarMode::classic;
        CAPTURE(classic);
        auto g = first_game(cases, data, rules, folder, mode);
        app::Session& s = g->session;
        auto next = std::make_shared<save::SaveFile>(*s.save);
        auto state = save::to_turn_state(*next, "scientist");
        REQUIRE(state);
        state->players.w8(s.viewer, 0x321, 0);  // nothing is being researched
        state->players.w8(s.viewer, 0xC4, 3);
        REQUIRE_FALSE(save::apply_turn_state(*next, *state));
        s.save = next;
        const auto window = app::research_window(s);
        CHECK(window.has_value() == !classic);
        CHECK(s.windows_held == classic);
        CHECK((s.data_notice.find("research figures") != std::string::npos) == classic);
        if (classic) {
            // The advice works: a click on the research figures of the map opens the box without the scientist.
            for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                ui::InputEvent click;
                click.type = type;
                click.button = ui::MouseButton::left;
                click.pos = {576, 405};
                g->stack.handle(click);
            }
            g->stack.tick();
            CHECK(g->stack.top()->name().starts_with("research"));
        }
    }
    fs::remove_all(folder);
}

TEST_CASE("window chain: a colony that builds nothing and cannot be shown does not hold the turn (#1803)",
          "[app][reports][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (dir.empty() || cases.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    const fs::path folder = test::unique_root("openmoo2-idle", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    const fs::path data = folder / "data";
    (void)copy_data(dir, data);
    fs::remove(data / "COLONY2.LBX");
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    auto g = first_game(cases, data, rules, folder);
    REQUIRE(put_windows(*g, false));
    int idle = 0;  // nobody waits for a decision about conquered people here: that question holds the turn
    {
        auto next = std::make_shared<save::SaveFile>(*g->session.save);
        auto state = save::to_turn_state(*next, "idle");
        REQUIRE(state);
        for (int c = 0; c < state->num_colonies; ++c) {
            state->colonies.w8(c, 0x12F, 0);
            idle += state->colonies.i8(c, 0) == g->session.viewer && state->colonies.u8(c, 6) == 0 &&
                    state->colonies.i16(c, kQueue) == -1;
        }
        REQUIRE_FALSE(save::apply_turn_state(*next, *state));
        g->session.save = next;
    }
    REQUIRE(idle >= 1);
    const auto date = g->session.save->header.stardate_x10;
    const Read r = read_windows(*g, data / "none.away", data / "none");
    CHECK_FALSE(g->session.windows_held);
    CHECK(r.of("colony") == 0);
    CHECK(r.of("notice-box") >= idle);  // each colony left without a project is told
    // TURN, and whatever it asks first is read: the turn runs.
    for (int n = 0; n < 20 && g->session.save->header.stardate_x10 == date; ++n) {
        if (auto* map = dynamic_cast<ui::GalaxyMapScreen*>(g->stack.top()); map != nullptr) {
            g->stack.request(map->press_turn());
        } else {
            close_window(*g);
        }
        for (int t = 0; t < 100; ++t) {
            g->stack.tick();
        }
    }
    INFO("top " << g->stack.top()->name() << " notice " << g->session.data_notice);
    CHECK_FALSE(g->session.windows_held);
    CHECK(g->session.save->header.stardate_x10 == date + 1);
    fs::remove_all(folder);
}

TEST_CASE("window chain: any file of the data missing, every window still comes once or says so (#1471)",
          "[app][reports][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (dir.empty() || cases.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    const fs::path folder = test::unique_root("openmoo2-chain", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    const fs::path data = folder / "data";
    const std::vector<std::string> names = copy_data(dir, data);
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    // The first game of one human with enough empires.
    fs::path game;
    std::array<Read, 2> all_whole;                 // every window, then the arrivals alone
    std::array<std::vector<std::string>, 2> used;  // the files their windows need
    std::ifstream in(content::from_utf8(cases));
    for (std::string line; game.empty() && std::getline(in, line);) {
        std::istringstream words(line);
        std::string name;
        if (!(words >> name) || name[0] == '#') {
            continue;
        }
        const fs::path path = content::from_utf8(cases).parent_path() / content::from_utf8(name);
        auto g = open(path, data, rules, folder);
        if (!app::hotseat_game(g->session) && put_windows(*g, false)) {
            game = path;
            for (const std::size_t n : {std::size_t{0}, std::size_t{1}}) {
                g = open(path, data, rules, folder);
                REQUIRE(put_windows(*g, n == 1));
                forget_data(*g, data);
                all_whole.at(n) = read_windows(*g, data / "none.away", data / "none");
                used.at(n) = files_read(*g, data, names);
            }
        }
    }
    REQUIRE_FALSE(game.empty());
    for (const Read& whole : all_whole) {
        CHECK(whole.held == 0);
        CHECK_FALSE(whole.told);
        CHECK(whole.of("arrival-report") == 3);
    }
    CHECK(all_whole[0].of("audience") == 2);
    CHECK(all_whole[0].of("leader-notice") == 1);
    CHECK(all_whole[0].of("colony") >= 1);
    CHECK(all_whole[0].count >= 12);
    CHECK(all_whole[1].count == 3);

    std::set<std::string> held;
    std::set<std::string> told;
    CHECK(used[0].size() > 20);
    for (std::size_t n = 0; n < used[0].size() + used[1].size(); ++n) {
        const bool alone = n >= used[0].size();
        const std::string& name = alone ? used[1][n - used[0].size()] : used[0][n];
        const Read& whole = all_whole[alone ? 1 : 0];
        INFO(name << " is missing, arrivals alone: " << alone);
        auto g = open(game, data, rules, folder);
        REQUIRE(put_windows(*g, alone));
        const fs::path file = data / name;
        const fs::path away = data / (name + ".away");
        forget_data(*g, data, file);
        const Read r = read_windows(*g, away, file);
        if (fs::exists(away)) {
            test::rename_when_free(away, file);
        }
        // What asks comes as often as with whole data; what only tells comes, or the player hears of it. A colony
        // that builds nothing may be left out with a word (#1803): its queue then stays empty.
        // The colony with conquered people is always shown in the end: its question waits for the file.
        CHECK((r.of("colony") == whole.of("colony") || (r.told && r.of("colony") >= 1)));
        CHECK(save_test::differences(r.game, whole.game, empty_queues(r.game)) == "");
        for (const std::string tells : {"arrival-report", "audience", "leader-notice", "turn-summary"}) {
            CAPTURE(tells);
            CHECK(r.of(tells) <= whole.of(tells));
            CHECK((r.of(tells) == whole.of(tells) || r.told));
        }
        if (r.held > 0) {
            held.insert(name);
        }
        if (r.told) {
            told.insert(name);
        }
    }
    WARN("waited for: " << joined(held) << "| told about: " << joined(told));
    CHECK(held.size() >= 2);
    CHECK(told.size() >= 3);
    fs::remove_all(folder);
}

TEST_CASE("window chain: stories collected as boxes stay boxes when events as news comes on (#2249)",
          "[app][reports][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (dir.empty() || cases.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    const fs::path folder = test::unique_root("openmoo2-late-news");
    fs::create_directories(folder);
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    auto g = first_game(cases, content::from_utf8(dir), rules, folder, save::SidecarMode::modern);
    for (const bool announced : {false, true}) {
        CAPTURE(announced);
        const std::string intro = announced ? "Good evening" : "";
        g->session.options.event_news = true;  // switched on after the stories were collected
        g->session.pending_news = {{.kind = 1, .intro = intro, .text = "One"},
                                   {.kind = 1, .intro = intro, .text = "Two"}};
        const ui::Transition first = app::next_turn_report(g->session);
        REQUIRE(first.next != nullptr);
        CHECK((first.next->name() == "news") == announced);
        CHECK(g->session.pending_news.size() == (announced ? 0U : 1U));
    }
}
