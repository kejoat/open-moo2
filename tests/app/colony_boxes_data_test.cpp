// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the running colony screen and its boxes with DOSBox captures of the original (issues #245
// and #264; needs the player's own data and saves, owner's PC only; docs/re/colony-screen.md). Runs when MOO2_LBX_DIR
// names the data folder and OPENMOO2_COLONY_BOX_CASES a local text file:
//
//   case <save.GAM> <colony> <capture.png> [step]...
//
// The colony's number opens its screen, "list" the colonies list in its place, "planets" the planets list, "messages"
// the turn summary of the information screen (#1000, #1013). The game has no repairs switched on.
// Steps: `click:x,y`, `rclick:x,y`, `move:x,y`, `k:X` a key (a character, esc or enter), `lang:NAME` (the game folder
// next to MOO2_LBX_DIR's), `ignore:x,y,w,h`. The whole 640 x 480 picture is compared, but not the 25 x 24 pixels at the
// pointer. The marks of the screen flash: the steps are done again at another time while the picture differs. The small
// map of the planets list has 120 looks, one of them has to be equal; under a box the map is not compared.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../ui/diff_dump.hpp"
#include "../ui/speed_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// Blends are rounded to the next palette colour, not always the same one as in the original.
constexpr int kTolerance = 5;
// The flashing repeats within 3 seconds: every half second first, then the times between.
constexpr int kRoundPhases = 6;
constexpr int kPhases = 3 * kRoundPhases;
constexpr int kPhaseTicks = ui::ScreenStack::kTicksPerSecond / 2;
constexpr int kRoundTicks = kPhaseTicks / 3;
// The looks of the planets list's small map: the route line, the glow of the letters, the scanned star.
constexpr int kListLooks = 8 * 3 * 5;

// `count` comma separated numbers.
std::vector<int> numbers(const std::string& text, std::size_t count) {
    std::stringstream in(text);
    std::vector<int> out;
    for (std::string part; std::getline(in, part, ',');) {
        out.push_back(std::stoi(part));
    }
    REQUIRE(out.size() == count);
    return out;
}

// One line of the case file.
struct Case {
    std::string save{};
    std::string screen{};
    std::string capture{};
    std::vector<std::string> steps{};
    std::vector<render::Rect> ignore{};
    std::string language{};
};

// Does a step; `pointer` follows the mouse.
void run_step(ui::ScreenStack& stack, const std::string& step, render::Point& pointer) {
    const std::string name = step.substr(0, step.find(':'));
    const std::string value = step.substr(step.find(':') + 1);
    ui::InputEvent e;
    if (name == "k") {
        e.type = ui::InputEvent::Type::key_down;
        e.key = value == "esc" ? ui::Key::escape : (value == "enter" ? ui::Key::enter : ui::Key::character);
        e.character = value.size() > 1 ? '\0' : value.at(0);
        // Enter as somebody presses it who has seen the window (#1420).
        for (int n = 0; e.key == ui::Key::enter && n < ui::kMarkRestTicks; ++n) {
            stack.tick();
        }
        stack.handle(e);
        return;
    }
    const auto at = numbers(value, 2);
    pointer = {at[0], at[1]};
    e.pos = pointer;
    e.type = ui::InputEvent::Type::mouse_move;
    stack.handle(e);
    if (name == "move") {
        return;
    }
    REQUIRE((name == "click" || name == "rclick"));
    e.button = name == "rclick" ? ui::MouseButton::right : ui::MouseButton::left;
    e.type = ui::InputEvent::Type::mouse_down;
    stack.handle(e);
    e.type = ui::InputEvent::Type::mouse_up;
    stack.handle(e);
}

// The screen a case names.
Expected<std::unique_ptr<ui::Screen>, std::string> open_named(app::Session& session, const std::string& name) {
    if (name == "list") {
        return app::open_colonies_list(session);
    }
    if (name == "planets") {
        return app::open_planets_list(session);
    }
    if (name == "messages") {
        return app::open_info_screen(session, static_cast<int>(ui::InfoPage::summary));
    }
    return app::open_colony_screen(session, static_cast<std::uint16_t>(std::stoul(name)));
}

