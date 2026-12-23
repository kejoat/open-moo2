// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the council screens with DOSBox captures of the original (docs/re/council-screens.md; needs
// the player's own data, owner's PC only). Runs when MOO2_LBX_DIR names the data folder and OPENMOO2_COUNCIL_CASES a
// local text file with one case per line:
//
//   council <capture.png> stage=<name> leaders=<first>,<second> races=<r0>,<r1> voters=<race>,<race>,... [hover=<row>]
//           [vote=<0..2>] [winner=<0|1|-1>] [human=<0|1>] [stardate=<x10>] [racenames=<r0>,<r1>] [step=<n>
//           messages=<m,..>] [max_differ=<n>] [ignore=x,y,w,h]...
//
// `stage` is a CouncilStage name (opening, speech, vote_menu, vote_cast, result, answer_menu, no_result, refused),
// `human=1` makes the first candidate the human. The leaders' names come from the case file (a local file: they are the
// player's data and never belong into the repository). Without the frames of the animated pictures only the pixels in
// the three text colours of either picture are compared (the outline and the background are not), outside the `ignore`
// rectangles. With them every pixel counts:
//
//   chamber=<0..9> heads=<frame of every seat> banners=<frame>,<frame> cand=<empire>,<empire> empires=<of every voter>
//   total=<votes> tally=<a>,<b> own=<the human's votes> [figure=<0..9>]
//   [steps=<seat or -1>:<empire>:<choice>:<votes>,... at=<n>]
//
// These are the original's own counters and votes at the moment of the capture, read from its memory. The human is
// empire 0; `steps` are the votes of the others in their order and `at` the one shown (stage ai_vote).
#include <algorithm>
#include <array>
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
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/council_screen.hpp"

using namespace openmoo2;

namespace {

// Splits at `sep`.
std::vector<std::string> split(const std::string& text, char sep) {
    std::vector<std::string> out;
    std::stringstream in(text);
    std::string part;
    while (std::getline(in, part, sep)) {
        out.push_back(part);
    }
    return out;
}

// The council stage named in a case file.
ui::CouncilStage stage_of(const std::string& name) {
    static const std::map<std::string, ui::CouncilStage> names{
        {"opening", ui::CouncilStage::opening},     {"speech", ui::CouncilStage::speech},
        {"vote_menu", ui::CouncilStage::vote_menu}, {"vote_cast", ui::CouncilStage::vote_cast},
        {"result", ui::CouncilStage::result},       {"answer_menu", ui::CouncilStage::answer_menu},
        {"no_result", ui::CouncilStage::no_result}, {"ceremony", ui::CouncilStage::ceremony},
        {"refused", ui::CouncilStage::refused},     {"ai_vote", ui::CouncilStage::ai_vote},
    };
    const auto it = names.find(name);
    REQUIRE(it != names.end());
    return it->second;
}

}  // namespace

