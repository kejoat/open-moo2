// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the turn summary and the invaders' room with DOSBox captures of the original (the player's
// own data and saves, owner's PC only; docs/re/turn-reports.md sections 3 and 4). Runs when MOO2_LBX_DIR names the data
// folder and OPENMOO2_TURN_SUMMARY_CASES a local text file with one case per line:
//
//   summary <save.GAM> <capture.png> [page=<n>] [at=x,y] [hold=x,y] [ignore=x,y,w,h]...
//   room <line 0..7> <capture.png> [ignore=x,y,w,h]...
//   clip <save.GAM> <capture.png> [ignore=x,y,w,h]...
//
// A summary case shows the records of the save's message queue over its galaxy map: page 1 is the first, `at` the last
// pointer position on the list (it chooses the bright row), `hold` where the left button is held down (a lit button). A
// room case passes when one picture of the animation equals the capture: the capture does not tell which one was due.
// The same for a clip case, the film of a wave in its window over the save's galaxy map. Every pixel counts except the
// `ignore` rectangles.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "../ui/diff_dump.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/audio/stream.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/event_clip_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/invader_room_screen.hpp"
#include "openmoo2/ui/turn_summary_screen.hpp"

using namespace openmoo2;

namespace {

// A comma separated list of numbers.
std::vector<int> numbers(const std::string& text) {
    std::vector<int> out;
    std::stringstream in(text);
    std::string part;
    while (std::getline(in, part, ',')) {
        out.push_back(std::stoi(part));
    }
    return out;
}

// Reads a capture PNG.
formats::RgbImage read_capture(const std::string& path) {
    std::ifstream in(content::from_utf8(path), std::ios::binary);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
    auto png = formats::decode_png(bytes);
    INFO(path);
    REQUIRE(png);
    REQUIRE(png->width == 640);
    REQUIRE(png->height == 480);
    return std::move(*png);
}

// Number of differing pixels and where the first one is.
struct Difference {
    int count = 0;
    std::string first{};
};
// Compares our screen with a capture outside the ignored rectangles.
Difference compare(const ui::Surface& surface, const formats::RgbImage& capture,
                   const std::vector<render::Rect>& ignore) {
    Difference d;
    const formats::Palette pal = surface.rgb_palette();
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            bool skip = false;
            for (const render::Rect& r : ignore) {
                skip = skip || r.contains({x, y});
            }
            const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
            const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
            if (skip || (capture.rgb[at] == c.r && capture.rgb[at + 1] == c.g && capture.rgb[at + 2] == c.b)) {
                continue;
            }
            if (d.count++ < 8) {
                d.first += " " + std::to_string(x) + "," + std::to_string(y);
            }
        }
    }
    return d;
}

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = type;
    e.button = ui::MouseButton::left;
    e.pos = {x, y};
    return e;
}

}  // namespace

