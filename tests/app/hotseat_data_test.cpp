// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the screens of a game of several humans at one computer with DOSBox captures of the original
// (docs/re/hotseat.md "Verification"; needs the player's own data, owner's PC only). Runs when MOO2_LBX_DIR names the
// data folder and OPENMOO2_HOTSEAT_CASES a local text file:
//
//   seed <n>                                  the galaxy seed of the games started from here on
//   case <capture.png> menu|<save.GAM> [step]...
//
// `menu` starts at the main menu, a save where the program is after loading it. Steps: `click:x,y`, `down:x,y` (the
// button stays down), `move:x,y`, `k:X` a key (a character, or esc enter back del left right), `text:ABC` types over
// the name of the ruler, `tick:N`, `region:x,y,w,h`, `ignore:x,y,w,h` (the capture's pointer), `phase:N` (the
// hologram of an audience runs on a clock of the original that a capture cannot be started with: up to N more ticks are
// tried at the end, every third one, because a picture of the hologram stays for six at least, and the case holds when
// the picture equals the capture at one of them), `skip:N` the game's
// generator makes N steps (what the original drew before by itself; the wording of an answer depends on it).
// `save:<file.GAM>` at the end compares the game with a save the original wrote at that moment, every byte but those of
// save_differences.hpp and of `free:0xFROM[-0xTO]`; the capture may then be `-` (no picture).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/rng.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "save_differences.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// Parses numbers and rectangles of the case file.
std::vector<int> numbers(const std::string& text) {
    std::stringstream in(text);
    std::vector<int> out;
    for (std::string part; std::getline(in, part, ',');) {
        out.push_back(std::stoi(part));
    }
    return out;
}
render::Rect rect(const std::string& text) {
    const auto v = numbers(text);
    REQUIRE(v.size() == 4);
    return {v[0], v[1], v[2], v[3]};
}

// Input events for the screen under test.
ui::InputEvent key(const std::string& name) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    const std::pair<std::string_view, ui::Key> names[] = {{"esc", ui::Key::escape},     {"enter", ui::Key::enter},
                                                          {"back", ui::Key::backspace}, {"del", ui::Key::del},
                                                          {"left", ui::Key::left},      {"right", ui::Key::right}};
    for (const auto& [n, k] : names) {
        if (n == name) {
            e.key = k;
            return e;
        }
    }
    REQUIRE(name.size() == 1);
    e.key = ui::Key::character;
    e.shift = name[0] >= 'A' && name[0] <= 'Z';
    e.character = e.shift ? static_cast<char>(name[0] - 'A' + 'a') : name[0];
    return e;
}

constexpr int kScreenTicks = 60;  // longer than every fade

// Plays one scripted step of a case into the screen stack.
void run_step(ui::ScreenStack& stack, const std::string& step) {
    const std::string value = step.substr(step.find(':') + 1);
    const auto ticks = [&stack](int n) {
        for (; n > 0; --n) {
            stack.tick();
        }
    };
    if (step.starts_with("k:")) {
        stack.handle(key(value));
        ticks(kScreenTicks);
    } else if (step.starts_with("text:")) {
        for (int n = 0; n < 20; ++n) {
            stack.handle(key("back"));
        }
        for (const char c : value) {
            stack.handle(key(std::string{c}));
        }
    } else if (step.starts_with("tick:")) {
        ticks(std::stoi(value));
    } else {
        const auto at = numbers(value);
        REQUIRE(at.size() == 2);
        ui::InputEvent e;
        e.pos = {at[0], at[1]};
        e.type = ui::InputEvent::Type::mouse_move;
        stack.handle(e);
        if (step.starts_with("move:")) {
            return;
        }
        e.button = ui::MouseButton::left;
        e.type = ui::InputEvent::Type::mouse_down;
        stack.handle(e);
        if (step.starts_with("click:")) {
            e.type = ui::InputEvent::Type::mouse_up;
            stack.handle(e);
            ticks(kScreenTicks);
        }
    }
}

}  // namespace