TEST_CASE("council screens: equal DOSBox captures of the original (needs MOO2_LBX_DIR)", "[ui][council][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_COUNCIL_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_COUNCIL_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string kind;
        std::string capture_path;
        words >> kind >> capture_path;
        std::map<std::string, std::string> opt;
        std::vector<render::Rect> ignore;
        std::string word;
        while (words >> word) {
            const auto eq = word.find('=');
            REQUIRE(eq != std::string::npos);
            const std::string key = word.substr(0, eq);
            if (key == "ignore") {
                const auto v = split(word.substr(eq + 1), ',');
                REQUIRE(v.size() == 4);
                ignore.push_back({std::stoi(v[0]), std::stoi(v[1]), std::stoi(v[2]), std::stoi(v[3])});
            } else {
                opt[key] = word.substr(eq + 1);
            }
        }
        // The leaders' names may contain blanks: they are joined with '_' in the case file.
        auto leaders = split(opt["leaders"], ',');
        REQUIRE(leaders.size() == 2);
        for (std::string& l : leaders) {
            std::replace(l.begin(), l.end(), '_', ' ');
        }
        const auto races = split(opt["races"], ',');
        REQUIRE(races.size() == 2);
        sim::CouncilView view;
        const bool human = opt.contains("human") ? opt["human"] == "1" : true;
        view.candidate = {human ? 0 : 1, 2};
        view.human = 0;
        view.human_is_candidate = human;
        view.candidate_leader = {leaders[0], leaders[1]};
        view.candidate_race = {std::stoi(races[0]), std::stoi(races[1])};
        if (opt.contains("racenames")) {  // as the empires' records have them
            const auto names = split(opt["racenames"], ',');
            REQUIRE(names.size() == 2);
            view.candidate_race_name = {names[0], names[1]};
        }
        view.human_race = view.candidate_race[0];
        view.human_leader = leaders[0];
        const auto list_of = [&](const std::string& key) {
            std::vector<int> out;
            for (const std::string& n : split(opt.contains(key) ? opt[key] : "", ',')) {
                out.push_back(std::stoi(n));
            }
            return out;
        };
        const auto pair_of = [&](const std::string& key, std::array<int, 2> other) {
            const std::vector<int> v = list_of(key);
            REQUIRE((v.empty() || v.size() == 2));
            return v.empty() ? other : std::array<int, 2>{v[0], v[1]};
        };
        view.candidate = pair_of("cand", view.candidate);
        view.human_votes = opt.contains("own") ? std::stoi(opt["own"]) : 1;
        view.total = opt.contains("total") ? std::stoi(opt["total"]) : 1;
        view.tally = pair_of("tally", {0, 0});
        view.stardate_x10 = opt.contains("stardate") ? std::stoll(opt["stardate"]) : 35030;
        int empire = 3;
        if (opt.contains("voters")) {
            for (const std::string& r : split(opt["voters"], ',')) {
                sim::CouncilVoterView v;
                v.empire = empire++;
                v.race = std::stoi(r);
                v.votes = 1;
                view.voters.push_back(v);
            }
        }
        if (const auto empires = list_of("empires"); !empires.empty()) {
            REQUIRE(empires.size() == view.voters.size());
            for (std::size_t k = 0; k < empires.size(); ++k) {
                view.voters[k].empire = empires[k];
                if (empires[k] == view.human) {
                    view.human_race = view.voters[k].race;
                }
            }
        }
        auto art = ui::load_council_art(assets, view);
        if (!art) {
            WARN(art.error());
        }
        REQUIRE(art);
        ui::CouncilState state;
        state.stage = stage_of(opt["stage"]);
        state.vote = opt.contains("vote") ? std::stoi(opt["vote"]) : 2;
        state.hover = opt.contains("hover") ? std::stoi(opt["hover"]) : -1;
        state.outcome.winner = opt.contains("winner") ? std::stoi(opt["winner"]) : -1;
        if (state.outcome.winner >= 0) {
            state.outcome.winner = view.candidate[static_cast<std::size_t>(state.outcome.winner)];
        }
        state.outcome.tally = pair_of("tally", {1, 1});
        const bool whole = opt.contains("chamber");
        if (whole) {
            state.chamber_frame = static_cast<std::size_t>(std::stoi(opt["chamber"]));
            const auto heads = list_of("heads");
            REQUIRE(heads.size() == view.voters.size());
            for (std::size_t k = 0; k < heads.size(); ++k) {
                state.head_frame[k] = static_cast<std::size_t>(heads[k]);
            }
            const auto banners = pair_of("banners", {0, 0});
            state.banner_frame = {static_cast<std::size_t>(banners[0]), static_cast<std::size_t>(banners[1])};
        }
        for (const std::string& s : split(opt["steps"], ',')) {
            const auto v = split(s, ':');
            REQUIRE(v.size() == 4);
            state.steps.push_back({std::stoi(v[0]), std::stoi(v[1]), std::stoi(v[2]), std::stoi(v[3])});
        }
        state.step = opt.contains("at") ? static_cast<std::size_t>(std::stoi(opt["at"])) : 0;
        state.still = opt.contains("still");  // animations off: every pixel counts, not only the texts
        if (opt.contains("step")) {
            state.ceremony_step = static_cast<std::size_t>(std::stoi(opt["step"]));
        }
        if (opt.contains("messages")) {
            for (const std::string& m : split(opt["messages"], ',')) {
                state.ceremony_messages.push_back(std::stoi(m));
            }
        }
        if (opt.contains("figure")) {
            state.figure_frame.assign(state.ceremony_step + 1, static_cast<std::size_t>(std::stoi(opt["figure"])));
        }
        ui::Surface surface;
        ui::draw_council(surface, **art, view, state);

        std::vector<std::uint8_t> bytes;
        {
            std::ifstream in(content::from_utf8(capture_path), std::ios::binary);
            bytes.assign(std::istreambuf_iterator<char>(in), {});
        }
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        const formats::Palette pal = surface.rgb_palette();
        if (const std::string dump = content::environment_variable("OPENMOO2_COUNCIL_DUMP"); !dump.empty()) {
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
            std::ofstream file(
                content::from_utf8(dump) /
                    (std::filesystem::path(content::from_utf8(capture_path)).stem().string() + "-ours.png"),
                std::ios::binary);
            file.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));  // NOLINT
        }
        int equal = 0;
        int differ = 0;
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
                const auto is_text = [](std::uint8_t r, std::uint8_t g, std::uint8_t b) {
                    return (r == 239 && g == 162 && b == 12) || (r == 255 && g == 178 && b == 8) ||
                           (r == 69 && g == 45 && b == 4);
                };
                if (!whole && !state.still && !is_text(c.r, c.g, c.b) &&
                    !is_text(png->rgb[at], png->rgb[at + 1], png->rgb[at + 2])) {
                    continue;
                }
                if (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) {
                    ++equal;
                } else {
                    ++differ;
                    ++blocks[{y / 32 * 32, x / 32 * 32}];
                }
            }
        }
        std::ostringstream where;
        for (const auto& [k, v] : blocks) {
            where << " (y" << k.first << " x" << k.second << "):" << v;
        }
        WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ in" << where.str());
        const int max_differ = opt.contains("max_differ") ? std::stoi(opt["max_differ"]) : 0;
        CHECK(differ <= max_differ);
        ++checked;
    }
    CHECK(checked > 0);
}
