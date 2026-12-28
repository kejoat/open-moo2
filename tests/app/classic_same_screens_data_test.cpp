// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated proof that nothing of the Remake reaches Classic with a save (#1515, docs/design/modes.md; owner's PC
// only). One game is written once as Classic and once as the Remake does. Two Classic programs load one file each. In
// every window both get the same keys, clicks, wheel turns and drags, and after each the same screen has to be open
// with the same picture, pointer, fades, sounds and music. A second test types and presses keys through the whole
// program, a third one follows the word to a player whose empire has fallen. MOO2_LBX_DIR names the data folder,
// OPENMOO2_SPEECH_SAVE a save of one human, OPENMOO2_HOTSEAT_BATTLE_SAVE one of several at one computer.
// A difference names the step, the screen and the first dots, and keeps both pictures and a picture of the difference
// in OPENMOO2_SCREEN_DUMP=<folder>, without it in local/tmp/red-screens of the sources (#1938).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/screen_music.hpp"
#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

using Type = ui::InputEvent::Type;
using Rules = std::shared_ptr<const content::GameRules>;
constexpr int kLongest = 45;  // ticks: longer than a fade out and in

// Input events.
ui::InputEvent key_event(ui::Key k, char c = '\0', std::uint8_t number = 0) {
    ui::InputEvent e;
    e.type = Type::key_down;
    e.key = k;
    e.character = c;
    e.number = number;
    return e;
}

ui::InputEvent mouse_event(Type type, render::Point at, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = button;
    return e;
}

// Writes down what is played.
class Heard final : public audio::AudioBackend {
public:
    std::vector<int> played;  // tracks as they are, 0 = the music stops, effects from 1000 on
    bool start_music(audio::TrackId track, bool /*loop*/) override {
        played.push_back(static_cast<int>(track));
        music_ = true;
        return true;
    }
    void stop_music() override {
        played.push_back(0);
        music_ = false;
    }
    [[nodiscard]] bool music_playing() const override { return music_; }
    bool play_effect(std::uint8_t entry, int /*pitch*/) override {
        played.push_back(1000 + entry);
        return true;
    }

private:
    bool music_ = false;
};

// A Classic program with one save, without its window.
struct Program {
    Heard heard{};
    std::unique_ptr<audio::GameAudio> audio{};
    app::Options options{};
    app::Session session{};
    app::GameMenuHost host{};
    std::unique_ptr<ui::ScreenStack> stack{};

