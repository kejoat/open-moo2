// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated: no second quick Enter does something the first one has not announced (#1412, #1420, #1441,
// docs/design/play-without-mouse.md), in every window of the Remake that a walk through the running program reaches.
//
// The walk begins at the main menu, on the map of a game, at the windows after a turn, at the questions of a turn with
// battles and at a council. In every window it goes to each place with keys, or takes the window's own keys, and plays
// the same moment several times: once with one Enter, then with a second one so many milliseconds later. Both must
// leave the same picture, the same windows and the same game. Exceptions are only what may be pressed several times in
// a row (MarkFields::steps, Screen::stepped_line). Every window found on the way is walked through as well.
//
// Needs MOO2_LBX_DIR; OPENMOO2_BATTLE_SAVE_CASES, OPENMOO2_COUNCIL_TURN_CASES and OPENMOO2_TURN_WINDOW_CASES
// (battle_save_data_test.cpp, council_turn_data_test.cpp, turn_windows_data_test.cpp) name the saves of a running game.
// Prints the windows it has reached.
//
// "mark light" goes through a list of windows with lists in the same program: the marked line lights up from edge
// to edge and nothing beside it does (S159).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "keep_picture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/menus.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/replay_screen.hpp"
#include "openmoo2/app/settings_host.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/races_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
using ui::Key;

namespace {

constexpr int kSettle = 45;  // ticks: fades and the rest of the keys are over
constexpr int ticks_of(int milliseconds) {
    return milliseconds * ui::ScreenStack::kTicksPerSecond / 1000;
}

// One input of a walk: a key, or a click where a window has no keys yet.
struct Step {
    Key key = Key::enter;
    char letter = 0;
    std::uint8_t number = 0;
    bool shift = false;
    std::optional<render::Point> click{};
    std::optional<std::size_t> place{};  // Enter on this place of the window
    [[nodiscard]] std::string words() const {
        if (click) {
            return std::to_string(click->x) + "," + std::to_string(click->y);
        }
        if (place) {
            return "#" + std::to_string(*place);
        }
        if (number != 0) {
            return "F" + std::to_string(number);
        }
        return letter != 0             ? std::string{shift ? "shift+" : ""} + letter
               : key == Key::enter     ? "enter"
               : key == Key::space     ? "space"
               : key == Key::escape    ? "escape"
               : key == Key::down      ? "down"
               : key == Key::page_down ? "page_down"
                                       : "key";
    }
};

enum class Start : std::uint8_t { menu, map, windows, turn, council, report };

// Where a walk begins, and what is pressed until the window stands there.
struct Way {
    Start start = Start::menu;
    std::size_t number = 0;  // the case of the list
    std::vector<Step> steps{};
    render::Size canvas{};  // {} = the original's size
    bool book = true;       // with the encyclopedia
};

struct Files {
    std::string data;
    std::shared_ptr<const content::GameRules> rules;
    std::vector<test::Case> battles;
    std::vector<test::Case> councils;
    std::vector<test::Case> reports;  // one way to each window of the turn, its clicks in `start`
    fs::path folder;
    bool filled_lists = false;  // the campaigns and mods of the repository stand in their lists
};

// The program as its main loop runs it, without a window.
struct World {
    app::Options options{};
    app::Session session{};
    app::GameMenuHost game{};
    app::SettingsHost pages{};
    ui::ScreenStack stack{};
    ComfortSettings settings{};
    std::unique_ptr<app::Comforts> comforts{};
    fs::path folder{};

    ~World() {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }
    World(const World&) = delete;
    World& operator=(const World&) = delete;
    World(World&&) = delete;
    World& operator=(World&&) = delete;
    World(const Files& files, const Way& way) {
        options.headless = true;
        options.data_dir = files.data;
        options.seed = 7;
        if (files.filled_lists) {
            options.campaign_dir = OPENMOO2_SOURCE_DIR "/data/campaigns";
            options.mods_dir = OPENMOO2_SOURCE_DIR "/examples/mods";
        }
        session.rules = files.rules;
        session.game_mode = save::SidecarMode::modern;
        session.program_mode = save::SidecarMode::modern;
        session.language_chosen = true;
        session.comforts = ComfortFeatures{};
        session.comforts.encyclopedia = way.book;
        static int made = 0;  // what one of them saves another one must not find
        folder = files.folder / std::to_string(++made);
        fs::create_directories(folder);
        session.save_dir = folder;
        app::install_settings_pages(session, pages, game, false);
        session.game_menu = [this] {
            auto menu = app::open_game_menu(options, session, game);
            REQUIRE(menu.has_value());
            return ui::Transition::push(std::move(*menu));
        };
        if (files.filled_lists && !files.battles.empty()) {
            // Saves of two games for the page LOAD (#1800, #1802).
            fs::copy_file(files.battles.front().save, folder / "SAVE1.GAM");
            fs::copy_file(files.battles.back().save, folder / "SAVE2.GAM");
        }
        if (files.filled_lists) {
            session.open_mods = [this] {
                auto mods = app::open_mods(options, session);
                REQUIRE(mods.has_value());
                return ui::Transition::push(std::move(*mods));
            };
        }
        stack.set_fade_speed(0);
        if (way.canvas.w > 0) {
            stack.set_canvas(way.canvas);
        }
        comforts = std::make_unique<app::Comforts>(options, session, stack, settings);
        begin(files, way);
        run(kSettle);
        for (const Step& step : way.steps) {
            give(step);
            run(kSettle);
        }
    }
    void run(int ticks) {
        for (int n = 0; n < ticks && !stack.finished(); ++n) {
            stack.tick();
        }
    }
    void press(Key key, char letter = 0, std::uint8_t number = 0, bool shift = false) {
        if (stack.finished()) {
            return;
        }
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = letter != 0 ? Key::character : number != 0 ? Key::function : key;
        e.character = letter;
        e.number = number;
        e.shift = shift;
        if (!comforts->key(e)) {
            stack.handle(e);
        }
    }
    // The mark on a place, as with Tab.
    void go_to(std::size_t place) {
        const ui::MarkFields fields = stack.top()->mark_fields();
        const std::size_t count = fields.places.size();
        if (!fields.areas.empty()) {  // Tab goes through its areas only
            if (!stack.marked_place()) {
                press(Key::tab);
            }
            stack.top()->set_marked(place, fields.names.at(place), fields.places.at(place));
            run(1);
            return;
        }
        for (std::size_t n = 0; n <= count && (!stack.marked_place() || stack.top()->marked() != place); ++n) {
            press(Key::tab);
        }
    }
    void click(render::Point at) {
        ui::InputEvent e;
        e.pos = at;
        e.button = ui::MouseButton::left;
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            stack.handle(e);
        }
    }
    void ready(const Step& step) {
        if (step.place && !stack.finished()) {
            go_to(*step.place);
            run(kSettle);
        }
    }
    void give(const Step& step) {
        ready(step);
        if (step.click) {
            click(*step.click);
        } else {
            press(step.key, step.letter, step.number, step.shift);
        }
    }

private:
    void open(const fs::path& save) {
        options.load = content::to_utf8(save);
        auto map = app::open_galaxy_map(options, session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        stack.push(std::move(*map));
        session.in_game = true;
        // The question about forgotten orders comes with T alone, not between the clicks of a case.
        session.comforts.turn_warning = false;
    }
    void begin(const Files& files, const Way& way) {
        switch (way.start) {
            case Start::menu: {
                auto menu = app::open_main_menu(options, session);
                REQUIRE(menu.has_value());
                stack.push(std::move(*menu));
                break;
            }
            case Start::map:
                open(files.battles.at(way.number).save);
                break;
            case Start::windows:
                open(files.battles.at(way.number).save);
                put_windows();
                break;
            case Start::turn: {
                const test::Case& c = files.battles.at(way.number);
                open(c.save);
                for (const render::Point p : c.start) {
                    run(60);
                    click(p);
                }
                run(120);
                break;
            }
            case Start::report: {
                const test::Case& c = files.reports.at(way.number);
                open(c.save);
                run(120);
                for (const render::Point p : c.start) {
                    click(p);
                    run(120);
                }
                break;
            }
            case Start::council: {
                const test::Case& c = files.councils.at(way.number);
                open(c.save);
                run(5);
                click({578, 453});
                std::size_t next = 0;
                int fought = 0;
                for (int n = 0; n < 400 && stack.top()->name() != "council"; ++n) {
                    run(60);
                    const std::string_view name = stack.top()->name();
                    if (name == "tactical") {
                        if (fought++ % 60 == 2) {
                            click({300, 373});  // AUTO
                        }
                    } else if (name == "ground-combat" || name == "science") {
                        click({320, 240});
                    } else if (name != "council" && name != "turn-battles" && next < c.start.size()) {
                        click(c.start[next++]);
                    }
                }
                break;
            }
        }
    }
    // News, reports, the summary and the words of another empire, as the end of a turn leaves them.
    void put_windows() {
        constexpr int kMessageToMe = 0x657, kEliminated = 0x24, kGreeting = 1;
        auto next = *session.save;
        auto state = save::to_turn_state(next, "windows");
        REQUIRE(state);
        for (int e = 0; e < state->num_players; ++e) {
            if (e != session.viewer && state->players.u8(e, kEliminated) == 0) {
                state->players.w8(e, kMessageToMe + session.viewer, kGreeting);
                break;
            }
        }
        state->reports_done = 0;
        REQUIRE_FALSE(save::apply_turn_state(next, *state));
        session.save = std::make_shared<const save::SaveFile>(std::move(next));
        session.pending_news = {{.kind = 1, .intro = "Good evening", .text = "Something happened"},
                                {.kind = 2, .intro = "And", .text = "something else"}};
        session.pending_reports = {"The first report", "The second report"};
        session.pending_summary = true;
        auto map = app::build_galaxy_map(session, "windows");
        REQUIRE(map);
        app::arm_research_prompt(session, **map);
        stack.request(ui::Transition::restart(std::move(*map)));
    }
};

// The first line of each window in the list of turn_windows_data_test.cpp: its save and the clicks that lead there.
std::vector<test::Case> read_reports(const fs::path& file) {
    std::ifstream in(file);
    REQUIRE(in);
    std::set<std::string> screens;
    std::vector<test::Case> out;
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::string screen, save, picture;
        if (!(words >> screen >> save >> picture) || screen[0] == '#' || !screens.insert(screen).second) {
            continue;
        }
        test::Case c{.save = content::from_utf8(save), .start = {}, .clicks = {}};
        for (std::string word; words >> word;) {
            if (word.starts_with("clicks=")) {
                std::istringstream list(word.substr(7));
                char between = 0;
                for (render::Point p; list >> p.x >> between >> p.y; list >> between) {
                    c.start.push_back(p);
                }
            }
        }
        out.push_back(std::move(c));
    }
    return out;
}