TEST_CASE("turn summary and invaders' room equal DOSBox captures of the original", "[app][messages][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_TURN_SUMMARY_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TURN_SUMMARY_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    auto rules = content::load_game_rules(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    const auto shared_rules = std::make_shared<const content::GameRules>(std::move(*rules));
    int checked = 0;
    std::string line;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        INFO(line);
        std::stringstream words(line);
        std::string kind, subject, capture_path, word;
        words >> kind >> subject >> capture_path;
        int page = 1;
        std::vector<int> at;
        std::vector<int> hold;
        std::vector<render::Rect> ignore;
        while (words >> word) {
            if (word.rfind("page=", 0) == 0) {
                page = std::stoi(word.substr(5));
            } else if (word.rfind("at=", 0) == 0) {
                at = numbers(word.substr(3));
                REQUIRE(at.size() == 2);
            } else if (word.rfind("hold=", 0) == 0) {
                hold = numbers(word.substr(5));
                REQUIRE(hold.size() == 2);
            } else {
                REQUIRE(word.rfind("ignore=", 0) == 0);
                const std::vector<int> v = numbers(word.substr(7));
                REQUIRE(v.size() == 4);
                ignore.push_back({v[0], v[1], v[2], v[3]});
            }
        }
        const formats::RgbImage capture = read_capture(capture_path);
        ui::Surface surface;
        Difference best;
        best.count = std::numeric_limits<int>::max();
        if (kind == "room") {
            content::DataFiles files{content::from_utf8(dir)};
            ui::Assets assets(files);
            auto art = ui::load_invader_room_art(assets, std::stoi(subject));
            INFO((art ? std::string{} : art.error()));
            REQUIRE(art);
            ui::InvaderRoomScreen screen(*art);
            std::size_t last = std::numeric_limits<std::size_t>::max();
            const std::size_t pictures = 2 * (*art)->frames.size() - (*art)->loop;
            for (std::size_t seen = 0; seen < pictures; (void)screen.tick()) {
                if (screen.frame() == last) {
                    continue;
                }
                last = screen.frame();
                ++seen;
                ui::Surface now;
                screen.draw(now);
                if (const Difference d = compare(now, capture, ignore); d.count < best.count) {
                    best = d;
                    surface = std::move(now);
                }
            }
        } else {
            REQUIRE((kind == "summary" || kind == "clip"));
            app::Options options;
            options.load = subject;
            options.data_dir = dir;
            app::Session session;
            session.rules = shared_rules;
            // The original's pictures: Classic. The Remake's map mends the Z of ZOOM (#2421).
            session.game_mode = save::SidecarMode::classic;
            session.program_mode = save::SidecarMode::classic;
            auto map = app::open_galaxy_map(options, session);
            INFO((map ? std::string{} : map.error()));
            REQUIRE(map);
            if (auto* galaxy = dynamic_cast<ui::GalaxyMapScreen*>(map->get())) {
                galaxy->set_turn_picture(false);  // as turn_prompt does before it opens these windows
            }
            if (kind == "clip") {
                audio::NullSink sink;
                session.audio_sink = &sink;
                session.pending_invaders = sim::InvaderNotice{};
                ui::Transition film = app::next_invader_notice(session);
                REQUIRE(film.kind == ui::Transition::Kind::push);
                const auto* clip = dynamic_cast<const ui::EventClipScreen*>(film.next.get());
                REQUIRE(clip != nullptr);
                std::uint32_t last = std::numeric_limits<std::uint32_t>::max();
                while (film.next->tick().kind == ui::Transition::Kind::stay) {
                    if (!clip->player()->has_picture() || clip->player()->frame_index() == last) {
                        continue;
                    }
                    last = clip->player()->frame_index();
                    ui::Surface now;
                    (*map)->draw(now);
                    film.next->draw(now);
                    if (const Difference d = compare(now, capture, ignore); d.count < best.count) {
                        best = d;
                        surface = std::move(now);
                    }
                }
                INFO(best.count << " pixels differ, first" << best.first);
                CHECK(best.count == 0);
                if (best.count != 0) {
                    test::dump_screen_case(capture_path, surface, surface.rgb_palette(), capture);
                }
                ++checked;
                continue;
            }
            session.pending_summary = true;
            ui::Transition shown = app::next_turn_summary(session);
            REQUIRE(shown.kind == ui::Transition::Kind::push);
            for (int p = 1; p < page; ++p) {
                (void)shown.next->handle(mouse(ui::InputEvent::Type::mouse_down, 445, 360));
            }
            if (!at.empty()) {
                (void)shown.next->handle(mouse(ui::InputEvent::Type::mouse_move, at[0], at[1]));
            }
            (*map)->draw(surface);
            shown.next->draw(surface);
            if (!hold.empty()) {  // as the screen stack does while the button is down
                for (const ui::HeldButton& b : shown.next->held_buttons()) {
                    if (b.picture && b.field.contains({hold[0], hold[1]})) {
                        surface.draw(*b.picture, b.at);
                        break;
                    }
                }
            }
            best = compare(surface, capture, ignore);
        }
        INFO(best.count << " pixels differ, first" << best.first);
        CHECK(best.count == 0);
        if (best.count != 0) {
            test::dump_screen_case(capture_path, surface, surface.rgb_palette(), capture);
        }
        ++checked;
    }
    CHECK(checked > 0);
}