    Program(const std::string& data, const fs::path& file, const Rules& rules, const fs::path& saves) {
        options.headless = true;
        options.data_dir = data;
        options.load = content::to_utf8(file);
        session.rules = rules;
        session.language_chosen = true;
        session.program_mode = save::SidecarMode::classic;
        session.save_dir = saves;
        session.game_menu = [this]() -> ui::Transition {
            auto menu = app::open_game_menu(options, session, host);
            return menu ? ui::Transition::push(std::move(*menu)) : ui::Transition::stay();
        };
        session.last_slot_question = [this](bool load) { return app::ask_about_last_slot(options, session, load); };
    }
    // Loads the save and forgets what the last steps have changed in the program.
    void start() {
        app::apply_settings(session, effective_comfort_settings(ComfortSettings{}, true));
        session.game_mode = save::SidecarMode::classic;
        *session.leaders_page = 1;
        *session.star_box_corner = {};
        auto map = app::open_galaxy_map(options, session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        stack = std::make_unique<ui::ScreenStack>();
        stack->set_original_keys([] { return true; });
        stack->set_help_opener([this](std::size_t record, ui::HelpLook look) {
            return ui::open_help_window(*session.assets, record, look, false);
        });
        stack->push(std::move(*map));
        session.pending_effects.clear();
        heard.played.clear();
        audio = std::make_unique<audio::GameAudio>(heard, [](unsigned) { return 0U; });
    }
    // Passes of the main loop: the screens' clock, then the music and the sounds.
    void run(int ticks) {
        for (int n = 0; n < ticks && !stack->finished(); ++n) {
            app::tick_screens(*stack, *audio);
            app::music_of_screens(*stack, *audio);
            for (const audio::EffectOrder& order : std::exchange(session.pending_effects, {})) {
                audio->order(order);
            }
            audio->tick();
        }
    }
    void press(char c) {
        stack->handle(key_event(ui::Key::character, c));
        run(kLongest);
    }
    void click(render::Point at) {
        for (const Type t : {Type::mouse_move, Type::mouse_down, Type::mouse_up}) {
            stack->handle(mouse_event(t, at));
        }
        run(kLongest);
    }
    void open(Expected<std::unique_ptr<ui::Screen>, std::string> screen) {
        INFO((screen ? std::string{} : screen.error()));
        REQUIRE(screen);
        stack->push(std::move(*screen));
        run(kLongest);
    }
    [[nodiscard]] ui::GalaxyMapScreen& map() { return dynamic_cast<ui::GalaxyMapScreen&>(*stack->top()); }
    // The first colony of the viewer.
    [[nodiscard]] std::uint16_t own_colony() const {
        const auto& all = session.save->colonies;
        const auto at = std::ranges::find_if(all, [this](const save::Colony& c) { return c.owner == session.viewer; });
        REQUIRE(at != all.end());
        return static_cast<std::uint16_t>(at - all.begin());
    }
};

// One thing a player does.
struct Probe {
    std::string name;
    std::vector<ui::InputEvent> events;
};

std::vector<Probe> all_probes() {
    std::vector<Probe> out;
    const auto add_key = [&out](const std::string& name, ui::InputEvent e) {
        out.push_back({name, {e}});
        e.alt = true;
        out.push_back({"alt+" + name, {e}});
        e.alt = false;
        e.shift = true;
        out.push_back({"shift+" + name, {e}});
        e.shift = false;
        e.ctrl = true;
        out.push_back({"ctrl+" + name, {e}});
    };
    for (const char c : std::string{"abcdefghijklmnopqrstuvwxyz0123456789+-,./*"}) {
        add_key(std::string{c}, key_event(ui::Key::character, c));
    }
    for (std::uint8_t n = 1; n <= 12; ++n) {
        add_key("F" + std::to_string(n), key_event(ui::Key::function, '\0', n));
    }
    using K = ui::Key;
    const std::vector<std::pair<std::string, K>> named{{"escape", K::escape},
                                                       {"enter", K::enter},
                                                       {"backspace", K::backspace},
                                                       {"tab", K::tab},
                                                       {"space", K::space},
                                                       {"left", K::left},
                                                       {"right", K::right},
                                                       {"up", K::up},
                                                       {"down", K::down},
                                                       {"home", K::home},
                                                       {"end", K::end},
                                                       {"page up", K::page_up},
                                                       {"delete", K::del},
                                                       {"page down", K::page_down}};
    for (const auto& [name, k] : named) {
        add_key(name, key_event(k));
    }
    // The left button on a grid, the right one on a coarser one.
    const auto click = [](const std::string& name, render::Point at, ui::MouseButton button) {
        Probe p{std::format("{} {},{}", name, at.x, at.y), {}};
        for (const Type t : {Type::mouse_move, Type::mouse_down, Type::mouse_up}) {
            p.events.push_back(mouse_event(t, at, button));
        }
        return p;
    };
    for (std::int32_t y = 12; y < 480; y += 24) {
        for (std::int32_t x = 16; x < 640; x += 32) {
            out.push_back(click("click", {x, y}, ui::MouseButton::left));
            if (x % 96 == 16 && y % 72 == 12) {
                out.push_back(click("right click", {x, y}, ui::MouseButton::right));
            }
        }
    }
    for (const render::Point at : {render::Point{120, 100}, {320, 240}, {580, 120}, {580, 380}}) {
        for (const std::int32_t rows : {1, -1}) {
            ui::InputEvent turned = mouse_event(Type::mouse_wheel, at, ui::MouseButton::middle);
            turned.wheel = rows;
            out.push_back(
                {std::format("wheel {} at {},{}", rows, at.x, at.y), {mouse_event(Type::mouse_move, at), turned}});
        }
    }
    const std::vector<std::pair<render::Point, render::Point>> ways{{{250, 60}, {300, 200}},  {{320, 100}, {200, 160}},
                                                                    {{130, 60}, {300, 300}},  {{400, 40}, {100, 300}},
                                                                    {{320, 200}, {420, 260}}, {{540, 40}, {300, 100}}};
    for (const auto& [from, to] : ways) {
        Probe p{std::format("drag {},{} to {},{}", from.x, from.y, to.x, to.y), {}};
        p.events.push_back(mouse_event(Type::mouse_move, from));
        p.events.push_back(mouse_event(Type::mouse_down, from));
        for (int n = 1; n <= 4; ++n) {
            p.events.push_back(
                mouse_event(Type::mouse_move, {from.x + (to.x - from.x) * n / 4, from.y + (to.y - from.y) * n / 4}));
        }
        p.events.push_back(mouse_event(Type::mouse_up, to));
        out.push_back(std::move(p));
    }
    return out;
}

// What one sees now.
struct Look {
    std::string screens;
    std::int32_t width = 0;
    std::vector<std::uint8_t> dots;
    std::vector<std::array<std::uint8_t, 3>> colours;
    friend bool operator==(const Look&, const Look&) = default;
};

Look look_at(Program& p) {
    Look out;
    if (p.stack->finished()) {
        out.screens = "(closed)";
        return out;
    }
    out.screens = std::format("{} ({} open)", p.stack->top()->name(), p.stack->size());
    out.width = p.stack->picture_width();
    ui::Surface surface;
    p.stack->draw(surface);
    const auto dots = surface.pixels().pixels();
    out.dots.assign(dots.begin(), dots.end());
    for (const auto& c : surface.rgb_palette().colors) {
        out.colours.push_back({c.r, c.g, c.b});
    }
    return out;
}

// A picture as colours, row by row.
formats::RgbImage colours_of(const Look& look) {
    formats::RgbImage out;
    out.width = static_cast<std::uint32_t>(look.width);
    out.height = out.width == 0 ? 0 : static_cast<std::uint32_t>(look.dots.size() / out.width);
    for (const std::uint8_t dot : look.dots) {
        const auto& c = look.colours.at(dot);
        out.rgb.insert(out.rgb.end(), c.begin(), c.end());
    }
    return out;
}

// What differs between two pictures, in words: how many dots, where, and the first of them.
std::string differing_dots(const formats::RgbImage& classic, const formats::RgbImage& remake) {
    if (classic.width != remake.width || classic.height != remake.height) {
        return std::format("{}x{} dots against {}x{}", classic.width, classic.height, remake.width, remake.height);
    }
    constexpr std::size_t kNamed = 6;
    std::size_t count = 0;
    std::uint32_t left = classic.width;
    std::uint32_t top = classic.height;
    std::uint32_t right = 0;
    std::uint32_t bottom = 0;
    std::string first;
    for (std::uint32_t y = 0; y < classic.height; ++y) {
        for (std::uint32_t x = 0; x < classic.width; ++x) {
            const std::size_t at = (std::size_t{y} * classic.width + x) * 3;
            const auto* a = &classic.rgb[at];
            const auto* b = &remake.rgb[at];
            if (a[0] == b[0] && a[1] == b[1] && a[2] == b[2]) {
                continue;
            }
            if (count++ < kNamed) {
                first += std::format(" {},{} ({},{},{} against {},{},{})", x, y, a[0], a[1], a[2], b[0], b[1], b[2]);
            }
            left = std::min(left, x);
            top = std::min(top, y);
            right = std::max(right, x);
            bottom = std::max(bottom, y);
        }
    }
    if (count == 0) {
        return "the same colours on the screen";
    }
    return std::format("{} dots differ, from {},{} to {},{}; the first:{}", count, left, top, right, bottom, first);
}

// Writes both pictures and the difference (red) as `<stem>.classic.png`, `.remake.png` and `.diff.png`; says where.
std::string keep_pictures(const std::string& stem, const formats::RgbImage& classic, const formats::RgbImage& remake) {
    const std::string chosen = content::environment_variable("OPENMOO2_SCREEN_DUMP");
    const fs::path folder =
        chosen.empty() ? fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp" / "red-screens" : content::from_utf8(chosen);
    std::error_code ec;
    fs::create_directories(folder, ec);
    bool written = true;
    const auto write = [&](const char* kind, const formats::RgbImage& picture) {
        const auto png = formats::encode_png_rgb(picture.width, picture.height, picture.rgb);
        std::ofstream file(folder / (stem + kind), std::ios::binary);
        file.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
        file.close();
        written = written && !png.empty() && !file.fail();
    };
    write(".classic.png", classic);
    write(".remake.png", remake);
    if (classic.rgb.size() == remake.rgb.size()) {
        formats::RgbImage diff = classic;
        for (std::size_t at = 0; at + 2 < diff.rgb.size(); at += 3) {
            const bool same = std::equal(&classic.rgb[at], &classic.rgb[at] + 3, &remake.rgb[at]);
            for (std::size_t c = 0; c < 3; ++c) {
                diff.rgb[at + c] = static_cast<std::uint8_t>(same ? classic.rgb[at + c] / 3 : (c == 0 ? 255 : 0));
            }
        }
        write(".diff.png", diff);
    }
    return content::to_utf8(folder / stem) + (written ? "" : " (NOT WRITTEN)");
}

// The first difference between both programs, and what both showed then.
struct Difference {
    std::string why;  // empty = none
    Look classic{};
    Look remake{};
};

// Runs both for a while; the first difference in what is heard, in the fades or in the picture.
Difference compare(Program& a, Program& b, render::Point pointer) {
    const auto differs = [&a, &b](std::string why) {
        Difference out{std::move(why), look_at(a), look_at(b)};
        if (out.classic != out.remake) {
            out.why += "; " + differing_dots(colours_of(out.classic), colours_of(out.remake));
        }
        return out;
    };
    for (int n = 0; n < kLongest; ++n) {
        a.run(1);
        b.run(1);
        if (a.stack->finished() != b.stack->finished()) {
            return differs("only one program goes on");
        }
        const auto one = std::exchange(a.heard.played, {});
        const auto two = std::exchange(b.heard.played, {});
        if (one != two) {
            return differs(std::format("other sounds or music, {} against {} (tick {})", one.size(), two.size(), n));
        }
        if (!a.stack->finished() && a.stack->fade_level() != b.stack->fade_level()) {
            return differs(std::format("another fade (tick {})", n));
        }
    }
    const Look one = look_at(a);
    const Look two = look_at(b);
    if (one.screens != two.screens) {
        return differs(std::format("{} against {}", one.screens, two.screens));
    }
    if (one != two) {
        return differs("another picture of " + one.screens);
    }
    if (!a.stack->finished() && a.stack->pointer_cursor(pointer) != b.stack->pointer_cursor(pointer)) {
        return differs("another pointer on " + one.screens);
    }
    return {};
}

// The GAME menu's lists show the day and minute a save's file was written, and the two programs write their saves one
// after the other: a minute can change in between (#1938). So the files get one fixed time before the next step, half
// a minute past, so that the two clocks the program reads cannot round it into another minute.
fs::file_time_type fixed_time() {
    using namespace std::chrono;
    static const fs::file_time_type when = [] {
        const sys_seconds then = sys_days{year{2026} / January / 15} + hours{12} + seconds{30};
        return fs::file_time_type::clock::now() +
               duration_cast<fs::file_time_type::duration>(then - system_clock::now());
    }();
    return when;
}
void stamp_saves(const Program& p, fs::file_time_type when = fixed_time()) {
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(p.session.save_dir, ec)) {
        if (entry.is_regular_file(ec)) {
            fs::last_write_time(entry.path(), when, ec);
            INFO(content::to_utf8(entry.path()) << ": " << ec.message());
            REQUIRE_FALSE(ec);
        }
    }
}

