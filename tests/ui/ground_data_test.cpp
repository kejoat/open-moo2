// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the ground combat screen with DOSBox captures of the original (needs the player's own data
// and saves, owner's PC only; docs/re/ground-combat-screen.md "Comparison"). Runs when MOO2_LBX_DIR names the data
// folder and OPENMOO2_GROUND_CASES a local text file with one case per line:
//
//   <save.GAM> <colony> <capture.png> fight|won|lost <planet name, spaces as _> <attacker race> [key=value]...
//
// The save is the original's game around the invasion (the colony exists); `fight` is the screen while both sides fight
// (the title of the fight), `won` / `lost` after it. Keys:
//   atk= / def=  class:count:hits:strength,... of a side block
//   items=       armour:stat:rifle:stat of both sides
//   hidden=      attacker:defender:0:0, the part of the strengths that the boxes do not show (block byte +0x33)
//   ignore=      x,y,w,h: a rectangle that is not compared
//   pop=         the population of the colony after the attack, which left no building; without it no house is drawn
//   run=         <generator before the fight>:<generator when the screen opens>:<pass counter then>:<passes>, the
//   states
//                as hexadecimal numbers: the fight is replayed up to that pass; without it no troops are drawn
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/ground_screen.hpp"
#include "openmoo2/ui/landing_screen.hpp"

using namespace openmoo2;

namespace {

// "a:b:c:d" -> four numbers.
std::array<int, 4> four_numbers(const std::string& text) {
    std::array<int, 4> v{};
    std::stringstream in(text);
    std::string part;
    for (int& n : v) {
        REQUIRE(std::getline(in, part, ':'));
        n = std::stoi(part);
    }
    return v;
}

bool inside(const std::vector<render::Rect>& rects, render::Point p) {
    for (const render::Rect& r : rects) {
        if (r.contains(p)) {
            return true;
        }
    }
    return false;
}

int differences(const ui::Surface& surface, const formats::RgbImage& png, const std::vector<render::Rect>& ignore,
                render::Point* first) {
    const formats::Palette pal = surface.rgb_palette();
    int differ = 0;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            if (inside(ignore, {x, y})) {
                continue;
            }
            const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
            const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
            if (png.rgb[at] != c.r || png.rgb[at + 1] != c.g || png.rgb[at + 2] != c.b) {
                if (differ == 0 && first != nullptr) {
                    *first = {x, y};
                }
                ++differ;
            }
        }
    }
    return differ;
}

}  // namespace

TEST_CASE("ground combat screen: the model's picture sizes are those of the player's files (needs MOO2_LBX_DIR)",
          "[ui][ground][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    for (const bool alt : {false, true}) {
        ui::GroundSideArt side{};
        side.alt_armour = alt;
        auto art =
            ui::load_ground_art(assets, std::make_shared<ui::ColonyScreenArt>(), sim::ColonyView{}, {side, side});
        REQUIRE(art);
        for (int s = 0; s < 2; ++s) {
            for (int cls = s == 0 ? 1 : 0; cls < 4; ++cls) {
                for (int state = 1; state <= 5; ++state) {
                    INFO("side " << s << " class " << cls << " state " << state << " other armour " << alt);
                    const auto& frames = (*art)->units[static_cast<std::size_t>(s)][static_cast<std::size_t>(cls)]
                                                      [static_cast<std::size_t>(state) - 1];
                    const ui::GroundAnim a = ui::ground_anim(s, static_cast<ui::UnitState>(state), cls, alt);
                    REQUIRE(std::cmp_equal(frames.size(), a.frames));
                    CHECK(frames[0]->size.w == a.w);
                    CHECK(frames[0]->size.h == a.h);
                }
            }
        }
    }
}