// What is left of a moment: the windows, the picture with its colours, the orders and the date.
struct Left {
    std::string windows{};
    std::size_t picture = 0;
    std::size_t orders = 0;
    std::uint32_t date = 0;
    bool operator==(const Left&) const = default;
};

Left what_is_left(World& w) {
    Left out;
    if (w.stack.finished()) {
        out.windows = "(closed)";
        return out;
    }
    for (const std::string_view name : w.stack.names()) {
        out.windows += std::string{name} + " ";
    }
    ui::InputEvent hand;  // takes the mark away: a second Enter may show it
    hand.type = ui::InputEvent::Type::mouse_move;
    hand.pos = {639, 479};
    w.stack.handle(hand);
    w.stack.tick();
    ui::Surface surface;
    w.stack.draw(surface);
    const auto pixels = surface.pixels().pixels();
    std::string bytes(pixels.begin(), pixels.end());
    for (const auto& c : surface.rgb_palette().colors) {
        bytes += {static_cast<char>(c.r), static_cast<char>(c.g), static_cast<char>(c.b)};
    }
    out.picture = std::hash<std::string>{}(bytes);
    for (const std::string& line : w.session.journal) {
        out.orders = out.orders * 31 + std::hash<std::string>{}(line);
    }
    out.date = w.session.save ? w.session.save->header.stardate_x10 : 0U;
    return out;
}

// The page a window shows (Screen::shown_page), for its first pages: some have one for every star.
std::string page_words(const ui::Screen& top) {
    constexpr std::size_t kMostPages = 6;
    static std::map<std::string, std::set<std::int64_t>, std::less<>> seen;
    std::set<std::int64_t>& pages = seen[std::string{top.name()}];
    if (!pages.contains(top.shown_page()) && pages.size() >= kMostPages) {
        return " later page";
    }
    pages.insert(top.shown_page());
    return " page " + std::to_string(top.shown_page());
}

// The window on top as the walk tells one from another.
std::string sight(ui::ScreenStack& stack) {
    const ui::Screen& top = *stack.top();
    const ui::MarkFields fields = top.mark_fields();
    const bool races = top.name() == "race-select";  // the pictures of an own race stand in the same window
    return std::string{top.name()} + (top.takes_text() ? " text" : "") + (fields.anywhere ? " anywhere" : "") +
           (fields.places.empty() ? "" : " places") + (races ? std::to_string(fields.places.size()) : "") +
           page_words(top) + (stack.size() > 1 ? " over " + std::string{stack.under()->name()} : "");
}

// The keys a window without places, or beside its places, may take: what leads on is tried, the rest does nothing.
std::vector<Step> own_keys(std::string_view name) {
    static const std::map<std::string_view, std::string_view> kLetters{{"main-menu", "clnmhao"},
                                                                       {"galaxy-map", "cpflrisgdmjbvhtu"},
                                                                       {"game-menu", "slnqgupci"},
                                                                       {"colonies-list", "qm"},
                                                                       {"planets-list", "co"},
                                                                       {"fleets", "sarl"},
                                                                       {"leaders", "pdhs"},
                                                                       {"races", "ardi"},
                                                                       {"colony", "balq"},
                                                                       {"build", "erdbq"},
                                                                       {"ship-design", "bla"},
                                                                       {"tactical", "coasbrwdt"},
                                                                       {"options", "gupci"},
                                                                       {"rules", "ge"},
                                                                       {"notes", "en"},
                                                                       {"build-lists", "ne"},
                                                                       {"star-system-popup", "b"},
                                                                       {"fleet-panel", "aleo"},
                                                                       {"game-options", "gupci"},
                                                                       {"leader-offer", "hr"},
                                                                       {"info", ""},
                                                                       {"multiplayer-setup", "hs"}};
    std::vector<Step> out{{.key = Key::enter}, {.key = Key::space}, {.key = Key::escape}};
    if (const auto it = kLetters.find(name); it != kLetters.end()) {
        for (const char c : it->second) {
            out.push_back({.letter = c});
        }
    }
    if (name == "galaxy-map" || name == "colony" || name == "tactical") {
        out.push_back({.number = 1});
        out.push_back({.number = 5});
        out.push_back({.number = 9});
    }
    if (name == "galaxy-map") {
        out.push_back({.letter = 't', .shift = true});
        for (const std::int32_t y : {90, 160, 230, 300, 370}) {  // stars and fleets, wherever they are
            for (const std::int32_t x : {60, 130, 200, 270, 340, 410, 480}) {
                out.push_back({.click = render::Point{x, y}});
            }
        }
        for (const std::int32_t y : {60, 125, 195, 255, 320, 385}) {  // the boxes of the panel
            out.push_back({.click = render::Point{580, y}});
        }
    }
    return out;
}

// At most so many places of one window, spread over it: a list has the same in every line.
std::vector<std::size_t> some_places(std::size_t count) {
    constexpr std::size_t kMost = 12;
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < std::min(count, kMost); ++i) {
        out.push_back(count <= kMost ? i : i < kMost / 2 ? i : count - kMost + i);
    }
    return out;
}

bool may_step(const ui::Screen& top, const ui::MarkFields& fields) {
    if (fields.places.empty()) {
        return top.stepped_line().has_value();
    }
    const std::size_t at = std::min(top.marked().value_or(0), fields.places.size() - 1);
    return std::ranges::find(fields.steps, fields.places[at]) != fields.steps.end();
}

}  // namespace

