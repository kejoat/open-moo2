// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the score screen and the hall of fame table with DOSBox captures of the original (needs the
// player's own data and saves, owner's PC only; docs/re/hall-of-fame.md "Verification"). Runs when MOO2_LBX_DIR names
// the data folder and OPENMOO2_SCORE_CASES a local text file with one case per line:
//
//   score <save.GAM> <capture.png> empire=<n> turn_add=<k> [seed=<hex>] [message=best|good] [max_differ=<n>]
//   [ignore=x,y,w,h]...
//   hall  <HOF.M2> <capture.png> [place=<n> phase=<n>] [max_differ=<n>] [ignore=x,y,w,h]...
//
// `place` = the row just entered as its index in the file's ascending order (9 = the first row), `phase` = the step of
// its glow (-1 .. 6). Every pixel of the 640x480 screen is compared with the capture except the `ignore` rectangles
// (the capture's mouse pointer; the icon rows where the state of the random generator is not known, `seed=<hex>`).
// `max_differ` (default 0) tolerates the known approximations (docs/re/hall-of-fame.md "Verification": the dark ground
// behind the small texts of the eliminated boxes, the scattered one-pixel differences of the table rows).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/endgame.hpp"
#include "openmoo2/ui/score_screen.hpp"

using namespace openmoo2;

namespace {

// The whole file.
std::vector<std::uint8_t> read_bytes(const std::string& path) {
    std::ifstream in(content::from_utf8(path), std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// Compares the surface with the capture outside `ignore`; reports the first differences and the 32-pixel blocks.
int compare(ui::Surface& surface, const std::string& capture_path, const std::vector<render::Rect>& ignore) {
    const auto bytes = read_bytes(capture_path);
    auto png = formats::decode_png(bytes);
    REQUIRE(png);
    REQUIRE(png->width == 640);
    REQUIRE(png->height == 480);
    const formats::Palette pal = surface.rgb_palette();
    if (const std::string dump = content::environment_variable("OPENMOO2_SCORE_DUMP"); !dump.empty()) {
        // Our picture next to the capture's name, for looking at differences (Read tool).
        std::vector<std::uint8_t> rgb(640 * 480 * 3);
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                rgb[at] = c.r;
                rgb[at + 1] = c.g;
                rgb[at + 2] = c.b;
            }
        }
        const auto out = formats::encode_png_rgb(640, 480, rgb);
        std::ofstream file(content::from_utf8(dump) /
                               (std::filesystem::path(content::from_utf8(capture_path)).stem().string() + "-ours.png"),
                           std::ios::binary);
        file.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));  // NOLINT
    }
    int equal = 0;
    int differ = 0;
    int shown = 0;
    std::map<std::pair<int, int>, int> blocks;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            bool skip = false;
            for (const render::Rect& r : ignore) {
                skip = skip || r.contains({x, y});
            }
            if (skip) {
                continue;
            }
            const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
            const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
            if (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) {
                ++equal;
            } else {
                ++differ;
                ++blocks[{y / 32 * 32, x / 32 * 32}];
                if (shown < 12) {
                    ++shown;
                    WARN("at " << x << "," << y << ": ours index " << int(surface.pixels().at({x, y})) << " rgb "
                               << int(c.r) << "," << int(c.g) << "," << int(c.b) << " capture " << int(png->rgb[at])
                               << "," << int(png->rgb[at + 1]) << "," << int(png->rgb[at + 2]));
                }
            }
        }
    }
    std::ostringstream where;
    for (const auto& [k, v] : blocks) {
        where << " (y" << k.first << " x" << k.second << "):" << v;
    }
    WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ in" << where.str());
    return differ;
}

}  // namespace

