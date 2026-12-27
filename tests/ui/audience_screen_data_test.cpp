// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the audience scene with DOSBox captures of the original (needs the player's own data and
// saves, owner's PC only; docs/re/diplomacy-audience.md "Verification"). Runs when MOO2_LBX_DIR names the data folder
// and OPENMOO2_AUDIENCE_CASES a local text file with one case per line:
//
//   <save.GAM> <capture.png> empire=<n> [selected=<entry>] [exchange=<take>:<give>,...] [clicks=<k>,...]
//                [ignore=x,y,w,h]...
//
// `star=S:HEX` (the star byte +0x38: which empires hold star S), `colour=E:C` (the empire colour byte +0x26) and
// `range=E:V` (the supply range word +0x324) are the pokes made in the live game before the audience opened, applied
// to the loaded save (the system picker's map shows them).
// `exchange` gives the audience the exchange lines the live game had (they hang on the generator at the audience's
// opening), `clicks` are the menu entries clicked one after the other (the state of a submenu or question).
// The picture frame the capture shows and the wording of the greeting are not known from the capture, so the test tries
// every frame and every alternative wording and keeps the best: that one must equal the capture in every pixel except
// the `ignore` rectangles (the capture's mouse pointer). `selected=`
// is the highlighted menu entry (0 when absent).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "diff_dump.hpp"
#include "held_walk.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/audience_screen.hpp"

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

// Equal and differing pixels and the first difference.
struct Counts {
    int equal = 0;
    int differ = 0;
    render::Point first{-1, -1};
};