TEST_CASE("press twice: a second quick Enter does nothing new in any window (needs MOO2_LBX_DIR)",
          "[app][mark][data][press-twice]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string battles = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    const std::string councils = content::environment_variable("OPENMOO2_COUNCIL_TURN_CASES");
    const std::string reports = content::environment_variable("OPENMOO2_TURN_WINDOW_CASES");
    if (dir.empty() || battles.empty() || councils.empty() || reports.empty()) {
        SKIP("MOO2_LBX_DIR, OPENMOO2_BATTLE_SAVE_CASES, _COUNCIL_TURN_CASES or _TURN_WINDOW_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    Files files{.data = dir,
                .rules = std::make_shared<const content::GameRules>(std::move(*loaded)),
                .battles = test::read_cases(content::from_utf8(battles)),
                .councils = test::read_cases(content::from_utf8(councils)),
                .reports = read_reports(content::from_utf8(reports)),
                .folder = test::unique_root("openmoo2-press-twice")};
    for (test::Case& c : files.councils) {  // its clicks come after TURN
        c.start = std::exchange(c.clicks, {});
    }
    fs::create_directories(files.folder);

    // Milliseconds after the first Enter; the rest time is a third of a second.
    constexpr std::array<int, 4> kLate{0, 150, 316, 500};
    std::deque<Way> open{
        {.start = Start::menu}, {.start = Start::map, .number = 1}, {.start = Start::windows, .number = 1}};
    for (std::size_t n = 0; n < files.battles.size(); ++n) {
        open.push_back({.start = Start::turn, .number = n});
    }
    open.push_back({.start = Start::council});
    for (std::size_t n = 0; n < files.reports.size(); ++n) {
        open.push_back({.start = Start::report, .number = n});
    }
    std::set<std::string> known;
    std::set<std::string> queued;
    std::map<std::string, int> played;
    int moving = 0;
    std::set<std::string> reached;
    std::set<std::string> stepping;
    int presses = 0;
    int slow_counted = 0;
    const auto begun = std::chrono::steady_clock::now();
    while (!open.empty()) {
        const Way way = open.front();
        open.pop_front();
        World first(files, way);
        if (first.stack.finished()) {
            continue;
        }
        const std::string here = sight(first.stack);
        if (!known.insert(here).second) {
            continue;
        }
        std::string path;
        for (const Step& s : way.steps) {
            path += " " + s.words();
        }
        INFO("window '" << here << "', start " << static_cast<int>(way.start) << " case " << way.number << ", keys"
                        << path);
        const std::string name{first.stack.top()->name()};
        reached.insert(name);
        std::vector<Step> steps = own_keys(name);
        if (const std::size_t count = first.stack.top()->mark_fields().places.size();
            count > 0 && !first.stack.top()->takes_text()) {
            std::erase_if(steps, [](const Step& s) {
                return !s.click && s.letter == 0 && s.number == 0 && s.key != Key::escape;
            });
            for (const std::size_t place : some_places(count)) {
                steps.push_back({.place = place});
            }
        }
        for (const Step& step : steps) {
            Way next = way;
            next.steps.push_back(step);
            const bool enters =
                step.place || (!step.click && step.letter == 0 && step.number == 0 && step.key != Key::escape);
            bool steps_on = false;
            bool typed = false;
            std::string at_once;
            std::string there;
            // The moment played from the start: the first press and, so many milliseconds later, an Enter.
            const auto play = [&](std::optional<int> late, Key again = Key::enter, bool shift = false) {
                World w(files, way);
                w.ready(step);
                const ui::Screen& top = *w.stack.top();
                const bool same_key = step.place || step.key == again;  // on a line only the same key steps on
                steps_on = enters && same_key && may_step(top, top.mark_fields());
                typed = step.key == Key::space && top.takes_text();
                const std::string before = sight(w.stack);
                if (step.click) {
                    w.click(*step.click);
                } else {
                    w.press(step.key, step.letter, step.number, step.shift);
                }
                at_once = w.stack.finished() ? std::string{} : std::string{w.stack.top()->name()};
                // Only while the same window is there: Enter that accepts the settings steps nowhere.
                steps_on = steps_on && !w.stack.finished() && sight(w.stack) == before &&
                           may_step(*w.stack.top(), w.stack.top()->mark_fields());
                const int pause = late ? ticks_of(*late) : 0;
                w.run(pause);
                if (late && !w.stack.finished()) {
                    // A blank is written into a name, with places Shift + Enter explains, and in a note it is a new
                    // line.
                    const ui::Screen& now = *w.stack.top();
                    const Key key = again == Key::space && now.takes_text() ? Key::enter : again;
                    w.press(key, 0, 0,
                            shift && !now.takes_lines() && (now.takes_text() || now.mark_fields().places.empty()));
                }
                w.run(ticks_of(500) - pause + kSettle);
                there = w.stack.finished() ? std::string{} : sight(w.stack);
                return what_is_left(w);
            };
            const Left one = play(std::nullopt);
            if (!there.empty() && way.steps.size() < 7 && queued.insert(there).second) {
                open.push_back(next);
            }
            if (steps_on) {
                stepping.insert(name);
                continue;
            }
            // A blank in a name is no press, a key that opens nothing has announced nothing, and a list leads to the
            // same window from every line.
            if (typed || (!enters && at_once == name) || ++played[here + " > " + there] > (enters ? 3 : 1)) {
                continue;
            }
            // After a click or a letter the second press may show the mark, and the window lights what it stands on: as
            // Tab does.
            const Left marked = !enters && there.find(" places") != std::string::npos ? play(150, Key::tab) : one;
            for (const int late : kLate) {
                const Left two = play(late, late == 150 ? Key::space : Key::enter, late == 316);
                if (steps_on) {  // the same key on a line of the settings
                    stepping.insert(name);
                    continue;
                }
                if (late > 334) {  // now it is a press of its own again
                    slow_counted += two == one ? 0 : 1;
                    continue;
                }
                ++presses;
                INFO("after " << step.words() << " a second press " << late << " ms later");
                CHECK(two.windows == one.windows);
                CHECK(two.orders == one.orders);
                CHECK(two.date == one.date);
                if (two.picture != one.picture && two.picture != marked.picture) {
                    // Some pictures are never the same twice (a battle under a box): then one press differs, too.
                    const bool moves = play(std::nullopt).picture != one.picture ||
                                       play(std::nullopt).picture != one.picture ||
                                       play(std::nullopt).picture != one.picture;
                    moving += moves ? 1 : 0;
                    CHECK(moves);
                }
            }
        }
    }
    std::string list;
    for (const std::string& name : reached) {
        list += " " + name;
    }
    std::string quick;
    for (const std::string& name : stepping) {
        quick += " " + name;
    }
    const auto seconds =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - begun).count();
    std::printf(
        "press twice: %zu windows reached:%s\n%d second presses (%d over a picture that moves), %d slow ones that "
        "counted; stepping:%s\n%lld s\n",
        reached.size(), list.c_str(), presses, moving, slow_counted, quick.c_str(), static_cast<long long>(seconds));
    // A window that is lost is named. Not reached, so held by field_mark_test.cpp alone: import, films, ground battle,
    // landing, invaders' room, score, beaten colony, scrap reports, box that sends colonists, garrison, help boxes,
    // boxes with a heading, designs to refit, targets of a build list, technology tree, pages of the battle panel and
    // of the keys, changed rules, distance and zoom of the map, answer of another human, set-up for several, running
    // turns; and what lies outside of the stack: the box of a guide, the offer of the tutorial, the player's own keys.
    for (const char* name : {"arrival-report",
                             "audience",
                             "banner-select",
                             "battle-attacked",
                             "battle-target",
                             "bombing-report",
                             "build",
                             "build-list-edit",
                             "build-lists",
                             "campaign-list",
                             "colonies-list",
                             "colony",
                             "combat-report",
                             "confirm-box",
                             "council",
                             "custom-race",
                             "encyclopedia",
                             "find",
                             "fleet-panel",
                             "fleets",
                             "galaxy-map",
                             "galaxy-settings",
                             "game-menu",
                             "hall-of-fame",
                             "hand-over",
                             "home-star-prompt",
                             "info",
                             "key-help",
                             "leader-notice",
                             "leader-offer",
                             "leaders",
                             "load-list",
                             "main-menu",
                             "message-log",
                             "monster-demand",
                             "multiplayer-setup",
                             "new-game-options",
                             "news",
                             "next-player",
                             "note-edit",
                             "notes",
                             "notice-box",
                             "options",
                             "picks-again",
                             "planet-choice",
                             "planets-list",
                             "race-select",
                             "races",
                             "refit-ships",
                             "replay",
                             "report",
                             "research-advisor",
                             "research-box",
                             "ruler-name",
                             "rules",
                             "save-list",
                             "science",
                             "settings",
                             "ship-design",
                             "ship-window",
                             "star-system-popup",
                             "summary-box",
                             "tactical",
                             "tax-box",
                             "turn-summary",
                             "warning-box"}) {
        INFO(name);
        CHECK(reached.contains(name));
    }
    CHECK(slow_counted > 0);
}

