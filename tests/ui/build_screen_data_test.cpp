// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the build screen and the notice / question boxes with DOSBox captures of the original
// (needs the player's own data and saves, owner's PC only; docs/re/build-screen.md "Verification"). Runs when
// MOO2_LBX_DIR names the data folder and OPENMOO2_BUILD_CASES a local text file with one case per line:
//
//   screen <save.GAM> <colony slot> <capture.png> [queue=a,b,...] [hover=code] [auto=1] [ignore=x,y,w,h]...
//   confirm <save.GAM> <colony slot> <capture.png> queue=a,b,... [ignore=...]...
//   notice <save.GAM> <colony slot> <capture.png> missing=<BC> [ignore=...]...
//   colonise <save.GAM> <colony slot> <capture.png> rtext=<R string number> planet=<name, _ for blanks> [ignore=...]...
//   refit1 <save.GAM> <colony slot> <capture.png> [first=n] [hover=ship index] [ignore=...]...   (REFIT popup 1)
//   refit2 <save.GAM> <colony slot> <capture.png> ship=<ship index> [hover=row] [ignore=...]...   (REFIT popup 2)
//   play <save.GAM> <colony slot> <capture.png> <events> [frames=n] [from=list] [ignore=...]...
//   clicks <save.GAM> <colony slot> <expected command text> <x,y;x,y;...>
//
// The `play` case opens the screen, plays the events into it and compares the whole picture with the pointer on it.
// Events, separated by ';': x,y = a click, m:x,y = the pointer moves, d:x,y / u:x,y = the left button goes down / up,
// r:x,y = right click, esc = the key, k:c = the key of a letter. `frames` = the picture may be one of the next n ticks
// (a pulsing outline); `from=list` = opened from the colonies list, not from the colony screen.
//
// The `clicks` case plays the clicks into the build screen (the question of OK is answered YES) and compares the
// command it sends with the one the original's saved result equals (commands_parity_test.cpp, docs/design/commands.md).

// `queue=` is the working copy shown (the colony's own queue otherwise), `hover=` the item under the pointer. The
// `confirm` case draws the build screen with that queue and the question of the original's OK (E string 0x3B) over it;
// the `notice` case draws the colonies list and the refusal notice of BUY (E string 0x234 with the missing BC) over it.
// Pixels are compared one by one; `ignore` rectangles hold what the remake does not draw yet. Set OPENMOO2_BUILD_DUMP
// to a folder to get the remake's pictures as PNG files.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "held_walk.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/build_screen.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/refit_popup.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// True when the pixel lies in one of the ignored rectangles.
bool inside(const std::vector<render::Rect>& rects, render::Point p) {
    for (const render::Rect& r : rects) {
        if (r.contains(p)) {
            return true;
        }
    }
    return false;
}

// A comma separated list of numbers.
std::vector<std::int16_t> numbers_of(const std::string& text) {
    std::vector<std::int16_t> out;
    std::stringstream in(text);
    std::string part;
    while (std::getline(in, part, ',')) {
        out.push_back(static_cast<std::int16_t>(std::stoi(part)));
    }
    return out;
}

// Result of a picture comparison: equal and differing pixels, and where they differ.
struct Compare {
    int equal = 0;
    int differ = 0;
    std::map<std::pair<int, int>, int> cells{};  // 32 x 32 cells with differing pixels
};

// Compares our screen with a capture, outside the ignored rectangles.
Compare compare(const ui::Surface& surface, const formats::RgbImage& png, const std::vector<render::Rect>& ignore,
                const render::Rect* only, const std::vector<char>& skip) {
    Compare out;
    const formats::Palette pal = surface.rgb_palette();
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            if (inside(ignore, {x, y}) || (only != nullptr && !only->contains({x, y})) ||
                (!skip.empty() && skip[static_cast<std::size_t>(y) * 640U + static_cast<std::size_t>(x)] != 0)) {
                continue;
            }
            const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
            const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
            if (png.rgb[at] == c.r && png.rgb[at + 1] == c.g && png.rgb[at + 2] == c.b) {
                ++out.equal;
            } else {
                ++out.differ;
                ++out.cells[{x / 32, y / 32}];
            }
        }
    }
    return out;
}

