// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the research box with DOSBox captures of the original (needs the player's own data and
// saves, owner's PC only; docs/re/research-screen.md). Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_RESEARCH_CASES a local text file with one case per line:
//
//   <save.GAM> <capture.png> [advisor] [hover=<slot>,<line>] [cancel] [header=<slot>]
//       [list=<slot>,<page>] [entry=<group>,<entry>] [pressed=<1 up, 2 down, 3 return>] [help=x,y] [ignore=x,y,w,h]...
//
// `advisor` = the dialog of the start of a turn, `cancel` / `header` = held buttons, `list` = the open field list of a
// header with the entry under the pointer and its held button.
// `help` = the help box a right click at that place opens, over the box or its list (page 0).
// The box is drawn over a blank screen with the map's base palette and every pixel it writes inside the box rectangle
// is compared with the capture: texts, pictures, hover highlight. Not compared: the palette index 0xEF (the original
// pulses that colour) and the `ignore` rectangles (the mouse pointer, which is part of the capture).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "diff_dump.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/ui/research_screen.hpp"

using namespace openmoo2;

namespace {
constexpr std::uint8_t kSentinel = 0xFF;
}

TEST_CASE("research box: the screen equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][research][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_RESEARCH_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_RESEARCH_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    auto rules = content::load_game_rules(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    auto base = assets.font_palette(0);
    REQUIRE(base);
    auto frame = assets.picture("BUFFER0.LBX", 0);
    REQUIRE(frame);
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string save_path;
        std::string capture_path;
        words >> save_path >> capture_path;
        std::vector<render::Rect> ignore;
        std::optional<std::pair<std::size_t, std::size_t>> hover;
        ui::ResearchBoxState box_state;
        ui::ResearchMode mode = ui::ResearchMode::box;
        std::optional<render::Point> help;
        std::string word;
        while (words >> word) {
            std::vector<int> v;
            const auto numbers = [&](std::size_t from) {
                std::stringstream n(word.substr(from));
                std::string part;
                v.clear();
                while (std::getline(n, part, ',')) {
                    v.push_back(std::stoi(part));
                }
            };
            if (word.rfind("ignore=", 0) == 0) {
                numbers(7);
                REQUIRE(v.size() == 4);
                ignore.push_back({v[0], v[1], v[2], v[3]});
            } else if (word.rfind("help=", 0) == 0) {
                numbers(5);
                REQUIRE(v.size() == 2);
                help = {v[0], v[1]};
            } else if (word == "advisor") {
                mode = ui::ResearchMode::advisor;
            } else if (word == "cancel") {
                box_state.cancel_pressed = true;
            } else if (word.rfind("header=", 0) == 0) {
                box_state.header_pressed = static_cast<std::size_t>(std::stoi(word.substr(7)));
            } else if (word.rfind("list=", 0) == 0) {
                numbers(5);
                REQUIRE(v.size() == 2);
                box_state.list = ui::ResearchListState{.slot = static_cast<std::size_t>(v[0]),
                                                       .page = static_cast<std::size_t>(v[1])};
                box_state.header_pressed = box_state.list->slot;
            } else if (word.rfind("entry=", 0) == 0) {
                numbers(6);
                REQUIRE(v.size() == 2);
                REQUIRE(box_state.list);
                box_state.list->hover = {static_cast<std::size_t>(v[0]), static_cast<std::size_t>(v[1])};
            } else if (word.rfind("pressed=", 0) == 0) {
                REQUIRE(box_state.list);
                box_state.list->pressed = static_cast<ui::ResearchListState::Part>(std::stoi(word.substr(8)));
            } else {
                REQUIRE(word.rfind("hover=", 0) == 0);
                numbers(6);
                REQUIRE(v.size() == 2);
                hover = {static_cast<std::size_t>(v[0]), static_cast<std::size_t>(v[1])};
            }
        }
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        auto state = save::to_research_state(*save, save_path);
        REQUIRE(state);
        auto view = sim::research_box_view(*state, static_cast<int>(block->current_player), rules->research,
                                           mode == ui::ResearchMode::box);
        REQUIRE(view);
        const int race = state->players.u8(static_cast<int>(block->current_player), 0x25);
        auto art = mode == ui::ResearchMode::advisor ? ui::load_research_advisor_art(assets, *view, race)
                                                     : ui::load_research_box_art(assets, *view);
        REQUIRE(art);
        ui::Surface surface;
        surface.set_palette((*base)->colours);
        if ((*frame)->palette) {
            surface.apply(*(*frame)->palette);
        }
        surface.pixels().fill(kSentinel);
        if (hover) {
            box_state.slot = hover->first;
            box_state.line[hover->first] = hover->second;
        }
        if (help) {
            ui::ResearchBoxScreen screen(*art, *view);
            const auto mouse = [&](ui::InputEvent::Type type, ui::MouseButton button, render::Point at) {
                ui::InputEvent e;
                e.type = type;
                e.button = button;
                e.pos = at;
                return screen.handle(e);
            };
            if (box_state.list) {
                const render::Point header = ui::research_slot_origin(mode, box_state.list->slot);
                for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                    static_cast<void>(mouse(type, ui::MouseButton::left, {header.x + 20, header.y + 5}));
                }
            }
            const ui::Transition opened = mouse(ui::InputEvent::Type::mouse_down, ui::MouseButton::right, *help);
            REQUIRE(opened.next);
            screen.draw(surface);
            opened.next->draw(surface);
        } else {
            ui::draw_research_box(surface, **art, box_state);
        }
        const formats::Palette pal = surface.rgb_palette();
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        int equal = 0;
        int differ = 0;
        render::Point first{-1, -1};
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                const std::uint8_t index = surface.pixels().at({x, y});
                bool skip = index == kSentinel || ((hover || help) && index == ui::research_highlight_colour(mode));
                for (const render::Rect& r : ignore) {
                    skip = skip || r.contains({x, y});
                }
                if (skip) {
                    continue;
                }
                const formats::Rgb c = pal.colors[index];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                if (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) {
                    ++equal;
                } else {
                    if (differ == 0) {
                        first = {x, y};
                    }
                    ++differ;
                }
            }
        }
        test::dump_screen_case(capture_path, surface, pal, *png);
        INFO(save_path << " vs " << capture_path << ": " << equal << " equal, " << differ << " differ (first at "
                       << first.x << "," << first.y << ")");
        CHECK(differ == 0);
        CHECK(equal > 200000);
        WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ");
        ++checked;
    }
    CHECK(checked > 0);
}