namespace {

// A window with a list: how it is reached, which keys show the light, what is open ground.
struct Listed {
    std::string_view name;     // of the window
    Start start = Start::map;  // where the way begins
    // The letters that lead there; `=` is Enter, `<` Escape, `>` an arrow down, `(` one to the left, `_` Space, `|`
    // Tab, `^` Shift + Tab, `#` the last race.
    std::string_view way{};
    std::vector<Key> keys{Key::down, Key::down};
    bool after_turn = false;   // it has lines only when a turn was played; the way begins behind it
    bool deep = false;         // behind a line of that window, looked for from the first one on
    bool open_ground = false;  // a list without rails round it: what lies beside it looks as its ground does
    bool book = true;          // false = the encyclopedia is switched off
};

std::vector<Step> steps_of(std::string_view way) {
    std::vector<Step> out;
    for (const char c : way) {
        Step step;
        if (c == '<') {
            step.key = Key::escape;
        } else if (c == '>') {
            step.key = Key::down;
        } else if (c == '(') {
            step.key = Key::left;
        } else if (c == '_') {
            step.key = Key::space;
        } else if (c == '|') {
            step.key = Key::tab;
        } else if (c == '^') {
            step.key = Key::tab;
            step.shift = true;
        } else if (c == '#') {
            step.place = ui::kRaceButtons - 1;  // CUSTOM
        } else if (c != '=') {
            step.letter = c;
        }
        out.push_back(step);
    }
    return out;
}

// Every window of the Remake with a list that keys go through.
std::vector<Listed> windows_with_lists() {
    return {
        {.name = "save-list", .way = "<s"},
        {.name = "load-list", .way = "<l"},
        {.name = "load-list", .way = "<l="},
        {.name = "load-list", .way = "<lf"},
        {.name = "load-list", .start = Start::menu, .way = "l"},
        {.name = "colonies-list", .way = "c"},
        {.name = "build", .way = "c=((=", .open_ground = true},
        {.name = "planets-list", .way = "p"},
        {.name = "research-box", .way = "s"},
        {.name = "leaders", .way = "l"},
        {.name = "races", .way = "ra"},
        {.name = "message-log", .way = "m", .after_turn = true},
        {.name = "turn-summary", .after_turn = true, .open_ground = true},  // the light ends beside the arrow
        {.name = "find", .way = "j"},
        {.name = "encyclopedia", .way = "h"},
        {.name = "encyclopedia", .way = "h", .keys = {Key::tab, Key::tab, Key::down}, .open_ground = true},
        {.name = "tech-tree", .way = "h^=", .open_ground = true},
        {.name = "ship-design", .way = "d", .open_ground = true},
        {.name = "ship-design", .way = "d==", .open_ground = true},
        // The reference is in its menu while there is no encyclopedia (#2415).
        {.name = "info", .way = "i", .open_ground = true, .book = false},
        {.name = "report", .way = "rr==", .open_ground = true},
        {.name = "build-list-edit", .way = "cqn", .keys = {Key::tab}},
        {.name = "build-list-edit", .way = "cqn", .keys = {Key::tab, Key::down, Key::down}},
        {.name = "build-list-edit",
         .way = "cqn",
         .keys = {Key::tab, Key::space, Key::down, Key::space, Key::tab, Key::down}},
        {.name = "build-lists", .way = "cqn=", .keys = {Key::down}},
        {.name = "campaign-list", .start = Start::menu, .way = "a"},
        {.name = "mods", .start = Start::menu, .way = "d"},
        {.name = "settings", .start = Start::menu, .way = "og"},
        {.name = "settings", .start = Start::menu, .way = "ou"},
        {.name = "settings", .start = Start::menu, .way = "op"},
        {.name = "settings", .start = Start::menu, .way = "oc"},
        {.name = "settings", .start = Start::menu, .way = "oi"},
        {.name = "settings", .start = Start::menu, .way = "oa"},
        {.name = "rules", .start = Start::menu, .way = "n==", .open_ground = true},
        {.name = "galaxy-settings", .start = Start::menu, .way = "n==g", .open_ground = true},
        {.name = "notes", .way = "bn=x=b"},
        {.name = "build-targets", .way = "cqn|_=="},
        {.name = "key-page", .start = Start::menu, .way = "oc>_"},
        {.name = "battle-panel-page", .start = Start::menu, .way = "oi", .deep = true},
        {.name = "next-player"},
        {.name = "custom-race", .start = Start::menu, .way = "n===#=", .open_ground = true},
        {.name = "refit-designs", .way = "c=((=r=", .open_ground = true},
        {.name = "picks-again", .start = Start::report, .keys = {Key::escape, Key::down}, .open_ground = true},
    };
}

// The program's picture with the mark or without it.
render::Framebuffer8 picture_of(World& w, bool marked, formats::Vga6Palette* colours = nullptr) {
    w.stack.allow_mark(marked);
    ui::Surface surface;
    surface.set_size(w.stack.picture_size());
    w.stack.draw(surface);
    w.stack.allow_mark(true);
    if (colours != nullptr) {
        *colours = surface.palette();
    }
    return surface.pixels();
}

// Ends the turn and leaves its windows with Escape, until the wanted one is there or can be opened on the map.
void play_turn(World& w, const Listed& listed) {
    if (w.stack.finished() || w.stack.top()->name() != "galaxy-map") {
        return;
    }
    w.press(Key::character, 't');
    bool came = false;  // a window of the turn; until then the map is still the one from before
    for (int n = 0; n < 40 && !w.stack.finished() && w.stack.top()->name() != listed.name; ++n) {
        w.run(kSettle);
        if (w.stack.top()->name() != "galaxy-map") {
            came = true;
            if (w.stack.top()->name() != listed.name) {
                w.press(Key::escape);
            }
        } else if (came || n > 8) {
            for (const Step& step : steps_of(listed.way)) {
                w.give(step);
            }
            return;
        }
    }
}

// The letters of a line stand in the middle of its light (#2432): most are as high as a capital, and the tails of some
// reach a little lower. A line with room for a second row of words is left out.
void check_letters(const render::Framebuffer8& plain, const formats::Vga6Palette& colours, const render::Rect& row) {
    constexpr std::int32_t kOneRow = 26, kOff = 2;
    if (row.h > kOneRow) {
        return;
    }
    const auto brightness = [&](std::int32_t x, std::int32_t y) {
        const formats::Vga6& c = colours.at(plain.at({x, y}));
        return int{c.r} + int{c.g} + int{c.b};
    };
    std::vector<int> all;
    for (std::int32_t y = row.y; y < row.y + row.h; ++y) {
        for (std::int32_t x = row.x; x < row.x + row.w; ++x) {
            all.push_back(brightness(x, y));
        }
    }
    std::ranges::sort(all);
    const int ground = all[all.size() / 2];
    const int most = all[all.size() - 1 - all.size() / 200];
    constexpr int kSeen = 15;
    if (most - ground < kSeen) {
        return;  // an empty line
    }
    std::int32_t first = -1;
    std::int32_t last = -1;
    for (std::int32_t y = row.y; y < row.y + row.h; ++y) {
        int strong = 0;
        for (std::int32_t x = row.x; x < row.x + row.w; ++x) {
            strong += (brightness(x, y) - ground) * 5 > (most - ground) * 3 ? 1 : 0;
        }
        if (strong >= 3) {
            first = first < 0 ? y - row.y : first;
            last = y - row.y;
        }
    }
    const std::int32_t below = row.h - 1 - last;
    INFO("letters: " << first << " rows of light above them, " << below << " below");
    CHECK(below - first <= kOff);
    CHECK(first - below <= kOff + 1);
}

// The line the mark stands on now: lit from edge to edge and nothing beside it. A place with a part of its own lights
// that part alone (a leader's skill on his panel, #1872).
void check_line(World& w, bool open_ground) {
    const ui::MarkFields fields = w.stack.top()->mark_fields();
    const auto place = fields.places.empty() ? fields.chosen : w.stack.marked_place();
    REQUIRE(place.has_value());
    const auto own = std::ranges::find_if(fields.parts, [&](const ui::LitPart& part) {
        return !part.keeps && part.place < fields.places.size() && fields.places[part.place] == *place;
    });
    open_ground = open_ground || own != fields.parts.end();
    const render::Rect row = w.stack.top()->in_picture(own != fields.parts.end() ? own->area : fields.row_of(*place));
    INFO("line " << row.x << "," << row.y << " " << row.w << " x " << row.h);
    for (std::size_t i = 0; i < fields.lit_rows.size(); ++i) {
        for (std::size_t k = 0; k < i; ++k) {
            CHECK(render::intersect(fields.lit_rows[i], fields.lit_rows[k]).empty());
        }
    }
    const render::Framebuffer8 plain = picture_of(w, false);
    formats::Vga6Palette colours{};
    const render::Framebuffer8 lit = picture_of(w, true, &colours);
    // The ground of the lit line: its most frequent colour. What stays as it was and is brighter than that is a letter
    // or a picture, however much of the line a long name takes (German research names, #1925).
    const auto brightness = [&colours](std::uint8_t index) {
        const formats::Vga6& c = colours.at(index);
        return int{c.r} + int{c.g} + int{c.b};
    };
    std::array<std::int32_t, 256> used{};
    for (std::int32_t y = row.y; y < row.y + row.h; ++y) {
        for (std::int32_t x = row.x; x < row.x + row.w; ++x) {
            ++used.at(lit.at({x, y}));
        }
    }
    const int ground = brightness(static_cast<std::uint8_t>(std::ranges::max_element(used) - used.begin()));
    std::int32_t dark = 0;
    std::int32_t beside = 0;
    for (std::int32_t y = 0; y < plain.height(); ++y) {
        for (std::int32_t x = 0; x < plain.width(); ++x) {
            const bool changed = plain.at({x, y}) != lit.at({x, y});
            dark += row.contains({x, y}) && !changed && brightness(plain.at({x, y})) <= ground ? 1 : 0;
            beside += changed && !row.contains({x, y}) ? 1 : 0;
        }
    }
    CHECK(beside == 0);
    CHECK(dark * 4 <= row.w * row.h);  // beside bright letters and pictures little stays as it was
    if (own == fields.parts.end()) {
        check_letters(plain, colours, row);
    }
    if (open_ground) {
        return;
    }
    // The ground of the list does not go on at either side: no dark rest between the light and the rail.
    const auto goes_on = [&](std::int32_t inside, std::int32_t outside) {
        std::int32_t same = 0;
        for (std::int32_t y = row.y; y < row.y + row.h; ++y) {
            same += plain.at({inside, y}) == plain.at({outside, y}) ? 1 : 0;
        }
        return same * 2 > row.h;
    };
    CHECK_FALSE(goes_on(row.x, row.x - 1));
    CHECK_FALSE(goes_on(row.x + row.w - 1, row.x + row.w));
}

}  // namespace