// Pixels that differ at `phase` of the clock.
int differing(const Case& c, const std::shared_ptr<const content::GameRules>& rules, const std::string& dir,
              const formats::RgbImage& png, int phase, std::string& where) {
    app::Options options;
    options.data_dir = dir;
    options.load = c.save;
    app::Session session;
    session.rules = rules;
    session.game_mode = save::SidecarMode::classic;
    session.program_mode = save::SidecarMode::classic;
    auto map = app::open_galaxy_map(options, session);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    auto screen = open_named(session, c.screen);
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen.has_value());
    ui::ScreenStack stack;
    stack.set_help_opener([&session](std::size_t record, ui::HelpLook look) {
        return ui::open_help_window(*session.assets, record, look);
    });
    stack.push(std::move(*map));
    stack.push(std::move(*screen));
    ui::Surface surface;
    for (int n = 1 + phase * kPhaseTicks + phase / kRoundPhases * kRoundTicks; n > 0; --n) {
        stack.tick();
    }
    stack.draw(surface);
    speed_test::expect_stack_is_still(stack, surface);
    render::Point pointer{-99, -99};
    for (const std::string& step : c.steps) {
        run_step(stack, step, pointer);
        stack.draw(surface);
        speed_test::expect_stack_is_still(stack, surface);
        stack.tick();
    }
    stack.draw(surface);
    speed_test::expect_stack_is_still(stack, surface);
    const formats::Palette pal = surface.rgb_palette();
    std::vector<render::Rect> ignore = c.ignore;
    ignore.push_back({pointer.x - 1, pointer.y, 25, 24});
    const auto count = [&] {
        int differ = 0;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                const formats::Rgb ours = pal.colors[surface.pixels().at({x, y})];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                const auto near = [](std::uint8_t a, std::uint8_t b) {
                    return std::max(a, b) - std::min(a, b) <= kTolerance;
                };
                if ((near(png.rgb[at], ours.r) && near(png.rgb[at + 1], ours.g) && near(png.rgb[at + 2], ours.b)) ||
                    std::ranges::any_of(ignore, [&](const render::Rect& r) { return r.contains({x, y}); })) {
                    continue;
                }
                if (differ++ == 0) {
                    where = std::format("{},{}", x, y);
                }
            }
        }
        return differ;
    };
    int differ = count();
    if (const auto* list = dynamic_cast<const ui::PlanetsListScreen*>(stack.top())) {
        for (int look = 0; differ != 0 && look < kListLooks; ++look) {
            ui::PlanetsListState state = list->state();
            state.route_phase = look % 8;
            state.letter_phase = 2 * (look / 8 % 3) - 1;
            state.star_frame = static_cast<std::size_t>(look / 24);
            ui::draw_planets_list(surface, list->art(), list->view(), state);
            differ = std::min(differ, count());
        }
    } else if (c.screen == "planets") {
        ignore.push_back(ui::kPlanetMapBox);
        differ = count();
    }
    if (differ != 0 && phase == 0) {
        test::dump_screen_case(c.capture, surface, pal, png);
    }
    return differ;
}

}  // namespace

TEST_CASE("colony boxes: the screen equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[app][colony][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_COLONY_BOX_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_COLONY_BOX_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto shared_rules = std::make_shared<content::GameRules>(std::move(*rules));
    int checked = 0;
    for (std::string line; std::getline(cases, line);) {
        std::stringstream words(line);
        std::string word;
        words >> word;
        if (word.empty() || word[0] == '#') {
            continue;
        }
        REQUIRE(word == "case");
        Case c;
        words >> c.save >> c.screen >> c.capture;
        while (words >> word) {
            if (word.starts_with("ignore:")) {
                const auto r = numbers(word.substr(7), 4);
                c.ignore.push_back({r[0], r[1], r[2], r[3]});
            } else if (word.starts_with("lang:")) {
                c.language = word.substr(5);
            } else {
                c.steps.push_back(word);
            }
        }
        INFO(line);
        std::ifstream cap(content::from_utf8(c.capture), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        const std::string data =
            c.language.empty()
                ? dir
                : content::to_utf8(content::from_utf8(dir).parent_path() / content::from_utf8(c.language));
        int fewest = 640 * 480;
        std::string where;
        const int phases = c.screen == "planets" ? 1 : kPhases;  // the list has its looks instead
        for (int phase = 0; phase < phases && fewest != 0; ++phase) {
            std::string first;
            if (const int differ = differing(c, shared_rules, data, *png, phase, first); differ < fewest) {
                fewest = differ;
                where = first;
            }
        }
        INFO(fewest << " pixels differ, first at " << where);
        CHECK(fewest == 0);
        ++checked;
    }
    CHECK(checked > 0);
}