// Plays the events of a `play` case; returns where the pointer is at the end.
render::Point play(ui::ScreenStack& stack, const std::string& events) {
    using Type = ui::InputEvent::Type;
    render::Point at{0, 0};
    const auto send = [&](Type type, ui::MouseButton button = ui::MouseButton::left) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.button = button;
        stack.handle(e);
        stack.tick();
    };
    std::stringstream list(events);
    std::string step;
    while (std::getline(list, step, ';')) {
        if (step == "esc") {
            ui::InputEvent e;
            e.type = Type::key_down;
            e.key = ui::Key::escape;
            stack.handle(e);
            stack.tick();
            continue;
        }
        if (step.starts_with("k:") && step.size() == 3) {
            ui::InputEvent e;
            e.type = Type::key_down;
            e.key = ui::Key::character;
            e.character = step[2];
            stack.handle(e);
            stack.tick();
            continue;
        }
        const char what = step.size() > 1 && step[1] == ':' ? step[0] : 'c';
        const auto v = numbers_of(what == 'c' ? step : step.substr(2));
        REQUIRE(v.size() == 2);
        at = {v[0], v[1]};
        send(Type::mouse_move);
        if (what == 'c' || what == 'd') {
            send(Type::mouse_down);
        }
        if (what == 'c' || what == 'u') {
            send(Type::mouse_up);
        }
        if (what == 'r') {
            send(Type::mouse_down, ui::MouseButton::right);
            send(Type::mouse_up, ui::MouseButton::right);
        }
        send(Type::mouse_move);
    }
    return at;
}

// Writes our picture to OPENMOO2_BUILD_DUMP, if that is set.
void dump(const ui::Surface& surface, const std::string& name) {
    const std::string dir = content::environment_variable("OPENMOO2_BUILD_DUMP");
    if (dir.empty()) {
        return;
    }
    const formats::Palette pal = surface.rgb_palette();
    std::vector<std::uint8_t> rgb;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
            rgb.insert(rgb.end(), {c.r, c.g, c.b});
        }
    }
    const auto bytes = formats::encode_png_rgb(640, 480, rgb);
    std::ofstream out(content::from_utf8(dir) / (name + ".png"), std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

}  // namespace