TEST_CASE("mark light: in every window with a list the whole line lights up, and nothing else (needs MOO2_LBX_DIR)",
          "[app][mark][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string battles = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    const std::string reports = content::environment_variable("OPENMOO2_TURN_WINDOW_CASES");
    if (dir.empty() || battles.empty() || reports.empty()) {
        SKIP("MOO2_LBX_DIR, OPENMOO2_BATTLE_SAVE_CASES or OPENMOO2_TURN_WINDOW_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    Files files{.data = dir,
                .rules = std::make_shared<const content::GameRules>(std::move(*loaded)),
                .battles = test::read_cases(content::from_utf8(battles)),
                .councils = {},
                .reports = {},
                .folder = test::unique_root("openmoo2-mark-light"),
                .filled_lists = true};
    fs::create_directories(files.folder);
    // The saves with every kind of window after the battles': a list needs a game that has something in it.
    std::vector<test::Case> more = read_reports(content::from_utf8(reports));
    files.reports = more;
    files.battles.insert(files.battles.end(), more.begin(), more.end());
    // Beside that list: a game with hungry colonies, whose summary has more than one page.
    files.battles.push_back(
        {.save = content::from_utf8(reports).parent_path() / "scr" / "en-summary-list.GAM", .start = {}, .clicks = {}});
    // A game with ships that can be refitted.
    files.battles.push_back(
        {.save = content::from_utf8(reports).parent_path().parent_path() / "ui-build" / "files" / "e6b0c267-tac.GAM",
         .start = {},
         .clicks = {}});
    constexpr std::size_t kMostLines = 80;  // of a page of the settings
    // Once at the original's size, once in a wide and higher window, where the lists are longer and broader.
    for (const render::Size canvas : {render::Size{}, render::Size{1280, 720}}) {
        for (const Listed& listed : windows_with_lists()) {
            if (canvas.w > 0 && listed.start == Start::report) {
                continue;  // its clicks are places of the original's size
            }
            INFO("window " << listed.name << ", way '" << listed.way << "', canvas " << canvas.w);
            bool found = false;
            const std::size_t tries = listed.deep                     ? kMostLines
                                      : listed.start == Start::menu   ? 1
                                      : listed.start == Start::report ? files.reports.size()
                                                                      : files.battles.size();
            for (std::size_t n = 0; n < tries && !found; ++n) {
                std::string way{listed.after_turn ? std::string_view{} : listed.way};
                way += listed.deep ? std::string(n + 1, '>') + "_" : std::string{};
                World w(files, Way{.start = listed.start,
                                   .number = listed.deep ? 0 : n,
                                   .steps = steps_of(way),
                                   .canvas = canvas,
                                   .book = listed.book});
                if (listed.after_turn) {
                    play_turn(w, listed);
                }
                if (w.stack.finished() || w.stack.top()->name() != listed.name) {
                    continue;
                }
                for (const Key key : listed.keys) {
                    w.press(key);
                    w.run(ui::kMarkRestTicks);
                }
                ui::MarkFields fields = w.stack.top()->mark_fields();
                if (fields.places.empty()) {
                    if (fields.chosen) {
                        found = true;
                        check_line(w, listed.open_ground);
                    }
                    continue;
                }
                // Each place of the first two lines: a name, a building, a button.
                for (std::size_t i = 0; i < fields.places.size(); ++i) {
                    const render::Rect row = fields.row_of(fields.places[i]);
                    const auto at = std::ranges::find(fields.lit_rows, row);
                    if (at != fields.lit_rows.end() && at - fields.lit_rows.begin() < 2) {
                        found = true;
                        w.go_to(i);
                        check_line(w, listed.open_ground);
                    }
                }
            }
            CHECK(found);
        }
    }
}

namespace {

// Shift + Enter on some places of the open window, or on its lit line: it may open an explanation and nothing else.
// Says on how many.
int check_explains(World& w) {
    const auto lines = [&w] { return w.session.journal.size(); };
    const std::vector<std::string_view> before = w.stack.names();
    const std::string here = sight(w.stack);
    const std::size_t orders = lines();
    if (w.stack.top()->takes_lines()) {
        return 0;
    }
    int asked = 0;
    const std::size_t count = w.stack.top()->mark_fields().places.size();
    for (const std::size_t place : some_places(std::max<std::size_t>(count, 1))) {
        if (count > 0) {
            w.go_to(place);
        } else {
            w.press(Key::down);
            if (w.stack.names() != before || (w.stack.top()->takes_text() && !w.stack.top()->mark_fields().chosen)) {
                return asked;  // the key was the window's, or Enter keeps what is typed
            }
        }
        const bool line = w.stack.top()->mark_fields().chosen.has_value();
        w.run(kSettle);
        const render::Framebuffer8 plain = picture_of(w, false);
        INFO("place " << place << " of " << count);
        w.press(Key::enter, 0, 0, true);
        w.run(1);
        ++asked;
        REQUIRE_FALSE(w.stack.finished());
        const std::vector<std::string_view> after = w.stack.names();
        REQUIRE(after.size() >= before.size());
        REQUIRE(std::equal(before.begin(), before.end(), after.begin()));
        CHECK(lines() == orders);
        for (int n = 0; n < 5 && w.stack.size() > before.size(); ++n) {
            w.run(kSettle);
            w.press(Key::escape);
        }
        REQUIRE(w.stack.names() == before);
        if (sight(w.stack) != here) {
            return asked;  // it explains inside the window
        }
        if (count == 0 && line) {
            CHECK(picture_of(w, false).pixels().size() == plain.pixels().size());
            CHECK(std::ranges::equal(picture_of(w, false).pixels(), plain.pixels()));  // no value has changed
        }
    }
    return asked;
}

}  // namespace

TEST_CASE("press twice: Shift + Enter explains and never closes or does anything (needs MOO2_LBX_DIR)",
          "[app][mark][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string battles = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    const std::string reports = content::environment_variable("OPENMOO2_TURN_WINDOW_CASES");
    if (dir.empty() || battles.empty() || reports.empty()) {
        SKIP("MOO2_LBX_DIR, OPENMOO2_BATTLE_SAVE_CASES or OPENMOO2_TURN_WINDOW_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    Files files{.data = dir,
                .rules = std::make_shared<const content::GameRules>(std::move(*loaded)),
                .battles = test::read_cases(content::from_utf8(battles)),
                .councils = {},
                .reports = read_reports(content::from_utf8(reports)),
                .folder = test::unique_root("openmoo2-explains"),
                .filled_lists = true};
    fs::create_directories(files.folder);
    files.battles.insert(files.battles.end(), files.reports.begin(), files.reports.end());
    // A game with ships that can be refitted.
    files.battles.push_back(
        {.save = content::from_utf8(reports).parent_path().parent_path() / "ui-build" / "files" / "e6b0c267-tac.GAM",
         .start = {},
         .clicks = {}});
    std::vector<Listed> windows = windows_with_lists();
    for (const Listed& more :
         std::initializer_list<Listed>{{.name = "refit-ships", .way = "c=((=r"},
                                       {.name = "galaxy-map"},
                                       {.name = "fleets", .way = "f"},
                                       {.name = "colony", .way = "c=="},
                                       {.name = "races", .way = "r"},
                                       {.name = "info", .way = "i"},
                                       {.name = "new-game-options", .start = Start::menu, .way = "n"},
                                       {.name = "race-select", .start = Start::menu, .way = "n="},
                                       {.name = "main-menu", .start = Start::menu},
                                       {.name = "game-menu", .way = "<"},
                                       {.name = "options", .start = Start::menu, .way = "o"},
                                       {.name = "rules", .start = Start::menu, .way = "n==("}}) {
        windows.push_back(more);
    }
    std::set<std::string> asked;
    for (const Listed& listed : windows) {
        if (listed.after_turn || listed.deep) {
            continue;  // both lists have the guard of their own
        }
        const std::size_t tries = listed.start == Start::menu     ? 1
                                  : listed.start == Start::report ? files.reports.size()
                                                                  : files.battles.size();
        for (std::size_t n = 0; n < tries; ++n) {
            INFO("window " << listed.name << ", way '" << listed.way << "', save " << n);
            World w(files, Way{.start = listed.start, .number = n, .steps = steps_of(listed.way)});
            if (w.stack.finished() || w.stack.top()->name() != listed.name) {
                continue;
            }
            if (check_explains(w) > 0) {
                asked.insert(std::string{listed.name});
                break;
            }
        }
    }
    for (const char* name :
         {"tech-tree", "refit-ships", "refit-designs", "ship-design", "info", "report", "build", "settings", "rules",
          "encyclopedia", "find", "leaders", "fleets", "colony", "galaxy-map", "game-menu", "options"}) {
        INFO(name);
        CHECK(asked.contains(name));
    }
}

TEST_CASE("press twice: F3 with spies in hand opens the planets at once, and - slows a replay (needs MOO2_LBX_DIR)",
          "[app][mark][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string reports = content::environment_variable("OPENMOO2_TURN_WINDOW_CASES");
    if (dir.empty() || reports.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TURN_WINDOW_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const Files files{.data = dir,
                      .rules = std::make_shared<const content::GameRules>(std::move(*loaded)),
                      .battles = read_reports(content::from_utf8(reports)),
                      .councils = {},
                      .reports = {},
                      .folder = test::unique_root("openmoo2-spies-f3")};
    fs::create_directories(files.folder);
    std::string met;  // what the keys opened in the saves that did not fit: some begin with a window of a turn
    bool carried = false;
    bool replayed = false;
    for (std::size_t n = 0; n < files.battles.size() && !carried; ++n) {
        World w(files, Way{.start = Start::map, .number = n});
        if (w.stack.finished() || w.stack.top()->name() != "galaxy-map") {
            met += w.stack.finished() ? " end" : " " + std::string{w.stack.top()->name()};
            continue;
        }
        auto next = *w.session.save;  // three spies at home
        auto state = save::to_turn_state(next, "spies");
        REQUIRE(state);
        state->players.w8(w.session.viewer, static_cast<int>(save::kPlayerSpiesOffset) + w.session.viewer, 3);
        REQUIRE_FALSE(save::apply_turn_state(next, *state));
        w.session.save = std::make_shared<const save::SaveFile>(std::move(next));
        w.press(Key::character, 'r');
        w.run(kSettle);
        const auto* races = dynamic_cast<const ui::RacesScreen*>(w.stack.top());
        if (races == nullptr) {
            met += " R:" + std::string{w.stack.top()->name()};
            continue;
        }
        carried = true;
        REQUIRE(races->view().spies_home == 3);
        const render::Rect home = ui::races_spy_row(ui::kHomeRow, races->state().places);
        w.click({home.x + 2, home.y + home.h / 2});
        REQUIRE(races->carrying());
        w.press(Key::function, 0, 3);
        CHECK(w.stack.top()->name() == "planets-list");
        CHECK(w.stack.size() == 2);
    }
    for (std::size_t n = 0; n < files.battles.size() && !replayed; ++n) {
        World w(files, Way{.start = Start::map, .number = n, .steps = steps_of("v")});
        const auto* replay = w.stack.finished() ? nullptr : dynamic_cast<const app::ReplayScreen*>(w.stack.top());
        if (replay == nullptr) {
            met += w.stack.finished() ? " end" : " V:" + std::string{w.stack.top()->name()};
            continue;
        }
        replayed = true;
        w.press(Key::character, '+');
        w.press(Key::character, '+');
        REQUIRE(replay->speed() == 2);
        for (const int speed : {1, 0, 0}) {
            w.press(Key::character, '-');
            CHECK(replay->speed() == speed);
        }
    }
    INFO("others:" << met);
    CHECK(carried);
    CHECK(replayed);
}

TEST_CASE("press twice: F3 with colonists in hand puts them back and opens the planets at once (needs MOO2_LBX_DIR)",
          "[app][mark][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string battles = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    const std::string reports = content::environment_variable("OPENMOO2_TURN_WINDOW_CASES");
    if (dir.empty() || battles.empty() || reports.empty()) {
        SKIP("MOO2_LBX_DIR, OPENMOO2_BATTLE_SAVE_CASES or OPENMOO2_TURN_WINDOW_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const Files files{.data = dir,
                      .rules = std::make_shared<const content::GameRules>(std::move(*loaded)),
                      .battles = read_reports(content::from_utf8(reports)),
                      .councils = {},
                      .reports = {},
                      .folder = test::unique_root("openmoo2-carried-f3")};
    fs::create_directories(files.folder);
    for (const std::string_view way : {"c", "c=="}) {  // the list, a colony
        INFO("way " << way);
        const std::string_view window = way == "c" ? "colonies-list" : "colony";
        bool found = false;
        for (std::size_t n = 0; n < files.battles.size() && !found; ++n) {
            World w(files, Way{.start = Start::map, .number = n, .steps = steps_of(way)});
            if (w.stack.finished() || w.stack.top()->name() != window) {
                continue;
            }
            const auto carries = [&w] {
                const auto* colony = dynamic_cast<const ui::ColonyScreen*>(w.stack.top());
                const auto* list = dynamic_cast<const ui::ColoniesListScreen*>(w.stack.top());
                return (colony != nullptr && colony->carrying()) || (list != nullptr && list->state().carried);
            };
            const std::size_t places = w.stack.top()->mark_fields().places.size();
            for (std::size_t i = 0; i < std::min<std::size_t>(places, 30) && !carries(); ++i) {
                const render::Rect r = w.stack.top()->mark_fields().places[i];
                if (window == "colony" ? r.w > 30 || r.x < 300 || r.y > 130 : r.w > 40) {
                    continue;  // no colonist
                }
                w.give({.place = i});
                w.run(ui::kMarkRestTicks);
                if (w.stack.top()->name() != window) {
                    break;
                }
            }
            if (!carries()) {
                continue;
            }
            found = true;
            w.press(Key::function, 0, 3);
            CHECK(w.stack.top()->name() == "planets-list");
            CHECK(w.stack.size() == 2);
        }
        CHECK(found);
    }
}

namespace {

// The smallest rectangle round the dots that were given.
struct Bounds {
    std::int32_t x1 = 1'000'000, y1 = 1'000'000, x2 = -1, y2 = -1;
    void add(render::Point p) {
        x1 = std::min(x1, p.x);
        y1 = std::min(y1, p.y);
        x2 = std::max(x2, p.x);
        y2 = std::max(y2, p.y);
    }
    void add(const render::Rect& r) {
        add(render::Point{r.x, r.y});
        add(render::Point{r.x + r.w - 1, r.y + r.h - 1});
    }
    [[nodiscard]] render::Rect rect() const {
        return x2 < 0 ? render::Rect{} : render::Rect{x1, y1, x2 - x1 + 1, y2 - y1 + 1};
    }
};

// The part of the picture the light of place `i` covers, in the window's own dots.
render::Rect lit_area(const ui::MarkFields& fields, std::size_t i) {
    Bounds out;
    for (const ui::LitPart& part : fields.parts) {
        if (part.place == i) {
            out.add(part.area);
        }
    }
    return out.x2 < 0 ? fields.row_of(fields.places[i]) : out.rect();
}

std::string words(const render::Rect& r) {
    return std::to_string(r.x) + "," + std::to_string(r.y) + "," + std::to_string(r.w) + "," + std::to_string(r.h);
}

// What changes in the picture when the button at `at` is held down: the button as it is painted. Rows and columns in
// which only single dots change (a gleam on a neighbour) do not count.
render::Rect painted_button(const ui::Screen& top, const render::Framebuffer8& plain, render::Point at) {
    for (const ui::HeldButton& b : top.held_buttons()) {
        if (!b.field.contains(at)) {
            continue;
        }
        if (b.picture == nullptr || b.on_boxes || top.on_boxes()) {
            return {};
        }
        render::Framebuffer8 down = plain;
        render::draw_sprite(down, *b.picture, top.in_picture(b.at), nullptr);
        std::vector<std::int32_t> columns(static_cast<std::size_t>(plain.width()));
        std::vector<std::int32_t> rows(static_cast<std::size_t>(plain.height()));
        for (std::int32_t y = 0; y < plain.height(); ++y) {
            for (std::int32_t x = 0; x < plain.width(); ++x) {
                if (down.at({x, y}) != plain.at({x, y})) {
                    ++columns[static_cast<std::size_t>(x)];
                    ++rows[static_cast<std::size_t>(y)];
                }
            }
        }
        // The stretch round the button in which at least a quarter as much changes as in its fullest row or column.
        const auto stretch = [](const std::vector<std::int32_t>& counts) {
            const std::int32_t least = std::max(*std::ranges::max_element(counts) / 4, 1);
            std::int32_t from = -1;
            std::int32_t to = -1;
            for (std::size_t i = 0; i < counts.size(); ++i) {
                if (counts[i] >= least) {
                    from = from < 0 ? static_cast<std::int32_t>(i) : from;
                    to = static_cast<std::int32_t>(i);
                }
            }
            return std::pair{from, to - from + 1};
        };
        const auto [x, w] = stretch(columns);
        const auto [y, h] = stretch(rows);
        return x < 0 ? render::Rect{} : render::Rect{x, y, w, h};
    }
    return {};
}

// The light of a button of the map's bar ends where the painted button does (#2513): below the rail, whose dots are
// darker than the rim, and at both ends before the dark dots of the joint. In the rows of the round corners it ends at
// the curve round the dark slot: at most one more dot is between them (#2594).
void check_outline(const render::Framebuffer8& plain, const formats::Vga6Palette& colours,
                   const ui::MapLayout::BarShape& part) {
    const auto light = [&](std::int32_t x, std::int32_t y) { return int{colours.at(plain.at({x, y})).g}; };
    const render::Rect& a = part.area;
    int rim = 0;
    int rail = 0;
    for (std::int32_t y = 0; y < a.h; ++y) {
        const auto inside = [&](std::int32_t x) {
            return part.plate->bytes.at(static_cast<std::size_t>(y * a.w + x)) != 0;
        };
        std::int32_t first = 0;
        std::int32_t last = a.w - 1;
        while (first < last && !inside(first)) {
            ++first;
        }
        while (last > first && !inside(last)) {
            --last;
        }
        for (std::int32_t x = first; y == 0 && x <= last; ++x) {
            rim += light(a.x + x, a.y);
            rail += light(a.x + x, a.y - 1);
        }
        for (const auto& [end, way] : {std::pair{first, -1}, std::pair{last, 1}}) {
            const std::int32_t x = a.x + end;
            constexpr std::int32_t kCurve = 2, kCornerRows = 6, kSideRows = 12;  // between both the bevel ends
            if (y >= kCornerRows && y < kSideRows) {
                continue;
            }
            if (y < kCornerRows) {
                constexpr int kSlot = 17;
                const int slot = std::min(light(x - way, a.y + y), light(x - 2 * way, a.y + y));
                INFO("corner, row " << a.y + y << ", column " << x << ", slot " << slot);
                CHECK((y < kCurve || slot <= kSlot));
                continue;
            }
            const int joint =
                std::min({light(x + way, a.y + y), light(x + 2 * way, a.y + y), light(x + 3 * way, a.y + y)});
            INFO("row " << a.y + y << ", column " << x << ", joint " << joint);
            CHECK(light(x, a.y + y) >= joint);
        }
    }
    CAPTURE(a.x, rim, rail);
    CHECK(rim * 100 > rail * 105);
}

// RETURN of the information screen under the light (#2517): its plate alone gets brighter, all of it stays grey, and
// the word stays dark on it.
void check_return(const render::Framebuffer8& plain, const formats::Vga6Palette& colours,
                  const ui::MarkFields& fields) {
    // From the right end of the field: beside CODEX the field begins further right (#2480).
    constexpr std::int32_t kPlateBeforeEnd = 80, kPlateBelowTop = 5;
    const render::Rect& field = fields.places.back();
    const render::Rect plate{field.x + field.w - kPlateBeforeEnd, field.y + kPlateBelowTop, 65, 20};
    ui::Surface surface;
    surface.set_size({plain.width(), plain.height()});
    surface.set_palette(colours);
    for (std::int32_t y = 0; y < plain.height(); ++y) {
        for (std::int32_t x = 0; x < plain.width(); ++x) {
            surface.pixels().put({x, y}, plain.at({x, y}));
        }
    }
    ui::draw_field_mark(surface, fields, field);
    const auto spread = [](const formats::Vga6& c) {
        return std::max({int{c.r}, int{c.g}, int{c.b}}) - std::min({int{c.r}, int{c.g}, int{c.b}});
    };
    constexpr int kInk = 4, kStillDark = 20, kPlate = 35, kLit = 50, kGrey = 6;
    int beside = 0;
    int coloured = 0;
    int ink = 0;
    int pale_ink = 0;
    int metal = 0;
    int dull_metal = 0;
    for (std::int32_t y = 0; y < plain.height(); ++y) {
        for (std::int32_t x = 0; x < plain.width(); ++x) {
            const formats::Vga6& was = colours.at(plain.at({x, y}));
            const formats::Vga6& is = colours.at(surface.pixels().at({x, y}));
            if (!plate.contains({x, y})) {
                beside += plain.at({x, y}) != surface.pixels().at({x, y}) ? 1 : 0;
                continue;
            }
            coloured += spread(is) > kGrey ? 1 : 0;
            ink += was.g <= kInk ? 1 : 0;
            pale_ink += was.g <= kInk && is.g > kStillDark ? 1 : 0;
            metal += was.g >= kPlate ? 1 : 0;
            dull_metal += was.g >= kPlate && is.g < kLit ? 1 : 0;
        }
    }
    CAPTURE(words(plate), ink, metal);
    CHECK(beside == 0);
    CHECK(coloured == 0);
    CHECK(ink > 100);
    CHECK(pale_ink == 0);
    CHECK(metal > 500);
    CHECK(dull_metal == 0);
}

// Writes the picture of a window and where its lights are, for looking at them (OPENMOO2_MARK_PICTURES).
void keep_marks(const fs::path& folder, const std::string& file, const render::Framebuffer8& plain,
                const formats::Vga6Palette& colours, const std::string& lines) {
    test::keep_picture(folder / (file + ".ppm"), plain, colours);
    std::ofstream(folder / "places.txt", std::ios::app) << "== " << file << " | " << lines;
}

}  // namespace

namespace {

double brightness_of(const formats::Vga6& c) {
    return 0.30 * c.r + 0.59 * c.g + 0.11 * c.b;
}

// `plain` with the light on place `at` of a window, in the window's own dots.
render::Framebuffer8 with_light(const render::Framebuffer8& plain, const formats::Vga6Palette& colours,
                                const ui::MarkFields& fields, const render::Rect& at) {
    ui::Surface surface;
    surface.set_size({plain.width(), plain.height()});
    surface.set_palette(colours);
    for (std::int32_t y = 0; y < plain.height(); ++y) {
        for (std::int32_t x = 0; x < plain.width(); ++x) {
            surface.pixels().put({x, y}, plain.at({x, y}));
        }
    }
    ui::draw_field_mark(surface, fields, at);
    return surface.pixels();
}

// A game with a free colony ship, for the windows of its buttons.
Files one_game(const std::string& dir, const std::string& reports, const char* folder) {
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    Files files{.data = dir,
                .rules = std::make_shared<const content::GameRules>(std::move(*loaded)),
                .battles = {},
                .councils = {},
                .reports = {},
                .folder = test::unique_root(folder),
                .filled_lists = false};
    fs::create_directories(files.folder);
    files.battles.push_back(
        {.save = content::from_utf8(reports).parent_path().parent_path() / "ui-build" / "files" / "e6b0c267-tac.GAM",
         .start = {},
         .clicks = {}});
    return files;
}

}  // namespace

TEST_CASE("mark light: the orange word of SEND COLONY SHIP stands out from its lit plate (needs MOO2_LBX_DIR)",
          "[app][mark][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string reports = content::environment_variable("OPENMOO2_TURN_WINDOW_CASES");
    if (dir.empty() || reports.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TURN_WINDOW_CASES is not set");
    }
    const Files files = one_game(dir, reports, "openmoo2-mark-send");
    World w(files, {.start = Start::map, .number = 0, .steps = steps_of("p")});
    REQUIRE(w.stack.top()->name() == "planets-list");
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 540}}) {
        CAPTURE(canvas.w);
        w.stack.set_canvas(canvas);
        w.run(kSettle);
        formats::Vga6Palette colours{};
        const render::Framebuffer8 plain = picture_of(w, false, &colours);
        const ui::MarkFields fields = w.stack.top()->mark_fields();
        REQUIRE(fields.places.size() > 2);
        const render::Rect button = fields.places[fields.places.size() - 2];  // the last one is RETURN
        CHECK(button.w == 156);
        const render::Framebuffer8 lit = with_light(plain, colours, fields, button);
        const auto orange = [&](const render::Framebuffer8& p, std::int32_t x, std::int32_t y) {
            const formats::Vga6& c = colours.at(p.at({x, y}));
            return int{c.r} - int{c.b};
        };
        int word = 0;
        int ground = 0;
        double word_light = 0;
        double ground_light = 0;
        int hue = 0;
        int changed = 0;
        constexpr int kOrange = 40, kGrey = 6;
        for (std::int32_t y = button.y + 1; y < button.y + button.h - 1; ++y) {
            for (std::int32_t x = button.x + 1; x < button.x + button.w - 1; ++x) {
                changed += plain.at({x, y}) != lit.at({x, y}) ? 1 : 0;
                if (orange(plain, x, y) >= kOrange) {
                    ++word;
                    word_light += brightness_of(colours.at(lit.at({x, y})));
                    hue += orange(lit, x, y);
                } else if (orange(plain, x, y) < kGrey &&
                           (orange(plain, x - 1, y) >= kOrange || orange(plain, x + 1, y) >= kOrange)) {
                    ++ground;
                    ground_light += brightness_of(colours.at(lit.at({x, y})));
                }
            }
        }
        REQUIRE(word > 400);
        REQUIRE(ground > 50);
        CAPTURE(word, ground, word_light / word, ground_light / ground, hue / word, changed);
        CHECK(hue / word >= kOrange);
        CHECK(std::abs(word_light / word - ground_light / ground) >= 5);
        CHECK(changed * 2 > (button.w - 2) * (button.h - 2));  // the plate is lit
    }
}

TEST_CASE("mark light: the words on the encyclopedia's and the tree's buttons stay dark (needs MOO2_LBX_DIR)",
          "[app][mark][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string reports = content::environment_variable("OPENMOO2_TURN_WINDOW_CASES");
    if (dir.empty() || reports.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TURN_WINDOW_CASES is not set");
    }
    const Files files = one_game(dir, reports, "openmoo2-mark-book");
    // Tech tree and Close of the encyclopedia, then two buttons of the tree.
    for (const auto& [way, window] :
         {std::pair{"h^", "encyclopedia"}, {"h^(", "encyclopedia"}, {"h^=^", "tech-tree"}, {"h^=^(", "tech-tree"}}) {
        World w(files, {.start = Start::map, .number = 0, .steps = steps_of(way)});
        REQUIRE(w.stack.top()->name() == window);
        for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 540}}) {
            w.stack.set_canvas(canvas);
            w.run(kSettle);
            formats::Vga6Palette colours{};
            const render::Framebuffer8 plain = picture_of(w, false, &colours);
            const render::Framebuffer8 lit = picture_of(w, true);
            Bounds light;
            int ink = 0;
            int green = 0;
            for (std::int32_t y = 0; y < plain.height(); ++y) {
                for (std::int32_t x = 0; x < plain.width(); ++x) {
                    if (plain.at({x, y}) == lit.at({x, y})) {
                        continue;
                    }
                    light.add(render::Point{x, y});
                    const formats::Vga6& was = colours.at(plain.at({x, y}));
                    const formats::Vga6& is = colours.at(lit.at({x, y}));
                    constexpr int kInk = 4, kGrey = 6;
                    if (std::max({was.r, was.g, was.b}) <= kInk) {
                        ++ink;
                        green += is.g - std::max(is.r, is.b) > kGrey ? 1 : 0;
                    }
                }
            }
            const render::Rect button = light.rect();
            INFO("way " << way << ", window " << window << ", canvas " << canvas.w << ", light " << words(button));
            CHECK(button.w <= 130);
            CHECK(button.w >= 30);
            CHECK(button.h == 20);
            CHECK(ink >= 20);
            CHECK(green == 0);
        }
    }
}