TEST_CASE("ground combat screen: the frame equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][ground][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_GROUND_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_GROUND_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    auto e_strings = assets.e_strings();
    REQUIRE(e_strings);
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string save_path, capture_path, kind, planet, race;
        unsigned colony = 0;
        words >> save_path >> colony >> capture_path >> kind >> planet >> race;
        std::replace(planet.begin(), planet.end(), '_', ' ');
        std::vector<render::Rect> ignore;
        std::string word;
        std::string atk, def, items, run, hidden;
        int population = -1;
        while (words >> word) {
            if (word.rfind("atk=", 0) == 0 || word.rfind("def=", 0) == 0 || word.rfind("items=", 0) == 0) {
                (word[0] == 'a' ? atk : word[0] == 'd' ? def : items) = word.substr(word.find('=') + 1);
                continue;
            }
            if (word.rfind("hidden=", 0) == 0) {
                hidden = word.substr(7);
                continue;
            }
            if (word.rfind("pop=", 0) == 0) {
                population = std::stoi(word.substr(4));
                continue;
            }
            if (word.rfind("run=", 0) == 0) {
                run = word.substr(4);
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
        INFO(line);
        REQUIRE((kind == "fight" || kind == "won" || kind == "lost"));
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        REQUIRE(colony < save->colonies.size());
        const std::uint8_t owner = save->colonies[colony].owner;
        auto view = save::to_colony_view(*save, static_cast<std::uint16_t>(colony), owner);
        REQUIRE(view);
        auto colony_art = ui::load_colony_screen_art(assets, *view);
        REQUIRE(colony_art);
        std::size_t attacker = 0;
        while (attacker + 1 < save->players.size() && save->players[attacker].race != race) {
            ++attacker;
        }
        const auto colour = [&](std::size_t player) -> std::uint8_t {
            return save->players[player].raw[save::kPlayerColourOffset] & 7U;
        };
        view->population = static_cast<std::uint8_t>(std::max(population, 0));
        view->buildings.fill(false);
        const auto look = [&](std::size_t player) {
            const auto& raw = save->players[player].raw;
            return ui::GroundSideArt{colour(player), raw[0x25], raw[0x12F] == 3, raw[0x1A7] == 3};
        };
        auto art = ui::load_ground_art(assets, *colony_art, *view, {look(attacker), look(owner)});
        REQUIRE(art);
        ui::GroundArt shown = **art;
        if (population < 0) {
            shown.buildings = {};
        }
        ui::GroundFacts facts{.planet_name = planet, .race = race};
        const std::array<std::size_t, 2> who{attacker, owner};
        for (std::size_t s = 0; s < 2; ++s) {
            facts.alt_armour_name[s] = save->players[who[s]].raw[0x12F] == 3;
            facts.alt_infantry_name[s] = save->players[who[s]].raw[0x1A7] == 3;
        }
        const ui::GroundTexts texts = ui::ground_texts(**e_strings, facts);
        sim::InvasionResult fight;
        // atk= / def= "class:count:hits:strength,..." of the side's block; items= "armour id:stat:rifle id:stat"
        const auto fill = [&](sim::ground::Block& b, const std::string& spec) {
            std::stringstream list(spec);
            std::string entry;
            while (std::getline(list, entry, ',')) {
                const auto [cls, count, hits, strength] = four_numbers(entry);
                b[static_cast<std::size_t>(0xA + 2 * cls)] = static_cast<std::uint8_t>(count);
                b[static_cast<std::size_t>(0x12 + cls)] = static_cast<std::uint8_t>(hits);
                b[static_cast<std::size_t>(2 + 2 * cls)] = static_cast<std::uint8_t>(strength);
                b[static_cast<std::size_t>(3 + 2 * cls)] = static_cast<std::uint8_t>(strength < 0 ? 0xFF : 0);
            }
            while (b[0x16] < 4 && sim::ground::word(b, 0xAU + 2U * b[0x16]) == 0) {
                ++b[0x16];  // the class that fights
            }
            b[0x18] = 0xFF;
            b[0x19] = 0xFF;
            const auto [armour, armour_stat, rifle, rifle_stat] =
                items.empty() ? std::array<int, 4>{} : four_numbers(items);
            b[0x29] = static_cast<std::uint8_t>(armour);
            b[0x2A] = static_cast<std::uint8_t>(armour_stat);
            b[0x2D] = static_cast<std::uint8_t>(rifle);
            b[0x2E] = static_cast<std::uint8_t>(rifle_stat);
        };
        fill(fight.attacker, atk);
        fill(fight.defender, def);
        if (!hidden.empty()) {
            const auto parts = four_numbers(hidden);
            fight.attacker[0x33] = static_cast<std::uint8_t>(parts[0]);
            fight.defender[0x33] = static_cast<std::uint8_t>(parts[1]);
        }
        if (!run.empty()) {
            // the fight itself ends with the side that lost
        } else if (kind == "won") {
            fight.defender[0x16] = 4;
        } else if (kind == "lost") {
            fight.attacker[0x16] = 4;
        }
        ui::GroundModel::Setup setup{.horizon = ui::kGroundHorizon, .alt_armour = (*art)->alt_armour};
        int passes = kind == "fight" ? 0 : 1;  // the end title comes with the pass after the fight
        if (!run.empty()) {
            std::stringstream numbers(run);
            char colon = 0;
            int counter = 0;
            numbers >> std::hex >> fight.seed >> colon >> fight.screen_seed >> colon >> std::dec >> counter >> colon >>
                passes;
            REQUIRE(numbers);
            setup.counter = static_cast<std::int16_t>(counter);
        }
        ui::GroundModel model(fight, setup);
        for (int i = 0; i < passes; ++i) {
            model.pass();
        }
        CHECK(model.end_title() == (kind != "fight"));
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        ui::Surface surface;
        auto names = assets.tech_names();
        REQUIRE(names);
        const std::array<std::vector<ui::GroundLine>, 2> lines{
            ui::ground_item_lines(fight.attacker, **names, **e_strings, ""),
            ui::ground_item_lines(fight.defender, **names, **e_strings, "")};
        ui::draw_ground_scene(surface, shown, texts, model, lines);
        if (!run.empty()) {
            ui::draw_ground_troops(surface, **art, model);
        }
        render::Point first{-1, -1};
        const int differ = differences(surface, *png, ignore, &first);
        if (const std::string dump = content::environment_variable("OPENMOO2_GROUND_DUMP"); !dump.empty()) {
            const formats::Palette pal = surface.rgb_palette();
            std::vector<std::uint8_t> rgb(640 * 480 * 3);
            for (std::size_t i = 0; i < 640 * 480; ++i) {
                const formats::Rgb c = pal.colors[surface.pixels().at(
                    {static_cast<std::int32_t>(i % 640), static_cast<std::int32_t>(i / 640)})];
                rgb[3 * i] = c.r;
                rgb[3 * i + 1] = c.g;
                rgb[3 * i + 2] = c.b;
            }
            const auto out = formats::encode_png_rgb(640, 480, rgb);
            const std::filesystem::path name = content::from_utf8(capture_path).stem();
            std::ofstream(content::from_utf8(dump) / (name.string() + "-remake.png"), std::ios::binary)
                .write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
        }
        INFO("differing pixels " << differ << ", first at " << first.x << "," << first.y);
        CHECK(differ == 0);
        ++checked;
    }
    CHECK(checked > 0);
}