// A window and the way there from the loaded game.
struct Window {
    std::string name;
    std::function<void(Program&)> open;
    std::string shows;  // the screen that has to be on top then; empty = whichever the turn brings
};

// Tells what is different between both programs in every window.
struct Walk {
    Program& classic;    // with the save of Classic
    Program& remake;     // with that of the Remake
    std::string name{};  // of the test, for the files of the pictures
    std::vector<std::string> faults{};
    int steps = 0;
    std::vector<std::string> since{};  // the steps since the window was opened
    int kept = 0;                      // pictures written, not for every one of many faults

    // Writes a difference down, with its pictures.
    void fault(const std::string& where, const Difference& found) {
        constexpr int kMostKept = 8;
        std::string line = std::format("{}: {}", where, found.why);
        if (kept < kMostKept && !found.classic.dots.empty() && !found.remake.dots.empty()) {
            ++kept;
            line += "; pictures: " + keep_pictures(std::format("{}-{}-{}", name, steps, kept),
                                                   colours_of(found.classic), colours_of(found.remake));
        }
        std::cout << line << std::endl;
        faults.push_back(std::move(line));
    }

    void go(const Window& w) {
        for (Program* p : {&classic, &remake}) {
            p->start();
            stamp_saves(*p);
            w.open(*p);
            INFO(w.name);
            REQUIRE((w.shows.empty() || p->stack->top()->name() == w.shows));
        }
        since.clear();
    }
    void window(const Window& w, const std::vector<Probe>& probes) {
        go(w);
        if (const Difference found = compare(classic, remake, {320, 240}); !found.why.empty()) {
            fault(std::format("{}, opened", w.name), found);
        }
        const std::string open = look_at(classic).screens;
        for (std::size_t n = 0; n < probes.size(); ++n) {
            const Probe& probe = probes[n];
            // The way to a window of the turn is a whole turn: there every seventh step has to do, and the keys A and
            // Z.
            const bool automatic = probe.name == "a" || probe.name == "z";
            if (w.shows.empty() && n % 7 != 0 && !automatic) {
                continue;
            }
            ++steps;
            stamp_saves(classic);
            stamp_saves(remake);
            const auto game = classic.session.save;
            render::Point at{320, 240};
            std::string clicks;
            for (const ui::InputEvent& e : probe.events) {
                if (e.type == Type::mouse_down && !classic.stack->finished() && !remake.stack->finished() &&
                    classic.stack->click_sound(e.pos) != remake.stack->click_sound(e.pos)) {
                    clicks = "another sound of the click";
                }
                classic.stack->handle(e);
                remake.stack->handle(e);
                at = e.type == Type::key_down ? at : e.pos;
            }
            Difference found = compare(classic, remake, at);
            if (found.why.empty() && !clicks.empty()) {
                found = {clicks, look_at(classic), look_at(remake)};
            }
            if (!found.why.empty()) {
                std::string before;
                for (std::size_t b = since.size() - std::min<std::size_t>(since.size(), 8); b < since.size(); ++b) {
                    before += since[b] + "; ";
                }
                fault(std::format("{}, step {} on {}: {} (before it: {})", w.name, steps, open, probe.name, before),
                      found);
            }
            since.push_back(probe.name);
            // Back to the start whenever something has happened.
            if (!found.why.empty() || classic.session.save != game || look_at(classic).screens != open) {
                go(w);
            }
        }
    }
};