namespace {

// Keep the surrounding joint in the local comparison. A pointer and either zoom shortcut leave the plate alone.
void compare_plate(const render::Framebuffer8& plain, const render::Framebuffer8& seen, const render::Rect& area,
                   const formats::Vga6Palette& palette, const fs::path& folder, const std::string& name, bool lit) {
    const auto crop = [&](const auto& pixels) {
        render::Framebuffer8 out({area.w + 10, area.h + 8});
        out.blit(pixels, {5 - area.x, 4 - area.y});
        return out;
    };
    const auto before = crop(plain);
    const auto after = crop(seen);
    if (!lit) {
        CAPTURE(name);
        CHECK(std::ranges::equal(before.pixels(), after.pixels()));
    }
    if (!folder.empty()) {
        test::keep_picture(folder / (name + "-off.ppm"), before, palette);
        test::keep_picture(folder / (name + "-on.ppm"), after, palette);
    }
}

// Compare two draws of the same instant, including the rest of the screen and the transparent corners.
void check_face(const render::Framebuffer8& plain, const render::Framebuffer8& lit, const ui::LitPart& part,
                const formats::Vga6Palette& palette, const fs::path& folder, const std::string& name) {
    const auto& a = part.area;
    REQUIRE(part.keeps);
    REQUIRE(part.keeps->size == render::Size{a.w, a.h});
    int inside = 0, changed = 0, outside = 0, off_ramp = 0, gaps = 0;
    for (std::int32_t y = 0; y < plain.height(); ++y) {
        std::int32_t previous = -1;
        for (std::int32_t x = 0; x < plain.width(); ++x) {
            const bool moves =
                a.contains({x, y}) && part.keeps->bytes.at(static_cast<std::size_t>((y - a.y) * a.w + x - a.x)) != 0;
            const auto before = plain.at({x, y});
            const auto after = lit.at({x, y});
            if (moves) {
                if (previous >= 0 && x > previous + 1) {
                    ++gaps;
                }
                previous = x;
                if (before < 32 && after >= 32) {
                    ++off_ramp;
                }
                ++inside;
                if (palette.at(before) != palette.at(after)) {
                    ++changed;
                }
            } else if (before != after) {
                ++outside;
            }
        }
    }
    CAPTURE(name, inside, changed, outside);
    CHECK(inside > a.w * a.h / 3);
    CHECK(gaps == 0);
    CHECK(off_ramp == 0);
    CHECK(outside == 0);
    CHECK(100 * changed >= 95 * inside);
    compare_plate(plain, lit, a, palette, folder, name, true);
    if (!folder.empty()) {
        std::ofstream(folder / "faces.txt", std::ios::app)
            << name << " " << inside << " " << changed << " " << outside << "\n";
    }
}

// Restore the drawing switches even if a check fails.
struct RestoreLook {
    AccessSettings saved = ui::access_look();
    Language language = ui::access_language();
    ~RestoreLook() { ui::set_access_look(saved, language); }
};

}  // namespace

