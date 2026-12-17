// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the audience scene with DOSBox captures of the original (needs the player's own data and
// saves, owner's PC only; docs/re/diplomacy-audience.md "Verification"). Runs when MOO2_LBX_DIR names the data folder
// and OPENMOO2_AUDIENCE_CASES a local text file with one case per line:
//
//   <save.GAM> <capture.png> empire=<n> [selected=<entry>] [exchange=<take>:<give>,...] [clicks=<k>,...]
//                [ignore=x,y,w,h]...
//
// `exchange` gives the audience the exchange lines the live game had (they hang on the generator at the audience's
// opening), `clicks` are the menu entries clicked one after the other (the state of a submenu or question).
// The picture frame the capture shows and the wording of the greeting are not known from the capture, so the test tries
// every frame and every alternative wording and keeps the best: that one must equal the capture in every pixel except
// the `ignore` rectangles and the few unexplained pixels above the message (the capture's mouse pointer). `selected=`
// is the highlighted menu entry (0 when absent).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/ui/audience_screen.hpp"

using namespace openmoo2;

namespace {

bool inside(const std::vector<render::Rect>& rects, render::Point p) {
    for (const render::Rect& r : rects) {
        if (r.contains(p)) {
            return true;
        }
    }
    return false;
}

struct Counts {
    int equal = 0;
    int differ = 0;
    render::Point first{-1, -1};
};

Counts compare(const ui::Surface& surface, const std::vector<std::uint8_t>& rgb,
               const std::vector<render::Rect>& ignore, std::int32_t y0 = 0, std::int32_t y1 = 480,
               std::int32_t x0 = 0) {
    const formats::Palette pal = surface.rgb_palette();
    Counts n;
    for (std::int32_t y = y0; y < y1; ++y) {
        for (std::int32_t x = x0; x < 640; ++x) {
            if (inside(ignore, {x, y})) {
                continue;
            }
            const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
            const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
            if (rgb[at] == c.r && rgb[at + 1] == c.g && rgb[at + 2] == c.b) {
                ++n.equal;
            } else {
                if (n.differ == 0) {
                    n.first = {x, y};
                }
                ++n.differ;
            }
        }
    }
    return n;
}

}  // namespace