Rules game_rules() {
    auto tables = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(tables);
    return std::make_shared<content::GameRules>(std::move(*tables));
}

// The same game as each mode writes it. The Remake takes a save of the original over with the bug fixes it has always
// had; these are rules of the game, so the one of Classic gets the same.
struct Files {
    fs::path classic;
    fs::path remake;
    std::vector<std::string> fixes;
};

Files write_both(const std::string& data, const fs::path& original, const Rules& rules, const fs::path& root) {
    std::vector<std::string> fixes;
    const auto written = [&](save::SidecarMode mode, const char* folder) {
        app::Options options;
        options.data_dir = data;
        options.load = content::to_utf8(original);
        app::Session session;
        session.rules = rules;
        session.program_mode = session.game_mode = mode;
        const auto map = app::open_galaxy_map(options, session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        if (mode == save::SidecarMode::modern) {
            fixes = session.sidecar->options;
            // A Classic game holds repairs only, not the line of the original's way (#1818).
            std::erase_if(fixes, [](const std::string& line) { return line.starts_with('-'); });
        } else {
            session.sidecar = save::Sidecar{.mode = mode, .options = fixes};
        }
        fs::create_directories(root / folder);
        const fs::path file = app::game_save_path(session, root / folder, "START");
        REQUIRE(app::write_game_save(session, *session.save, file).empty());
        return file;
    };
    const fs::path of_remake = written(save::SidecarMode::modern, "r");
    return {written(save::SidecarMode::classic, "c"), of_remake, fixes};
}

// Everything that belongs to one game: both files, both programs, all windows.
void walk_through(const std::string& data, const fs::path& original, const std::vector<Window>& windows,
                  const std::string& name) {
    const Rules rules = game_rules();
    const fs::path root = test::unique_root(name);
    fs::remove_all(root);
    const Files files = write_both(data, original, rules, root);
    Program classic(data, files.classic, rules, root / "c-saves");
    Program remake(data, files.remake, rules, root / "r-saves");
    classic.start();
    REQUIRE(classic.session.game_mode == save::SidecarMode::classic);
    REQUIRE(classic.session.sidecar.has_value());
    CHECK(classic.session.sidecar->options == files.fixes);
    remake.start();
    REQUIRE(remake.session.game_mode == save::SidecarMode::modern);  // else nothing is compared
    Walk walk{.classic = classic, .remake = remake, .name = name};
    const std::vector<Probe> probes = all_probes();
    for (const Window& w : windows) {
        const std::size_t before = walk.faults.size();
        walk.window(w, probes);
        walk.go(w);
        std::cout << name << ": " << w.name << " (" << classic.stack->top()->name() << "), "
                  << walk.faults.size() - before << " differences" << std::endl;
    }
    std::string list;
    for (std::size_t n = 0; n < std::min<std::size_t>(walk.faults.size(), 400); ++n) {
        list += walk.faults[n] + "\n";
    }
    INFO(walk.steps << " steps, " << walk.faults.size() << " differences:\n" << list);
    CHECK(walk.faults.empty());
    CHECK(walk.steps > 0);
}

// Closes what a loaded game shows first, so that the map is on top.
void to_map(Program& p) {
    p.run(kLongest);
    for (int n = 0; n < 20 && p.stack->top()->name() != "galaxy-map"; ++n) {
        p.stack->handle(key_event(ui::Key::escape));
        p.run(kLongest);
    }
    REQUIRE(p.stack->top()->name() == "galaxy-map");
}

// The map and every window that opens from it.
std::vector<Window> windows_of_map(const std::function<void(Program&)>& map) {
    const auto then = [map](std::function<void(Program&)> next) {
        return [map, next = std::move(next)](Program& p) {
            map(p);
            next(p);
        };
    };
    const auto own_star = [](Program& p) {
        const auto planet = p.session.save->colonies[p.own_colony()].planet;
        const auto star = static_cast<std::size_t>(p.session.save->planets.at(static_cast<std::size_t>(planet)).star);
        const auto& seen = p.map().view().stars.at(star);
        p.click(p.map().viewport().to_screen(seen.x, seen.y));
    };
    const auto own_fleet = [](Program& p) {
        for (std::size_t n = 0; n < p.map().view().fleets.size(); ++n) {
            const auto at = p.map().icon_position(n);
            if (at && p.map().view().fleets[n].owner == p.session.viewer) {
                p.click({at->x + 3, at->y + 3});
                return;
            }
        }
    };
    return {
        {"map", map, "galaxy-map"},
        {"zoom frame", then([](Program& p) { p.press('+'); }), "map-zoom"},
        {"zoomed map", then([](Program& p) {
             p.press('+');
             p.click({250, 200});
         }),
         "galaxy-map"},
        {"star box", then(own_star), "star-system-popup"},
        {"fleet panel", then(own_fleet), "fleet-panel"},
        {"colonies", then([](Program& p) { p.open(app::open_colonies_list(p.session)); }), "colonies-list"},
        {"planets", then([](Program& p) { p.open(app::open_planets_list(p.session)); }), "planets-list"},
        {"fleets", then([](Program& p) { p.open(app::open_fleets_screen(p.session)); }), "fleets"},
        {"leaders", then([](Program& p) { p.open(app::open_leaders_screen(p.session)); }), "leaders"},
        {"races", then([](Program& p) { p.press('r'); }), "races"},
        {"information", then([](Program& p) { p.open(app::open_info_screen(p.session)); }), "info"},
        {"research", then([](Program& p) { p.open(app::open_research_screen(p.session)); }), "research-box"},
        {"game menu", then([](Program& p) { p.press('g'); }), "game-menu"},
        {"colony", then([](Program& p) { p.open(app::open_colony_screen(p.session, p.own_colony())); }), "colony"},
        {"build", then([](Program& p) { p.open(app::open_build_screen(p.session, p.own_colony())); }), "build"},
        {"ship design", then([](Program& p) { p.open(app::open_ship_design_screen(p.session)); }), "ship-design"},
    };
}

}  // namespace