TEST_CASE("build screen and boxes: equal to DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][build][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_BUILD_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BUILD_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto rule_file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(rule_file.has_value());
    const auto rules = sim::TurnRules::from_rule_file(*rule_file);
    REQUIRE(rules.has_value());
    auto confirm_art = ui::load_confirm_box_art(assets);
    REQUIRE(confirm_art);
    auto notice_art = ui::load_notice_box_art(assets);
    REQUIRE(notice_art);
    auto fonts = assets.fonts();
    REQUIRE(fonts);
    auto e_strings = assets.e_strings();
    REQUIRE(e_strings);

    std::string line;
    int checked = 0;
    int index = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string kind;
        std::string save_path;
        unsigned colony = 0;
        std::string capture_path;
        words >> kind >> save_path >> colony;
        if (kind == "clicks") {
            const std::string expected = line.substr(line.find('|') + 1, line.rfind('|') - line.find('|') - 1);
            const std::string clicks = line.substr(line.rfind('|') + 1);
            auto save = save::read_save_file(content::from_utf8(save_path));
            REQUIRE(save);
            auto block = save::read_galaxy_block(*save, save_path);
            REQUIRE(block);
            auto view = save::to_build_screen_view(*save, *rules, block->current_player,
                                                   static_cast<std::uint16_t>(colony), save_path);
            REQUIRE(view);
            auto colony_view =
                save::to_colony_view(*save, static_cast<std::uint16_t>(colony), block->current_player, {}, save_path);
            REQUIRE(colony_view);
            auto art = ui::load_build_screen_art(assets, *colony_view, *view);
            REQUIRE(art);
            std::optional<sim::SetBuildQueue> sent;
            ui::BuildScreen screen(*view, *art, [&](const sim::SetBuildQueue& c) -> std::optional<std::size_t> {
                sent = c;
                return std::nullopt;
            });
            openmoo2::test::walk_held(screen);
            std::stringstream list(clicks);
            std::string pair;
            while (std::getline(list, pair, ';')) {
                if (pair.empty()) {
                    continue;
                }
                const auto v = numbers_of(pair);
                REQUIRE(v.size() == 2);
                ui::InputEvent e;
                e.type = ui::InputEvent::Type::mouse_down;
                e.pos = {v[0], v[1]};
                ui::Transition t = screen.handle(e);
                if (t.kind == ui::Transition::Kind::stay) {
                    e.type = ui::InputEvent::Type::mouse_up;  // the buttons act when they are let go
                    t = screen.handle(e);
                }
                if (t.kind == ui::Transition::Kind::push && t.next) {
                    // The question box: YES.
                    e.type = ui::InputEvent::Type::mouse_down;
                    e.pos = {260, 312};
                    const ui::Transition answer = t.next->handle(e);
                    CHECK(answer.kind == ui::Transition::Kind::pop);
                }
            }
            REQUIRE(sent.has_value());
            const sim::Command command{.player = block->current_player, .order = *sent};
            CHECK(sim::to_text(command) == expected);
            ++checked;
            continue;
        }
        words >> capture_path;
        std::vector<render::Rect> ignore;
        std::optional<std::vector<std::int16_t>> queue;
        std::optional<std::int32_t> hover;
        bool autobuild = false;
        std::int32_t missing = 0;
        std::size_t rtext = 0;
        std::string planet_name;
        std::optional<std::int16_t> committed;  // the colony's own first queue item (the "turns left" line)
        int frames = 1;
        bool from_list = false;
        std::string events;
        if (kind == "play") {
            words >> events;
        }
        std::size_t ship_index = 0;
        std::size_t first_ship_slot = 0;
        std::string word;
        while (words >> word) {
            if (word.rfind("queue=", 0) == 0) {
                queue = numbers_of(word.substr(6));
            } else if (word.rfind("hover=", 0) == 0) {
                hover = std::stoi(word.substr(6));
            } else if (word.rfind("frames=", 0) == 0) {
                frames = std::stoi(word.substr(7));
            } else if (word == "from=list") {
                from_list = true;
            } else if (word.rfind("auto=", 0) == 0) {
                autobuild = word.substr(5) == "1";
            } else if (word.rfind("committed=", 0) == 0) {
                committed = static_cast<std::int16_t>(std::stoi(word.substr(10)));
            } else if (word.rfind("ship=", 0) == 0) {
                ship_index = static_cast<std::size_t>(std::stoi(word.substr(5)));
            } else if (word.rfind("first=", 0) == 0) {
                first_ship_slot = static_cast<std::size_t>(std::stoi(word.substr(6)));
            } else if (word.rfind("rtext=", 0) == 0) {
                rtext = static_cast<std::size_t>(std::stoi(word.substr(6)));
            } else if (word.rfind("planet=", 0) == 0) {
                planet_name = word.substr(7);
                std::ranges::replace(planet_name, '_', ' ');
            } else if (word.rfind("missing=", 0) == 0) {
                missing = std::stoi(word.substr(8));
            } else {
                REQUIRE(word.rfind("ignore=", 0) == 0);
                const auto v = numbers_of(word.substr(7));
                REQUIRE(v.size() == 4);
                ignore.push_back({v[0], v[1], v[2], v[3]});
            }
        }
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);

        ui::Surface surface;
        std::optional<render::Rect> only;
        std::vector<char> skip;  // pixels to leave out (none now)
        if (kind == "colonise") {
            // The colonise / outpost question (docs/re/colonise-question.md) over a screen: the box's inside is
            // compared (its corners show the screen behind).
            auto r_strings = assets.r_strings();
            REQUIRE(r_strings);
            auto galaxy = save::to_game_state(*save, save_path);
            REQUIRE(galaxy);
            const sim::GalaxyView map_view = sim::galaxy_view(*galaxy, galaxy->current_player, {});
            auto map_art = ui::load_galaxy_map_art(assets, map_view);
            REQUIRE(map_art);
            ui::draw_galaxy_map(surface, **map_art, map_view,
                                ui::MapViewport::whole_galaxy(block->whole_galaxy_scale, block->zoom_cap),
                                ui::Parallax{});
            const std::string text = format_game_text(std::string{(*r_strings)->at(rtext).value()},
                                                      std::array<FormatArg, 1>{std::string_view{planet_name}});
            ui::draw_confirm_box(surface, **confirm_art, **fonts, text, ui::kQuestionTextBase);
            only = render::Rect{178, 135, 278, 192};
        } else if (kind == "notice") {
            const sim::EconomyRules& economy = rules->economy;
            auto view = save::to_colonies_list_view(*save, block->current_player, economy, save_path, {});
            REQUIRE(view);
            auto art = ui::load_colonies_list_art(assets, *view);
            REQUIRE(art);
            ui::draw_colonies_list(surface, **art, *view, ui::ColoniesListState{});
            const std::string text =
                format_game_text(std::string{(*e_strings)->at(0x234).value()}, std::array<FormatArg, 1>{missing});
            ui::draw_notice_box(surface, **notice_art, **fonts, text);
            only = render::Rect{130, 183, 380, 117};
        } else if (kind == "play") {
            auto view = save::to_build_screen_view(*save, *rules, block->current_player,
                                                   static_cast<std::uint16_t>(colony), save_path);
            REQUIRE(view);
            auto colony_view =
                save::to_colony_view(*save, static_cast<std::uint16_t>(colony), block->current_player, {}, save_path);
            REQUIRE(colony_view);
            auto art = ui::load_build_screen_art(assets, *colony_view, *view, from_list);
            REQUIRE(art);
            ui::ScreenStack stack;
            stack.set_fade_speed(0);
            stack.push(std::make_unique<ui::BuildScreen>(
                *view, *art, [](const sim::SetBuildQueue&) -> std::optional<std::size_t> { return std::nullopt; }));
            const render::Point pointer = play(stack, events);
            REQUIRE(stack.top() != nullptr);
            for (int k = 0; k < frames; ++k) {
                stack.draw(surface);
                speed_test::expect_stack_is_still(stack, surface);
                REQUIRE(surface.pointer_images());
                ui::draw_pointer(surface.pixels(), *surface.pointer_images(), stack.pointer_cursor(pointer),
                                 ui::original_pointer_place(pointer));
                if (compare(surface, *png, ignore, nullptr, skip).differ == 0) {
                    break;
                }
                stack.tick();
            }
        } else {
            auto view = save::to_build_screen_view(*save, *rules, block->current_player,
                                                   static_cast<std::uint16_t>(colony), save_path);
            REQUIRE(view);
            view->as_original = true;  // the captures are the original's
            auto colony_view =
                save::to_colony_view(*save, static_cast<std::uint16_t>(colony), block->current_player, {}, save_path);
            REQUIRE(colony_view);
            auto art = ui::load_build_screen_art(assets, *colony_view, *view);
            REQUIRE(art);
            if (committed) {
                view->queue[0] = *committed;
            }
            sim::BuildScreenView edit_view = *view;
            if (queue) {
                for (std::size_t i = 0; i < edit_view.queue.size(); ++i) {
                    edit_view.queue[i] = i < queue->size() ? (*queue)[i] : sim::kQueueEmpty;
                }
            }
            edit_view.autobuild = autobuild || view->autobuild;
            ui::BuildQueueEditor editor(edit_view);
            ui::BuildScreenState state;
            if (hover) {
                state.hover_code = *hover;
            }
            ui::draw_build_screen(surface, **art, *view, editor, state);
            if (kind == "screen" && compare(surface, *png, ignore, nullptr, skip).differ != 0) {
                // The capture may be one of a screen opened from the colonies list, or from after a window over it.
                auto listed = ui::load_build_screen_art(assets, *colony_view, *view, true);
                REQUIRE(listed);
                ui::draw_build_screen(surface, **listed, *view, editor, state);
                if (compare(surface, *png, ignore, nullptr, skip).differ != 0) {
                    state.redrawn = true;
                    ui::draw_build_screen(surface, **art, *view, editor, state);
                }
            }
            if (kind == "refit1" || kind == "refit2") {
                auto popup_art = ui::load_refit_popup_art(assets, *view);
                REQUIRE(popup_art);
                if (kind == "refit1") {
                    ui::RefitShipState rs;
                    rs.first = first_ship_slot;
                    rs.hover = hover ? static_cast<int>(*hover) : -1;
                    ui::draw_refit_ship_popup(surface, **popup_art, *view, rs);
                } else {
                    ui::RefitDesignState rs;
                    rs.ship = ship_index;
                    rs.hover = hover ? static_cast<int>(*hover) : -1;
                    ui::draw_refit_design_popup(surface, **popup_art, *view, rs);
                }
                only = render::Rect{147, 6, 348, 470};
            }
            if (kind == "confirm") {
                const int marker = editor.first_marker_before_item();
                REQUIRE(marker >= 0);
                const std::string name =
                    (*art)->texts.item_name(*view, editor.queue()[static_cast<std::size_t>(marker)]);
                const std::string text =
                    format_game_text(std::string{(*e_strings)->at(0x3B).value()},
                                     std::array<FormatArg, 2>{std::string_view{name}, std::string_view{name}});
                ui::draw_confirm_box(surface, **confirm_art, **fonts, text);
                only = render::Rect{161, 117, 313, 227};
            }
        }
        dump(surface, std::format("{}-{}", index, kind));
        const Compare c = compare(surface, *png, ignore, only ? &*only : nullptr, skip);
        std::string where;
        for (const auto& [cell, n] : c.cells) {
            where += std::format(" ({},{}):{}", cell.first * 32, cell.second * 32, n);
        }
        WARN(kind << " " << capture_path << ": " << c.equal << " equal, " << c.differ << " differ; cells" << where);
        CHECK(c.differ == 0);
        CHECK(c.equal > 1000);
        ++checked;
        ++index;
    }
    CHECK(checked > 0);
}