TEST_CASE("hotseat: the screens equal DOSBox captures of the original (needs MOO2_LBX_DIR)", "[app][hotseat][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_HOTSEAT_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_CASES is not set");
    }
    const std::string dump = content::environment_variable("OPENMOO2_HOTSEAT_DUMP");  // folder for the own pictures
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto shared_rules = std::make_shared<content::GameRules>(std::move(*rules));
    std::uint32_t seed = 1;
    int checked = 0;
    for (std::string line; std::getline(cases, line);) {
        std::stringstream words(line);
        std::string word;
        words >> word;
        if (word.empty() || word[0] == '#') {
            continue;
        }
        if (word == "seed") {
            words >> seed;
            continue;
        }
        REQUIRE(word == "case");
        std::string capture, start;
        words >> capture >> start;
        INFO(line);
        app::Options options;
        options.data_dir = dir;
        options.seed = seed;
        app::Session session;
        session.rules = shared_rules;
        session.game_mode = save::SidecarMode::classic;
        session.program_mode = save::SidecarMode::classic;
        session.last_rules_classic = std::vector<std::string>{};
        if (start != "menu") {
            options.load = start;
        }
        auto first_screen =
            start == "menu" ? app::open_main_menu(options, session) : app::open_galaxy_map(options, session);
        INFO((first_screen ? std::string{} : first_screen.error()));
        REQUIRE(first_screen.has_value());
        ui::ScreenStack stack;
        stack.push(std::move(*first_screen));
        render::Rect region{0, 0, 640, 480};
        std::vector<render::Rect> ignore;
        int phase = 0;
        std::vector<save_test::Range> free_bytes;
        std::string saved;
        while (words >> word) {
            if (word.starts_with("phase:")) {
                phase = std::stoi(word.substr(6));
            } else if (word.starts_with("save:")) {
                saved = word.substr(5);
            } else if (word.starts_with("free:")) {
                free_bytes.push_back(save_test::free_range(word.substr(5)));
            } else if (word.starts_with("skip:")) {
                auto next = std::make_shared<save::SaveFile>(*session.save);
                sim::Rng rng(next->header.rng_seed);
                for (int k = std::stoi(word.substr(5)); k > 0; --k) {
                    (void)rng.next_raw();
                }
                next->header.rng_seed = rng.seed();
                session.save = std::move(next);
            } else if (word.starts_with("region:")) {
                region = rect(word.substr(7));
            } else if (word.starts_with("ignore:")) {
                ignore.push_back(rect(word.substr(7)));
            } else {
                run_step(stack, word);
            }
        }
        if (!saved.empty()) {
            const auto want = save::read_save_file(content::from_utf8(saved));
            REQUIRE(want.has_value());
            const auto ours = save::serialize_save(*session.save);
            const auto theirs = save::serialize_save(*want);
            REQUIRE(ours.has_value());
            REQUIRE(theirs.has_value());
            CHECK(save_test::differences(*ours, *theirs, free_bytes) == "");
            ++checked;
        }
        if (capture == "-") {
            REQUIRE_FALSE(saved.empty());
            continue;
        }
        ui::Surface surface;
        std::ifstream cap(content::from_utf8(capture), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        int differ = 0;
        render::Point first{640, 480};
        render::Point last{-1, -1};
        std::vector<std::uint8_t> own, best_own;
        int best = -1;
        int best_phase = 0;
        constexpr int kPhaseStep = 3;
        for (int at_phase = 0; at_phase <= phase; at_phase += kPhaseStep) {
            for (int k = 0; at_phase > 0 && k < kPhaseStep; ++k) {
                stack.tick();
            }
            stack.draw(surface);
            differ = 0;
            first = {640, 480};
            last = {-1, -1};
            own.clear();
            const formats::Palette pal = surface.rgb_palette();
            for (std::int32_t y = 0; y < 480; ++y) {
                for (std::int32_t x = 0; x < 640; ++x) {
                    const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                    own.insert(own.end(), {c.r, c.g, c.b});
                    const bool skip =
                        !region.contains({x, y}) ||
                        std::ranges::any_of(ignore, [&](const render::Rect& r) { return r.contains({x, y}); });
                    const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                    if (!skip && (png->rgb[at] != c.r || png->rgb[at + 1] != c.g || png->rgb[at + 2] != c.b)) {
                        first = {std::min(first.x, x), std::min(first.y, y)};
                        last = {std::max(last.x, x), std::max(last.y, y)};
                        ++differ;
                    }
                }
            }
            if (best < 0 || differ < best) {
                best = differ;
                best_phase = at_phase;
                best_own = own;
            }
            if (differ == 0) {
                break;
            }
        }
        if (!dump.empty()) {
            const std::vector<std::uint8_t> out = formats::encode_png_rgb(640, 480, best_own);
            std::ofstream(content::from_utf8(dump) / fs::path(content::from_utf8(capture)).filename(), std::ios::binary)
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                .write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
            if (phase > 0) {  // for the case line: `tick:` with this number makes the search short
                std::ofstream(content::from_utf8(dump) / "phases.txt", std::ios::app)
                    << fs::path(content::from_utf8(capture)).stem().string() << ' ' << best_phase << ' ' << best
                    << '\n';
            }
        }
        INFO("screen " << stack.top()->name() << ": " << differ << " differ in " << first.x << "," << first.y << " .. "
                       << last.x << "," << last.y << " (best " << best << " at phase " << best_phase << ")");
        CHECK(differ == 0);
        ++checked;
    }
    CHECK(checked > 0);
}