TEST_CASE("classic screens: a save of the Remake looks and sounds like one of Classic (needs MOO2_LBX_DIR)",
          "[app][mode][classic][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_SPEECH_SAVE");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_SPEECH_SAVE is not set");
    }
    // The windows of a turn as well: each answer leads to the next one.
    std::vector<Window> windows = windows_of_map(to_map);
    for (const int answers : {0, 1, 2, 3}) {
        windows.push_back({std::format("turn, {} windows read", answers),
                           [answers](Program& p) {
                               to_map(p);
                               p.press('t');
                               for (int n = 0; n < answers; ++n) {
                                   p.stack->handle(key_event(ui::Key::enter));
                                   p.run(3 * kLongest);
                               }
                           },
                           {}});
    }
    // Past the windows of the turn. The computer fights the battles here (A at the question).
    windows.push_back({"turn, all windows read",
                       [](Program& p) {
                           to_map(p);
                           p.press('t');
                           for (int n = 0; n < 12; ++n) {
                               p.stack->handle(key_event(ui::Key::enter));
                               p.stack->handle(key_event(ui::Key::character, 'a'));
                               p.run(3 * kLongest);
                           }
                       },
                       {}});
    walk_through(data, content::from_utf8(file), windows, "openmoo2-classic-screens");
}