// Compares our screen with a capture outside the ignored rectangles.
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
        bool still = false;
        std::vector<std::pair<std::uint16_t, std::uint16_t>> exchange;
        std::vector<int> clicks;
        struct Poke {
            char kind;
            std::size_t index;
            int value;
        };
        std::vector<Poke> pokes;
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
            } else if (word.rfind("star=", 0) == 0 || word.rfind("colour=", 0) == 0 || word.rfind("range=", 0) == 0) {
                const auto eq = word.find('=');
                const auto colon = word.find(':');
                REQUIRE(colon != std::string::npos);
                pokes.push_back({word[0], static_cast<std::size_t>(std::stoi(word.substr(eq + 1, colon - eq - 1))),
                                 std::stoi(word.substr(colon + 1), nullptr, word[0] == 's' ? 16 : 10)});
            } else if (word.rfind("selected=", 0) == 0) {
                selected = std::stoi(word.substr(9));
            } else {
                if (word == "still") {  // the settings' animations are off (#259)
                    still = true;
                    continue;
                }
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
        for (const Poke& poke : pokes) {
            if (poke.kind == 's') {
                save->stars.at(poke.index).raw.at(0x38) = static_cast<std::uint8_t>(poke.value);
            } else if (poke.kind == 'c') {
                save->players.at(poke.index).raw.at(0x26) = static_cast<std::uint8_t>(poke.value);
            } else {
                save->players.at(poke.index).raw.at(0x324) = static_cast<std::uint8_t>(poke.value & 255);
                save->players.at(poke.index).raw.at(0x325) = static_cast<std::uint8_t>(poke.value >> 8);
            }
        }
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        auto view = save::to_audience_view(*save, block->current_player, empire, game->diplomacy, game->research,
                                           save_path, sim::ViewOptions{});
        REQUIRE(view);
        {
            const auto rule_file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                          content::kClassicRuleSet);
            REQUIRE(rule_file);
            const auto turn_rules = sim::TurnRules::from_rule_file(*rule_file);
            REQUIRE(turn_rules);
            REQUIRE_FALSE(save::add_system_offers(*view, *save, *turn_rules, save_path, {}));
        }
        if (!exchange.empty()) {
            view->offers.exchange = exchange;
            view->enabled[4] = true;
            view->talks = true;
        }
        auto art = ui::load_audience_art(assets, *view);
        REQUIRE(art);
        ui::AudienceState base;
        base.still = still;
        if (!clicks.empty()) {
            ui::AudienceScreen screen(*view, *art);
            openmoo2::test::walk_held(screen);
            ui::AudienceHandlers handlers;
            handlers.send = [](const sim::Command&, bool) {
                sim::CommandResult result;
                result.answer = 1;  // an exchange is agreed
                return result;
            };
            screen.set_handlers(handlers);
            // The captures show the finished room, so nothing may end the entrance early (that leaves it half built).
            const auto entrance = static_cast<std::int32_t>(ui::kAudienceEntranceFrames);
            for (int t = 0; t < 2 * entrance * ui::AudienceScreen::kTicksPerFrame && screen.state().frame < entrance;
                 ++t) {
                screen.tick();
            }
            REQUIRE(screen.state().frame >= entrance);
            REQUIRE(screen.state().room == entrance - 1);
            for (const int entry : clicks) {
                ui::InputEvent click;
                click.type = ui::InputEvent::Type::mouse_down;
                click.button = ui::MouseButton::left;
                click.pos = {60, 139 + 21 * entry + 4};
                screen.handle(click);
                ui::Surface shown;
                screen.draw(shown);  // the screen notes the message before when it draws the new one
            }
            base = screen.state();
            base.message_frames = 0;  // how long the message was shown is searched below
            WARN("state level " << int(base.level) << " map " << base.map_pick << " dots " << view->star_dots.size()
                                << " gift systems " << view->offers.gift_systems.size());
        }
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);

        base.empty_room = !view->talks;

        // The frame: judged by the pixels no text covers (right of the menu, between header and message, and below it).
        ui::AudienceArt scene = **art;
        ui::Surface surface;
        int best_differ = std::numeric_limits<int>::max();
        std::vector<std::int32_t> frames;  // all that fit equally well: some cases leave out most of the hologram
        // menus and questions only show once the entrance is over
        for (std::int32_t frame = (still || !clicks.empty() || !exchange.empty()) ? 38 : 0;
             frame < 38 + static_cast<std::int32_t>(ui::kAudienceLoopPictures); ++frame) {
            ui::AudienceState state = base;
            state.frame = frame;
            state.selected = selected;
            ui::draw_audience(surface, scene, *view, state);
            Counts n = compare(surface, png->rgb, ignore, 40, 410, 200);
            n.differ += compare(surface, png->rgb, ignore, 466, 480).differ;  // below every message
            if (n.differ < best_differ) {
                best_differ = n.differ;
                frames.clear();
            }
            if (n.differ == best_differ) {
                frames.push_back(frame);
            }
        }
        // The wording: every alternative of the greeting entry.
        const std::size_t number = view->talks ? 0x80 + (view->dislikes ? 1 : 0) : view->refusal_message;
        auto entry = ui::load_diplomacy_message(assets, static_cast<int>(number));  // the data's language (#272)
        REQUIRE(entry);
        const std::string& viewer_race = view->viewer_race_name;
        const std::string& other_race = view->race_name;
        Counts best{0, std::numeric_limits<int>::max(), {-1, -1}};
        std::size_t best_slot = 0;
        ui::AudienceState best_state = base;
        constexpr auto kLoop = static_cast<std::int32_t>(ui::kAudienceLoopFrames);
        const auto try_state = [&](const ui::AudienceState& state, std::size_t slot) {
            ui::draw_audience(surface, scene, *view, state);
            // Only the message's rows depend on what is searched here: the whole picture is compared when they fit
            // better.
            if (best.differ == std::numeric_limits<int>::max() ||
                compare(surface, png->rgb, ignore, 410, 480).differ < best.differ) {
                const Counts n = compare(surface, png->rgb, ignore);
                if (n.differ < best.differ) {
                    best = n;
                    best_slot = slot;
                    best_state = state;
                }
            }
        };
        for (std::size_t slot = 0; slot < entry->used_slots && best.differ > 0; ++slot) {
            scene.message = ui::fill_audience_text(entry->slots[slot], *view, viewer_race, other_race);
            // The same picture returns every round of the loop, but the outline of the message and of those before it
            // also depends on the pictures before: the capture may be of the first round, the second or a later one.
            for (const std::int32_t later : {0, kLoop - 1, 3 * (kLoop - 1)}) {
                for (const std::int32_t frame : frames) {
                    if (later > 0 && frame < static_cast<std::int32_t>(ui::kAudienceEntranceFrames)) {
                        continue;  // the entrance is shown once
                    }
                    ui::AudienceState state = base;
                    state.frame = frame + later;
                    state.selected = selected;
                    // How long this message and each of those before it are shown.
                    // The first message is there since the hologram started, so its time is no unknown.
                    const std::int32_t since_start =
                        state.frame - static_cast<std::int32_t>(ui::kAudienceEntranceFrames) + 1;
                    // Samples are enough for the others: what stays of an outline changes a few times a round.
                    const std::vector<std::int32_t> shown_for =
                        state.past.empty() ? std::vector<std::int32_t>{std::max(since_start, 0)}
                                           : std::vector<std::int32_t>{5, 10, 15, 20, 25, 30};
                    const std::vector<std::int32_t> before_for =
                        state.past.size() < 2 ? std::vector<std::int32_t>{0} : std::vector<std::int32_t>{5, 15, 25};
                    for (std::size_t n = 0; n < shown_for.size() * before_for.size() && best.differ > 0; ++n) {
                        state.message_frames = shown_for[n / before_for.size()];
                        const std::int32_t length = before_for[n % before_for.size()];
                        std::int32_t ended = state.message_frames + 1;
                        for (auto past = state.past.rbegin(); past != state.past.rend(); ++past) {
                            past->first = ended;
                            past->last = ended + length;
                            ended += length + 1;
                        }
                        if (!state.past.empty()) {
                            if (state.past.front().first > since_start) {
                                continue;
                            }
                            state.past.front().last = since_start;
                        }
                        // After a click the capture tool moved the pointer between the top left corner and its place
                        // near the bottom right one, over the rows above the message (here in one pass): while one of
                        // the messages since the first click was shown, or the click of this capture came last.
                        for (std::size_t k = 1; k <= state.past.size(); ++k) {
                            const std::int32_t age = k < state.past.size()
                                                         ? (state.past[k].first + state.past[k].last) / 2
                                                         : state.message_frames / 2;
                            state.pointer = {{.age = age, .at = {549, 411}}};
                            try_state(state, slot);
                        }
                        state.pointer.clear();
                        try_state(state, slot);
                    }
                }
            }
        }
        INFO(save_path << " vs " << capture_path << ": frame " << best_state.frame << ", wording " << best_slot << ": "
                       << best.equal << " equal, " << best.differ << " differ (first at " << best.first.x << ","
                       << best.first.y << ")");
        if (best.differ > 0) {  // where: the 32 x 32 blocks with differences
            scene.message = ui::fill_audience_text(entry->slots[best_slot], *view, viewer_race, other_race);
            ui::draw_audience(surface, scene, *view, best_state);
            const formats::Palette pal = surface.rgb_palette();
            test::dump_screen_case(capture_path, surface, pal, *png);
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
        if (const std::string map_rect = content::environment_variable("OPENMOO2_AUDIENCE_DIFFMAP");
            !map_rect.empty()) {
            // OPENMOO2_AUDIENCE_DIFFMAP=x,y,w,h prints that part of the picture: '.' equal, 'X' differs
            int x0 = 0, y0 = 0, w = 0, h = 0;
            char c1 = 0, c2 = 0, c3 = 0;
            std::istringstream in(map_rect);
            in >> x0 >> c1 >> y0 >> c2 >> w >> c3 >> h;
            scene.message = ui::fill_audience_text(entry->slots[best_slot], *view, viewer_race, other_race);
            ui::draw_audience(surface, scene, *view, best_state);
            const formats::Palette pal = surface.rgb_palette();
            for (int y = y0; y < y0 + h; ++y) {
                std::string row;
                for (int x = x0; x < x0 + w; ++x) {
                    const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                    const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                    row += (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) ? '.' : 'X';
                }
                std::cout << std::format("{:3} {}\n", y, row);
            }
        }
        if (!content::environment_variable("OPENMOO2_AUDIENCE_DOTS").empty()) {
            for (std::size_t k = 0; k < view->star_dots.size(); ++k) {
                std::cout << std::format("DOT {} {} {} colour {}\n", k, view->star_dots[k].x, view->star_dots[k].y,
                                         int(view->star_dots[k].colour));
            }
        }
        if (const std::string rgb_at = content::environment_variable("OPENMOO2_AUDIENCE_RGB"); !rgb_at.empty()) {
            // OPENMOO2_AUDIENCE_RGB=x,y,n prints n pixels from (x, y) to the right: ours (index and rgb) / capture
            int x0 = 0, y0 = 0, n = 0;
            char c1 = 0, c2 = 0;
            std::istringstream in(rgb_at);
            in >> x0 >> c1 >> y0 >> c2 >> n;
            scene.message = ui::fill_audience_text(entry->slots[best_slot], *view, viewer_race, other_race);
            ui::draw_audience(surface, scene, *view, best_state);
            const formats::Palette pal = surface.rgb_palette();
            for (int x = x0; x < x0 + n; ++x) {
                const formats::Rgb c = pal.colors[surface.pixels().at({x, y0})];
                const std::size_t at = (static_cast<std::size_t>(y0) * 640 + static_cast<std::size_t>(x)) * 3;
                std::cout << std::format("({},{}) ours #{} {},{},{} capture {},{},{}\n", x, y0,
                                         int(surface.pixels().at({x, y0})), int(c.r), int(c.g), int(c.b),
                                         int(png->rgb[at]), int(png->rgb[at + 1]), int(png->rgb[at + 2]));
            }
        }
        CHECK(best.differ == 0);
        CHECK(best.equal > 90000);  // (cases that ignore the hologram compare about 97000 pixels)
        WARN(capture_path << ": race " << int(view->race) << " colour " << int(view->colour) << ", frame "
                          << best_state.frame << ", wording " << best_slot << ": " << best.equal << " pixels equal, "
                          << best.differ << " differ, first at " << best.first.x << "," << best.first.y);
        ++checked;
    }
    CHECK(checked > 0);
}