TEST_CASE("mark light: only the moving faces of map buttons light up (#2937, needs MOO2_LBX_DIR)",
          "[app][galaxy][map_bar][mark][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string reports = content::environment_variable("OPENMOO2_TURN_WINDOW_CASES");
    if (dir.empty() || reports.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TURN_WINDOW_CASES is not set");
    }
    const auto pictures = content::from_utf8(content::environment_variable("OPENMOO2_MARK_PICTURES"));
    const Files files = one_game(dir, reports, "openmoo2-map-light");
    RestoreLook restore;
    World w(files, {.start = Start::map});
    const auto language = content::DataFiles(content::from_utf8(dir)).language();
    for (const bool large : {false, true}) {
        ui::set_access_look(AccessSettings{.large_boxes = large},
                            language == DataLanguage::german ? Language::german : Language::english);
        for (const render::Size size : {render::Size{640, 480}, render::Size{960, 720}, render::Size{1280, 540}}) {
            CAPTURE(large, size.w);
            w.stack.set_canvas(size);
            w.run(kSettle);
            REQUIRE(w.stack.top()->name() == "galaxy-map");
            (void)picture_of(w, false);
            const auto fields = w.stack.top()->mark_fields();
            const std::string prefix = std::to_string(size.w) + (large ? "-large-" : "-normal-");
            formats::Vga6Palette colours{};
            const auto point = [&](render::Rect field, render::Rect area, const std::string& name,
                                   const render::Framebuffer8& plain) {
                ui::InputEvent move;
                move.type = ui::InputEvent::Type::mouse_move;
                move.pos = {field.x + field.w / 2, field.y + field.h / 2};
                w.stack.handle(move);
                REQUIRE_FALSE(w.stack.marked_place());
                const auto hover = picture_of(w, true);
                compare_plate(plain, hover, area, colours, pictures, name + "-pointer", false);
            };
            std::size_t count = 0;
            for (const ui::LitPart& part : fields.parts) {
                if (!part.plate || !part.only) {
                    continue;
                }
                const auto field = fields.places.at(part.place);
                const std::string name = prefix + std::to_string(count++);
                CAPTURE(name);
                w.go_to(part.place);
                REQUIRE(w.stack.marked_place() == field);
                const auto plain = picture_of(w, false, &colours);
                const auto lit = picture_of(w, true);
                check_face(plain, lit, part, colours, pictures, name + "-key");
                if (count == 1) {
                    // The dark plate behind GAME starts six dots in from either end. Neither post may light.
                    const auto& a = part.area;
                    for (int y = a.y; y < a.y + a.h; ++y) {
                        for (int x = 0; x < 6; ++x) {
                            CHECK(plain.at({a.x + x, y}) == lit.at({a.x + x, y}));
                            CHECK(plain.at({a.x + a.w - 1 - x, y}) == lit.at({a.x + a.w - 1 - x, y}));
                        }
                    }
                }
                point(field, part.area, name, plain);
            }
            CHECK(count == (size.w == 1280 ? 10U : 8U));
            // Zoom has two shortcuts and no stop. The light stays on the first button of the bar.
            const auto bar = std::ranges::find_if(fields.areas, [](const auto& a) { return a.up && a.down; });
            REQUIRE(bar != fields.areas.end());
            for (const bool plus : {true, false}) {
                const auto zoom = plus ? *bar->up : *bar->down;
                const auto name = prefix + (plus ? "plus" : "minus");
                CHECK(std::ranges::find(fields.places, zoom) == fields.places.end());
                // A zoom changes how many stars precede the bar. Resolve its stable name again at the new scale.
                const auto current = w.stack.top()->mark_fields().named(fields.names.at(bar->first));
                REQUIRE(current);
                w.go_to(*current);
                w.press(plus ? Key::up : Key::down);
                w.run(kSettle);
                REQUIRE(w.stack.marked_place() == fields.places.at(bar->first));
                const auto plain = picture_of(w, false, &colours);
                const auto lit = picture_of(w, true);
                compare_plate(plain, lit, zoom, colours, pictures, name + "-key", false);
                point(zoom, zoom, name, plain);
            }
        }
    }
}