// What the main loop does with a key before a screen gets it: the number pad, the keys with a sign, typed text.
TEST_CASE("classic screens: typed text and the number pad through the whole program (needs MOO2_LBX_DIR)",
          "[app][mode][classic][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_SPEECH_SAVE");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_SPEECH_SAVE is not set");
    }
    const fs::path root = test::unique_root("openmoo2-classic-typed");
    fs::remove_all(root);
    const Files files = write_both(data, content::from_utf8(file), game_rules(), root);
    // Closes the window that is open, looks, then: the map with the number pad, the colonies with < and >, a save's
    // name.
    const std::vector<std::string> steps{"key escape",
                                         "key escape",
                                         "key pad_plus",
                                         "click 250 200",
                                         "key pad_minus",
                                         "numlock off",
                                         "key pad_plus",
                                         "numlock on",
                                         "key pad_divide",
                                         "key pad_4",
                                         "text U+00E4",
                                         "text x",
                                         "key c",
                                         "key escape",
                                         "click 560 60",
                                         "key escape",
                                         "key c",
                                         "click 60 50",
                                         "key >",
                                         "key <",
                                         "key .",
                                         "key ,",
                                         "key escape",
                                         "key escape",
                                         "key g",
                                         "click 236 82",
                                         "click 280 130",
                                         "text A",
                                         "text z",
                                         "text ä",
                                         "text U+0023",
                                         "text U+20AC",
                                         "text U+0020",
                                         "key pad_7",
                                         "key pad_divide",
                                         "numlock off",
                                         "key pad_7",
                                         "numlock on",
                                         "key pad_multiply",
                                         "key backspace",
                                         "key ctrl+a",
                                         "key alt+b",
                                         "key shift+c",
                                         "key ö",
                                         "key left",
                                         "key delete",
                                         "key ctrl+backspace",
                                         "text Q",
                                         "key enter",
                                         "key escape",
                                         "key escape",
                                         "key d",
                                         "key f1",
                                         "key t"};
    constexpr int kApart = 50;
    const auto pictures = [&](const fs::path& save, const std::string& name) {
        const fs::path folder = root / name;
        fs::create_directories(folder / "saves");
        app::Options o;
        o.presentation = app::Presentation::classic;
        o.headless = true;
        o.mute = true;
        o.skip_intro = true;
        o.window_size = {640, 480};
        o.load = content::to_utf8(save);
        o.data_dir = data;
        o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        o.save_dir = content::to_utf8(folder / "saves");
        o.input_script = content::to_utf8(folder / "script.txt");
        std::ofstream script(folder / "script.txt", std::ios::binary);
        std::vector<fs::path> out;
        for (std::size_t n = 0; n < steps.size(); ++n) {
            const auto at = static_cast<std::int64_t>(n + 1) * kApart;
            script << "at " << at << " " << steps[n] << "\n";
            out.push_back(folder / (std::to_string(n) + ".png"));
            o.snap_at.emplace_back(at + kApart - 5, content::to_utf8(out.back()));
        }
        script.close();
        REQUIRE(app::run(o) == 0);
        return out;
    };
    const auto one = pictures(files.classic, "c-run");
    const auto two = pictures(files.remake, "r-run");
    const auto content_of = [](const fs::path& picture) {
        std::ifstream in(picture, std::ios::binary);
        REQUIRE(in);
        return std::string{std::istreambuf_iterator<char>(in), {}};
    };
    std::string before;
    for (std::size_t n = 0; n < steps.size(); ++n) {
        INFO("step " << n << ": " << steps[n] << ", " << one[n].string());
        const std::string picture = content_of(one[n]);
        const std::string other = content_of(two[n]);
        std::string differs;
        if (picture != other) {
            const auto decoded = [](const std::string& png) {
                auto image =
                    formats::decode_png(std::span{reinterpret_cast<const std::uint8_t*>(png.data()), png.size()});
                REQUIRE(image);
                return std::move(*image);
            };
            const formats::RgbImage a = decoded(picture);
            const formats::RgbImage b = decoded(other);
            differs = differing_dots(a, b) +
                      "; pictures: " + keep_pictures(std::format("openmoo2-classic-typed-{}", n), a, b);
        }
        INFO(differs);
        CHECK(picture == other);
        if (steps[n] == "text A" || steps[n] == "text z") {
            CHECK(picture != before);  // the script has come to the name of the save
        }
        before = picture;
    }
}