TEST_CASE("hotseat: the Remake calls a human to his battle and hides the game of the others (needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string save = content::environment_variable("OPENMOO2_HOTSEAT_BATTLE_SAVE");
    if (dir.empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_BATTLE_SAVE is not set");
    }
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    app::Options options;
    options.data_dir = dir;
    options.load = save;  // the fleets of the humans 0 and 1 stand at one star, human 1 will be asked
    app::Session session;
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    session.game_mode = save::SidecarMode::modern;
    session.program_mode = save::SidecarMode::modern;
    auto screen = app::open_galaxy_map(options, session);
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen.has_value());
    ui::ScreenStack stack;
    stack.push(std::move(*screen));
    const auto shown = [&stack] { return std::string{stack.top()->name()}; };
    const auto rows = [&stack] {
        const auto* next = dynamic_cast<const ui::NextPlayerScreen*>(stack.top());
        REQUIRE(next != nullptr);
        return next->rows();
    };
    REQUIRE(shown() == "next-player");
    for (const ui::SeatRow& row : rows()) {
        CHECK(row.text.find_first_of("0123456789") == std::string::npos);  // no score of another empire
    }
    // Human 1 looks at his map somewhere else and ends his turn.
    run_step(stack, "click:250,258");
    REQUIRE(shown() == "galaxy-map");
    CHECK(session.viewer == 1);
    session.map_camera.scale = 10;
    session.fleet_filters.combat = false;
    session.last_destination = 3;
    run_step(stack, "click:576,455");
    REQUIRE(shown() == "next-player");
    CHECK(session.map_camera.scale == 0);  // nothing of him stays while nobody has sat down
    CHECK(session.fleet_filters.combat);
    CHECK_FALSE(session.last_destination.has_value());
    CHECK(rows()[1].done);
    run_step(stack, "click:250,258");  // he cannot come back
    REQUIRE(shown() == "next-player");
    run_step(stack, "click:250,222");
    REQUIRE(shown() == "galaxy-map");
    CHECK(session.viewer == 0);
    CHECK(session.map_camera.scale == 0);
    // Human 0 ends the turn; the battle asks human 1, who is not at the computer.
    run_step(stack, "click:576,455");
    REQUIRE(shown() == "hand-over");
    run_step(stack, "click:320,300");
    REQUIRE(shown() == "battle-target");
    run_step(stack, "click:174,352");
    REQUIRE(shown() == "battle-attacked");
    run_step(stack, "click:320,300");
    REQUIRE(shown() == "combat-report");
    run_step(stack, "click:320,300");
    REQUIRE(shown() == "next-player");
    CHECK_FALSE(rows()[0].done);
    // Human 1 finds his own map again.
    run_step(stack, "click:250,258");
    CHECK(session.viewer == 1);
    CHECK(session.map_camera.scale == 10);
    CHECK_FALSE(session.fleet_filters.combat);
    CHECK(session.last_destination == 3);
}

// The battle asks for a target, but the pictures of the dialog are not there: nobody decides for the player (#541).
TEST_CASE("hotseat: the Remake gives a turn up whose question cannot be shown (needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string save = content::environment_variable("OPENMOO2_HOTSEAT_BATTLE_SAVE");
    if (dir.empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_BATTLE_SAVE is not set");
    }
    constexpr std::string_view kDialog = "CONFIRM.LBX";
    const fs::path source = content::from_utf8(dir);
    const fs::path data = test::unique_root("safe-battle-data", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    fs::create_directories(data);
    for (const auto& file : fs::directory_iterator(source)) {
        const std::string name = content::to_upper_ascii(content::to_utf8(file.path().filename()));
        constexpr std::uintmax_t kLargest = 8U << 20U;  // no videos and music
        if (file.is_regular_file() && name.ends_with(".LBX") && name != kDialog && file.file_size() <= kLargest) {
            fs::copy_file(file.path(), data / name);
        }
    }
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    app::Options options;
    options.data_dir = content::to_utf8(data);
    options.load = save;
    app::Session session;
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    session.game_mode = save::SidecarMode::modern;
    session.program_mode = save::SidecarMode::modern;
    auto screen = app::open_galaxy_map(options, session);
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen.has_value());
    ui::ScreenStack stack;
    stack.push(std::move(*screen));
    const auto shown = [&stack] { return std::string{stack.top()->name()}; };
    const auto game = [&session] {
        auto bytes = save::serialize_save(*session.save);
        REQUIRE(bytes.has_value());
        return *bytes;
    };
    run_step(stack, "click:250,258");  // human 1 ends his turn, then human 0
    REQUIRE(shown() == "galaxy-map");
    run_step(stack, "click:576,455");
    run_step(stack, "click:250,222");
    REQUIRE(shown() == "galaxy-map");
    const save::Bytes before = game();
    run_step(stack, "click:576,455");
    REQUIRE(shown() == "hand-over");
    run_step(stack, "click:320,300");
    REQUIRE(shown() == "hand-over");  // human 1 sits there: the console calls human 0 back to his map
    run_step(stack, "click:320,300");
    CHECK(shown() == "galaxy-map");
    CHECK(session.viewer == 0);
    CHECK_FALSE(session.turn);
    CHECK(session.data_notice.find(kDialog) != std::string::npos);
    CHECK(save_test::differences(game(), before, {}) == "");
    // The file is back: the same button asks for the target now.
    session.data_notice.clear();
    fs::copy_file(source / kDialog, data / kDialog);
    run_step(stack, "click:576,455");
    REQUIRE(shown() == "hand-over");
    run_step(stack, "click:320,300");
    CHECK(shown() == "battle-target");
    CHECK(session.data_notice.empty());
}