TEST_CASE(
    "mark light: in every window it covers the painted button, with equal room on both sides (needs MOO2_LBX_DIR)",
    "[app][mark][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string battles = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    const std::string councils = content::environment_variable("OPENMOO2_COUNCIL_TURN_CASES");
    const std::string reports = content::environment_variable("OPENMOO2_TURN_WINDOW_CASES");
    const std::string pictures = content::environment_variable("OPENMOO2_MARK_PICTURES");
    if (dir.empty() || battles.empty() || councils.empty() || reports.empty()) {
        SKIP("MOO2_LBX_DIR, OPENMOO2_BATTLE_SAVE_CASES, _COUNCIL_TURN_CASES or _TURN_WINDOW_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    Files files{.data = dir,
                .rules = std::make_shared<const content::GameRules>(std::move(*loaded)),
                .battles = test::read_cases(content::from_utf8(battles)),
                .councils = test::read_cases(content::from_utf8(councils)),
                .reports = read_reports(content::from_utf8(reports)),
                .folder = test::unique_root("openmoo2-mark-places"),
                .filled_lists = true};
    for (test::Case& c : files.councils) {  // its clicks come after TURN
        c.start = std::exchange(c.clicks, {});
    }
    fs::create_directories(files.folder);
    // A game with ships that can be refitted.
    const std::size_t refits = files.battles.size();
    files.battles.push_back(
        {.save = content::from_utf8(reports).parent_path().parent_path() / "ui-build" / "files" / "e6b0c267-tac.GAM",
         .start = {},
         .clicks = {}});
    std::deque<Way> open{
        {.start = Start::menu}, {.start = Start::map, .number = 1}, {.start = Start::windows, .number = 1}};
    for (std::size_t n = 0; n < refits; ++n) {
        open.push_back({.start = Start::turn, .number = n});
    }
    open.push_back({.start = Start::council});
    for (std::size_t n = 0; n < files.reports.size(); ++n) {
        open.push_back({.start = Start::report, .number = n});
    }
    for (const Listed& l : windows_with_lists()) {
        if (l.start != Start::report && !l.after_turn && !l.deep) {
            open.push_back({.start = l.start, .number = l.start == Start::map ? 1U : 0U, .steps = steps_of(l.way)});
        }
    }
    open.push_back({.start = Start::map, .number = refits, .steps = steps_of("c=((=r")});
    open.push_back({.start = Start::map, .number = refits, .steps = steps_of("c=((=r=")});
    for (const std::string_view page : {"i|>=", "i|>>=", "i|>>>=", "i|>>>>="}) {  // the pages of the information
        open.push_back({.start = Start::map, .number = 1, .steps = steps_of(page)});
    }
    std::set<std::string> known;
    std::set<std::string> queued;
    std::set<std::string> measured;
    int kept = 0;
    int outlines = 0;  // buttons of the map's bar
    int returns = 0;   // pictures of the information screen
    while (!open.empty()) {
        const Way way = open.front();
        open.pop_front();
        World w(files, way);
        if (w.stack.finished()) {
            continue;
        }
        const std::string name{w.stack.top()->name()};
        const std::size_t count = w.stack.top()->mark_fields().places.size();
        // The pages of one window differ in their places.
        const std::string here = sight(w.stack) + (name == "info" ? std::to_string(count) : "");
        if (!known.insert(here).second) {
            continue;
        }
        if (way.steps.size() < 6) {
            std::vector<Step> steps = own_keys(name);
            if (count > 0 && !w.stack.top()->takes_text()) {
                std::erase_if(steps, [](const Step& s) {
                    return !s.click && s.letter == 0 && s.number == 0 && s.key != Key::escape;
                });
                for (const std::size_t place : some_places(count)) {
                    steps.push_back({.place = place});
                }
            }
            for (const Step& step : steps) {
                Way next = way;
                next.steps.push_back(step);
                World other(files, next);
                if (!other.stack.finished() && queued.insert(sight(other.stack)).second) {
                    open.push_back(next);
                }
            }
        }
        // The original's size, a screen of 21:9 (5120x2160), and the same with smaller dots.
        for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 540}, render::Size{1708, 720}}) {
            w.stack.set_canvas(canvas);
            w.run(kSettle);
            if (w.stack.finished()) {
                break;
            }
            // Drawn first: a box finds the places of its buttons with its words.
            formats::Vga6Palette colours{};
            const render::Framebuffer8 plain = picture_of(w, false, &colours);
            const ui::Screen& top = *w.stack.top();
            const ui::MarkFields fields = top.mark_fields();
            std::ostringstream lines;
            lines << here << "\n";
            for (std::size_t i = 0; i < fields.places.size(); ++i) {
                const render::Rect& p = fields.places[i];
                const render::Rect lit = top.in_picture(lit_area(fields, i));
                const bool row = std::ranges::find(fields.lit_rows, fields.row_of(p)) != fields.lit_rows.end();
                const bool part = std::ranges::find(fields.parts, i, &ui::LitPart::place) != fields.parts.end();
                const render::Rect button = painted_button(top, plain, {p.x + p.w / 2, p.y + p.h / 2});
                lines << i
                      << (row    ? " row "
                          : part ? " part "
                                 : " place ")
                      << words(lit) << " click " << words(top.in_picture(p)) << " button " << words(button) << "\n";
                // The choice of the race lights its words itself, a switch of a new game lights up with its words.
                constexpr std::int32_t kWithWords = 140;
                const bool words_too = name == "new-game-options" && lit.w > kWithWords;
                // The button of the open Info page is down already: pressed again it shows the word of its second page
                // (#2416), and nothing of the plate changes.
                const bool word_alone = name == "info" && !fields.areas.empty() && fields.areas.front().first == i;
                if (button.empty() || row || fields.own_light || words_too || word_alone) {
                    continue;
                }
                measured.insert(name);
                const std::int32_t left = button.x - lit.x;
                const std::int32_t right = lit.x + lit.w - button.x - button.w;
                const std::int32_t above = button.y - lit.y;
                const std::int32_t below = lit.y + lit.h - button.y - button.h;
                INFO("window " << here << ", canvas " << canvas.w << ", place " << i << ", light " << words(lit)
                               << ", button " << words(button));
                constexpr std::int32_t kInside = 4, kRound = 6, kUneven = 4;
                CHECK(std::min(left, right) >= -kInside);
                CHECK(std::max(left, right) <= kRound);
                CHECK(std::abs(left - right) <= kUneven);
                if (name == "report" && i + 1 == fields.places.size()) {
                    continue;  // RETURN sinks by seven rows while it is held
                }
                CHECK(std::min(above, below) >= -kInside);
                CHECK(std::max(above, below) <= kRound);
                CHECK(std::abs(above - below) <= kUneven);
            }
            if (name == "galaxy-map") {
                // GAME: as much light on both sides of the word (#2513). Its letters stand on a dark plate, beside it
                // is brighter metal again.
                constexpr std::int32_t kMetal = 6, kAbove = 3;
                constexpr int kLetters = 20;
                const render::Rect light = lit_area(fields, 0);
                Bounds word;
                for (std::int32_t y = light.y + kAbove; y < light.y + light.h - kAbove; ++y) {
                    for (std::int32_t x = light.x + kMetal; x < light.x + light.w - kMetal; ++x) {
                        if (colours.at(plain.at({x, y})).g >= kLetters) {
                            word.add(render::Point{x, y});
                        }
                    }
                }
                CAPTURE(canvas.w, words(light), words(word.rect()));
                CHECK(word.x1 - light.x > kMetal);
                CHECK(word.x1 - light.x == light.x + light.w - 1 - word.x2);
                // The old outline still guards the joints against reflections. The actual mask ends inside it.
                const ui::MapLayout* layout = top.shown_map();
                REQUIRE(layout);
                std::size_t index = 0;
                for (const ui::LitPart& part : fields.parts) {
                    if (part.only && part.keeps && part.area.h == ui::kBarButtonRows) {
                        const auto guard = layout->bar_shape(index++);
                        REQUIRE(guard.area == part.area);
                        check_outline(plain, colours, guard);
                        ++outlines;
                    }
                }
            }
            if (name == "info") {
                check_return(plain, colours, fields);
                ++returns;
            }
            if (!pictures.empty()) {
                if (fields.places.empty() && fields.chosen) {
                    lines << "0 chosen " << words(top.in_picture(fields.row_of(*fields.chosen))) << " click "
                          << words(top.in_picture(*fields.chosen)) << " button 0,0,0,0\n";
                }
                keep_marks(content::from_utf8(pictures),
                           std::to_string(++kept) + "-" + name + "-" + std::to_string(canvas.w), plain, colours,
                           lines.str());
            }
        }
    }
    CHECK(outlines >= 6);
    CHECK(returns >= 3);  // one page in three sizes; RETURN is the same on every page
    // A window that is lost is named.
    for (const char* name : {"build", "colonies-list", "fleet-panel", "fleets", "galaxy-map", "info", "leader-offer",
                             "leaders", "planets-list", "report", "tactical"}) {
        INFO(name);
        CHECK(measured.contains(name));
    }
}