// The cause of the one red step of #1938, on purpose: two saves that only differ in the minute of their files.
TEST_CASE("classic screens: the GAME menu names the minute a save was written (needs MOO2_LBX_DIR)",
          "[app][mode][classic][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_SPEECH_SAVE");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_SPEECH_SAVE is not set");
    }
    const Rules rules = game_rules();
    const fs::path root = test::unique_root("openmoo2-classic-minute");
    fs::remove_all(root);
    const Files files = write_both(data, content::from_utf8(file), rules, root);
    Program classic(data, files.classic, rules, root / "c-saves");
    Program remake(data, files.remake, rules, root / "r-saves");
    for (Program* p : {&classic, &remake}) {
        p->start();
        to_map(*p);
        REQUIRE(app::save_to_slot(p->session, 1, "one").empty());
    }
    const auto look_at_the_list = [&] {
        for (Program* p : {&classic, &remake}) {
            p->start();
            to_map(*p);
            p->press('g');
            p->click({336, 84});  // LOAD
        }
        return compare(classic, remake, {320, 240});
    };
    stamp_saves(classic);
    stamp_saves(remake, fixed_time() + std::chrono::minutes{1});
    const Difference found = look_at_the_list();
    INFO(found.why);
    CHECK(found.why.find("another picture of game-menu") != std::string::npos);
    CHECK(found.why.find(" dots differ, from ") != std::string::npos);
    stamp_saves(remake);
    CHECK(look_at_the_list().why == "");
}