TEST_CASE("score screen and hall of fame: equal DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][score][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_SCORE_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_SCORE_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto rule_file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(rule_file.has_value());
    const auto rules = sim::EndgameRules::from_rule_file(*rule_file);
    REQUIRE(rules.has_value());
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string kind;
        std::string input;
        std::string capture_path;
        words >> kind >> input >> capture_path;
        std::vector<render::Rect> ignore;
        int empire = 0;
        int turn_add = 0;
        int max_differ = 0;
        std::string message;  // the box that the first click opens
        int place = -1;
        int phase = 0;
        bool no_file = false;    // `seed` is the state before the original filled in the table of a missing file
        std::uint32_t seed = 0;  // the generator's state when the screen came up: the icon rows are drawn by lot
        std::string word;
        while (words >> word) {
            if (word.rfind("empire=", 0) == 0) {
                empire = std::stoi(word.substr(7));
            } else if (word.rfind("seed=", 0) == 0) {
                seed = static_cast<std::uint32_t>(std::stoul(word.substr(5), nullptr, 16));
            } else if (word.rfind("message=", 0) == 0) {
                message = word.substr(8);
                REQUIRE((message == "best" || message == "good"));
            } else if (word.rfind("max_differ=", 0) == 0) {
                max_differ = std::stoi(word.substr(11));
            } else if (word.rfind("place=", 0) == 0) {
                place = std::stoi(word.substr(6));
            } else if (word.rfind("phase=", 0) == 0) {
                phase = std::stoi(word.substr(6));
            } else if (word == "nofile") {
                no_file = true;
            } else if (word.rfind("turn_add=", 0) == 0) {
                turn_add = std::stoi(word.substr(9));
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
        ui::Surface surface;
        if (kind == "score") {
            auto save = save::read_save_file(content::from_utf8(input));
            REQUIRE(save);
            auto state = save::to_turn_state(*save, input);
            REQUIRE(state);
            state->stardate += turn_add;
            state->rng.set_seed(seed);
            if (no_file) {
                (void)sim::HallOfFame::defaults(state->rng, {}, {});
            }
            std::array<std::uint8_t, 64> costs{};
            auto entry = files.entry("RACESTUF.LBX", 6);
            REQUIRE(entry);
            std::copy_n(entry->begin(), std::min<std::size_t>(entry->size(), 64), costs.begin());
            const sim::ScoreView view = sim::make_score_view(*state, *rules, costs, empire);
            auto art = ui::load_score_art(assets);
            if (!art) {
                WARN(art.error());
            }
            REQUIRE(art);
            if (!message.empty()) {
                // The lights of the box step to and fro: one of their pictures has to equal the capture.
                std::string text = message == "best" ? (*art)->best_message : (*art)->good_message;
                const std::size_t at = text.find("%s");
                REQUIRE(at != std::string::npos);
                text.replace(at, 2, view.leader);
                int best = 640 * 480;
                std::size_t best_frame = 0;
                for (std::size_t frame = 0; frame < ui::kWarningBoxFrames; ++frame) {
                    ui::Surface shown;
                    ui::draw_score(shown, **art, view);
                    ui::draw_warning_box(shown, *(*art)->warning_box, *(*art)->fonts, text, frame);
                    if (const int n = compare(shown, capture_path, ignore); n < best) {
                        best = n;
                        best_frame = frame;
                    }
                }
                INFO("picture " << best_frame << " of the lights");
                CHECK(best <= max_differ);
                ++checked;
                continue;
            }
            ui::draw_score(surface, **art, view);
        } else {
            REQUIRE(kind == "hall");
            const auto file = read_bytes(input);
            auto hall = sim::HallOfFame::parse(file);
            REQUIRE(hall);
            auto art = ui::load_hall_art(assets);
            if (!art) {
                WARN(art.error());
            }
            REQUIRE(art);
            const ui::HallGlow glow = place < 0 ? ui::HallGlow{} : ui::HallGlow(static_cast<std::size_t>(place), phase);
            ui::draw_hall(surface, **art, *hall, {}, nullptr, glow);
        }
        CHECK(compare(surface, capture_path, ignore) <= max_differ);
        ++checked;
    }
    CHECK(checked > 0);
}