TEST_CASE("audience scene: the scene equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][audience][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_AUDIENCE_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_AUDIENCE_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto game = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(game.has_value());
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
        std::size_t empire = 0;
        std::int32_t selected = 0;
        std::vector<std::pair<std::uint16_t, std::uint16_t>> exchange;
        std::vector<int> clicks;
        std::string word;
        while (words >> word) {
            if (word.rfind("empire=", 0) == 0) {
                empire = static_cast<std::size_t>(std::stoi(word.substr(7)));
            } else if (word.rfind("exchange=", 0) == 0) {
                std::stringstream pairs(word.substr(9));
                std::string pair;
                while (std::getline(pairs, pair, ',')) {
                    const auto colon = pair.find(':');
                    REQUIRE(colon != std::string::npos);
                    exchange.emplace_back(static_cast<std::uint16_t>(std::stoi(pair.substr(0, colon))),
                                          static_cast<std::uint16_t>(std::stoi(pair.substr(colon + 1))));
                }
            } else if (word.rfind("clicks=", 0) == 0) {
                std::stringstream numbers(word.substr(7));
                std::string part;
                while (std::getline(numbers, part, ',')) {
                    clicks.push_back(std::stoi(part));
                }
            } else if (word.rfind("selected=", 0) == 0) {
                selected = std::stoi(word.substr(9));
            } else {
                REQUIRE(word.rfind("ignore=", 0) == 0);
                std::stringstream numbers(word.substr(7));
                std::string part;
                std::vector<int> v;
                while (std::getline(numbers, part, ',')) {
                    v.push_back(std::stoi(part));
                }
                REQUIRE(v.size() == 4);
                ignore.push_back({v[0], v[1], v[2], v[3]});
            }
        }
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        auto view =
            save::to_audience_view(*save, block->current_player, empire, game->diplomacy, game->research, 0, save_path);
        REQUIRE(view);
        if (!exchange.empty()) {
            view->offers.exchange = exchange;
            view->enabled[4] = true;
            view->talks = true;
        }
        auto art = ui::load_audience_art(assets, *view);
        REQUIRE(art);
        ui::AudienceState base;
        if (!clicks.empty()) {
            ui::AudienceScreen screen(*view, *art);
            ui::AudienceHandlers handlers;
            handlers.send = [](const sim::Command&, bool) {
                sim::CommandResult result;
                result.answer = 1;  // an exchange is agreed
                return result;
            };
            screen.set_handlers(handlers);
            ui::InputEvent key;
            key.type = ui::InputEvent::Type::key_down;
            key.key = ui::Key::space;
            screen.handle(key);
            for (int t = 0; t < ui::AudienceScreen::kTicksPerFrame; ++t) {
                screen.tick();
            }
            for (const int entry : clicks) {
                ui::InputEvent click;
                click.type = ui::InputEvent::Type::mouse_down;
                click.button = ui::MouseButton::left;
                click.pos = {60, 139 + 21 * entry + 4};
                screen.handle(click);
            }
            base = screen.state();
        }
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);

        // The frame: judged by the pixels no text covers (right of the menu, between header and message).
        ui::AudienceArt scene = **art;
        ui::Surface surface;
        std::int32_t best_frame = 0;
        int best_differ = std::numeric_limits<int>::max();
        // menus and questions only show once the entrance is over
        for (std::int32_t frame = (!clicks.empty() || !exchange.empty()) ? 38 : 0; frame < 70; ++frame) {
            ui::AudienceState state = base;
            state.frame = frame;
            state.selected = selected;
            ui::draw_audience(surface, scene, *view, state);
            const Counts n = compare(surface, png->rgb, ignore, 40, 410, 200);
            if (n.differ < best_differ) {
                best_differ = n.differ;
                best_frame = frame;
            }
        }
        // The wording: every alternative of the greeting entry.
        const std::size_t number = view->talks ? 0x80 + (view->dislikes ? 1 : 0) : view->refusal_message;
        auto entry_bytes = files.entry("DIPLOMSE.LBX", number);
        REQUIRE(entry_bytes);
        auto entry = formats::parse_diplomacy(*entry_bytes);
        REQUIRE(entry);
        auto estrings = assets.e_strings();
        REQUIRE(estrings);
        const std::string viewer_race{(*estrings)->at(645 + view->viewer_race).value()};
        const std::string other_race{(*estrings)->at(645 + view->race).value()};
        Counts best{0, std::numeric_limits<int>::max(), {-1, -1}};
        std::size_t best_slot = 0;
        for (std::size_t slot = 0; slot < entry->used_slots; ++slot) {
            scene.message = ui::fill_audience_text(entry->slots[slot], *view, viewer_race, other_race);
            ui::AudienceState state = base;
            state.frame = best_frame;
            state.selected = selected;
            ui::draw_audience(surface, scene, *view, state);
            const Counts n = compare(surface, png->rgb, ignore);
            if (n.differ < best.differ) {
                best = n;
                best_slot = slot;
            }
        }
        INFO(save_path << " vs " << capture_path << ": frame " << best_frame << ", wording " << best_slot << ": "
                       << best.equal << " equal, " << best.differ << " differ (first at " << best.first.x << ","
                       << best.first.y << ")");
        if (best.differ > 0) {  // where: the 32 x 32 blocks with differences
            scene.message = ui::fill_audience_text(entry->slots[best_slot], *view, viewer_race, other_race);
            ui::AudienceState state = base;
            state.frame = best_frame;
            state.selected = selected;
            ui::draw_audience(surface, scene, *view, state);
            const formats::Palette pal = surface.rgb_palette();
            std::map<std::pair<int, int>, int> blocks;
            for (std::int32_t y = 0; y < 480; ++y) {
                for (std::int32_t x = 0; x < 640; ++x) {
                    const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                    const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                    if (!inside(ignore, {x, y}) &&
                        (png->rgb[at] != c.r || png->rgb[at + 1] != c.g || png->rgb[at + 2] != c.b)) {
                        ++blocks[{y / 32 * 32, x / 32 * 32}];
                    }
                }
            }
            std::ostringstream text;
            for (const auto& [k, v] : blocks) {
                text << " (y" << k.first << " x" << k.second << "):" << v;
            }
            WARN("differing blocks:" << text.str());
            int shown = 0;
            for (std::int32_t y = 0; y < 480 && shown < 40; ++y) {
                for (std::int32_t x = 0; x < 640 && shown < 40; ++x) {
                    const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                    const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                    if (!inside(ignore, {x, y}) &&
                        (png->rgb[at] != c.r || png->rgb[at + 1] != c.g || png->rgb[at + 2] != c.b)) {
                        WARN("at " << x << "," << y << ": ours index " << int(surface.pixels().at({x, y})) << " rgb "
                                   << int(c.r) << "," << int(c.g) << "," << int(c.b) << " capture " << int(png->rgb[at])
                                   << "," << int(png->rgb[at + 1]) << "," << int(png->rgb[at + 2]));
                        ++shown;
                    }
                }
            }
        }
        // Open (docs/re/diplomacy-audience.md "Open"): a few pixels (8 to 35 in the captures) in the row right above
        // the first message line stay unequal; everything else equals the capture.
        CHECK(best.differ <= 40);
        CHECK(best.equal > 90000);  // (cases that ignore the hologram compare about 97000 pixels)
        WARN(capture_path << ": race " << int(view->race) << " colour " << int(view->colour) << ", frame " << best_frame
                          << ", wording " << best_slot << ": " << best.equal << " pixels equal, " << best.differ
                          << " differ, first at " << best.first.x << "," << best.first.y);
        ++checked;
    }
    CHECK(checked > 0);
}