TEST_CASE("classic screens: the same with several people at one computer (needs MOO2_LBX_DIR)",
          "[app][mode][classic][hotseat][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_HOTSEAT_BATTLE_SAVE");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_BATTLE_SAVE is not set");
    }
    // The first one in the list who has not ended the turn sits down.
    const auto sit = [](Program& p) {
        p.run(kLongest);
        if (p.stack->top()->name() == "next-player") {
            const std::vector<ui::SeatRow> rows = dynamic_cast<const ui::NextPlayerScreen&>(*p.stack->top()).rows();
            const auto at = std::ranges::find(rows, false, &ui::SeatRow::done);
            REQUIRE(at != rows.end());
            const int top = (480 - 81 - 36 * static_cast<int>(rows.size()) - 38) / 2;
            p.click({250, top + 78 + 36 * static_cast<int>(at - rows.begin())});
        }
        to_map(p);
    };
    std::vector<Window> windows{{"next player", [](Program& p) { p.run(kLongest); }, "next-player"}};
    std::ranges::move(windows_of_map(sit), std::back_inserter(windows));
    walk_through(data, content::from_utf8(file), windows, "openmoo2-classic-screens-seats");
}

TEST_CASE("classic screens: the word to a fallen player waits for the Remake (needs MOO2_LBX_DIR)",
          "[app][mode][classic][hotseat][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_HOTSEAT_BATTLE_SAVE");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_BATTLE_SAVE is not set");
    }
    const Rules rules = game_rules();
    const fs::path root = test::unique_root("openmoo2-classic-fallen");
    fs::remove_all(root);
    const Files files = write_both(data, content::from_utf8(file), rules, root);
    for (const bool one_left : {false, true}) {
        INFO((one_left ? "one person is left" : "several people"));
        // The Remake saved while the word was still waiting.
        Program first(data, files.remake, rules, root / "saves");
        first.start();
        app::Session& writer = first.session;
        const std::vector<save::Seat> seats = save::living_seats(*writer.save);
        REQUIRE(seats.size() > 1);
        const std::uint16_t lost = seats.back().empire;
        writer.seats = std::make_shared<app::SeatMemory>();
        writer.seats->fallen = {lost};
        writer.viewer = seats.front().empire;
        auto game = std::make_shared<save::SaveFile>(*writer.save);
        if (one_left) {
            constexpr std::size_t kEliminated = 0x24;
            for (std::size_t n = 1; n < seats.size(); ++n) {
                game->players[seats[n].empire].raw[kEliminated] = 1;
            }
            save::set_game_mode(*game, save::GameMode::single);
        }
        writer.save = game;
        const fs::path waiting = root / "waiting.omsave";
        REQUIRE(app::write_game_save(writer, *writer.save, waiting).empty());
        // Classic says nothing, and its save still has the name.
        Program classic(data, waiting, rules, root / "saves");
        classic.start();
        classic.run(kLongest);
        CHECK(classic.stack->top()->name() != "hand-over");
        if (!one_left) {
            REQUIRE(classic.stack->top()->name() == "next-player");
            REQUIRE(app::take_seat(classic.session, writer.viewer, "test"));
        }
        const fs::path again = root / "again.omsave";
        REQUIRE(app::write_game_save(classic.session, *classic.session.save, again).empty());
        // The Remake tells it, once.
        Program remake(data, again, rules, root / "saves");
        remake.session.program_mode = save::SidecarMode::modern;
        remake.start();
        CHECK(remake.stack->top()->name() == "hand-over");
        remake.run(2 * kLongest);
        remake.click({320, 240});
        REQUIRE(remake.session.seats);
        CHECK(remake.session.seats->fallen.empty());
        if (one_left) {
            // The other one plays on; his news was collected with the turn and does not come once more.
            CHECK(remake.stack->top()->name() != "hand-over");
            CHECK(save::news_shown(*remake.session.save, writer.viewer));
            CHECK(remake.session.pending_news.empty());
        }
    }
}
