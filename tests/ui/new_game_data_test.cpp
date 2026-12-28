// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the new-game screens with DOSBox captures of the original (needs the player's own data,
// owner's PC only; docs/re/new-game.md "Verification"). Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_NEWGAME_CASES a local text file with one case per line:
//
//   menu    <capture.png> [hover=n] [credits=step] [opening=picture] [ignore=x,y,w,h]...
//   options <capture.png> [settings=difficulty,size,age,players,tech,tactical,events,antarans] [pressed=n]
//                         [ignore=x,y,w,h]...
//   race    <capture.png> [highlight=n] [picture=1] [last=NAME,p0,...,p30] [ignore=x,y,w,h]...
//           picture=1: the custom race's picture choice; last: with the button of the last custom race, its 31 picks
//           (sim::CustomRace::to_picks) and the original's sentence
//   galaxy  <capture.png> seed=N,size,age,players,difficulty races=r0,r1,... [ignore=x,y,w,h]...
//           the galaxy map at the start of a new game: our generator + new_game_galaxy_view + draw_galaxy_map;
//           optional banner=N (empire colour, default 0) and hole=N (black hole animation frame, default 0)
//           prompt=TEXT [cursor=1] draws the home star name prompt over it with that field text ('_' = space;
//           '@' = the human race's home star name)
//           every kind takes fade=N (0..10): the picture is shown at fade level N (palette values times N / 10)
//   ruler   <capture.png> race=N name=TEXT [cursor=1] [after=custom] [ignore=x,y,w,h]...   (TEXT: '_' stands for a
//   space) banner  <capture.png> race=N [after=custom] [ignore=x,y,w,h]... custom  <capture.png> race=N|clear
//   [name=TEXT] [clicks=T,T,...] [ignore=x,y,w,h]...
//           the custom race screen: starts from the picks of premade race N (or cleared); a click token is sG.O (stat
//           group G option O), gI (government I) or aI (ability I), `accept` (the accept button: refused below 0
//           picks); a refused click or accept shows its box, box=N sets the step of its lights (0..6) (every kind)
//           tolerance=N: a colour channel may differ by N (palette entries left by earlier screens)
//
// The mouse pointer is ignored through ignore= rectangles in the case file; every other pixel of the 640x480 screen
// must be equal.
#include "openmoo2/content/new_game_data.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/galaxy_inputs.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/new_game_screens.hpp"

using namespace openmoo2;

namespace {

// A comma separated list of numbers.
std::vector<int> numbers(const std::string& text) {
    std::vector<int> out;
    std::stringstream ss(text);
    std::string part;
    while (std::getline(ss, part, ',')) {
        out.push_back(std::stoi(part));
    }
    return out;
}

// True when the pixel lies in one of the ignored rectangles.
bool inside(const std::vector<render::Rect>& rects, render::Point p) {
    for (const render::Rect& r : rects) {
        if (r.contains(p)) {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST_CASE("new game screens: the layers equal DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][newgame][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_NEWGAME_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_NEWGAME_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    const auto game_rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(game_rules);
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
        std::vector<render::Rect> ignore;
        ui::Surface surface;
        std::string word;
        std::vector<std::string> options;
        while (words >> word) {
            options.push_back(word);
        }
        const auto value = [&](const std::string& key) -> std::string {
            for (const std::string& o : options) {
                if (o.starts_with(key + "=")) {
                    return o.substr(key.size() + 1);
                }
            }
            return {};
        };
        for (const std::string& o : options) {
            if (o.starts_with("ignore=")) {
                const auto v = numbers(o.substr(7));
                REQUIRE(v.size() == 4);
                ignore.push_back({v[0], v[1], v[2], v[3]});
            }
        }
        if (kind == "menu") {
            auto art = ui::load_main_menu_art(assets);
            REQUIRE(art);
            ui::MainMenuState state;
            if (!value("hover").empty()) {
                state.hover = static_cast<ui::MenuButton>(std::stoi(value("hover")));
            }
            if (!value("credits").empty()) {
                state.credit_step = std::stoi(value("credits"));
            }
            if (!value("opening").empty()) {
                state.opening = static_cast<std::size_t>(std::stoi(value("opening")));
            }
            ui::draw_main_menu(surface, **art, state);
        } else if (kind == "options") {
            auto art = ui::load_new_game_options_art(assets);
            REQUIRE(art);
            ui::NewGameOptionsState state;
            if (!value("settings").empty()) {
                const auto v = numbers(value("settings"));
                REQUIRE(v.size() == 8);
                state.settings = {static_cast<std::uint8_t>(v[0]),
                                  static_cast<std::uint8_t>(v[1]),
                                  static_cast<std::uint8_t>(v[2]),
                                  static_cast<std::uint8_t>(v[3]),
                                  static_cast<std::uint8_t>(v[4]),
                                  v[5] != 0,
                                  v[6] != 0,
                                  v[7] != 0};
            }
            if (!value("pressed").empty()) {
                state.pressed_button = static_cast<std::size_t>(std::stoi(value("pressed")));
            }
            ui::draw_new_game_options(surface, **art, state);
        } else if (kind == "race") {
            sim::LastRace last;
            if (const std::string text = value("last"); !text.empty()) {
                const std::size_t comma = text.find(',');
                last.name = text.substr(0, comma);
                const auto picks = numbers(text.substr(comma + 1));
                REQUIRE(picks.size() == last.picks.size());
                for (std::size_t k = 0; k < picks.size(); ++k) {
                    last.picks[k] = static_cast<std::int8_t>(picks[k]);
                }
            }
            auto art = value("last").empty()
                           ? ui::load_race_select_art(assets, game_rules->race)
                           : ui::load_race_select_art(assets, game_rules->race, last, sim::Halves::original);
            REQUIRE(art);
            ui::RaceSelectState state;
            if (!value("highlight").empty()) {
                state.highlight = static_cast<std::size_t>(std::stoi(value("highlight")));
            }
            state.picture_mode = value("picture") == "1";
            state.lit = value("lit") != "0";
            state.portrait_visible = value("noportrait") != "1";
            ui::draw_race_select(surface, **art, state);
        } else if (kind == "ruler") {
            auto art = ui::load_ruler_name_art(assets, static_cast<std::uint8_t>(std::stoi(value("race"))),
                                               value("after") == "custom");
            REQUIRE(art);
            ui::RulerNameState state;
            state.name = value("name");
            std::ranges::replace(state.name, '_', ' ');
            state.cursor_on = value("cursor") == "1";
            ui::draw_ruler_name(surface, **art, state);
        } else if (kind == "home-prompt") {
            // The box over the map, in the map's palette; `held=1`: the mouse button is down on ACCEPT (#954).
            auto art = ui::load_home_prompt_art(assets);
            REQUIRE(art);
            const auto map_palette = assets.font_palette(0);
            REQUIRE(map_palette);
            surface.set_palette((*map_palette)->colours);
            ui::HomeStarPromptScreen box(*art, value("name"), nullptr);
            box.draw(surface);
            const std::vector<ui::HeldButton> held = box.held_buttons();
            REQUIRE(held.size() == 1);
            REQUIRE(held[0].picture != nullptr);
            if (value("held") == "1") {
                surface.draw(*held[0].picture, held[0].at);
            }
        } else if (kind == "banner") {
            auto art = ui::load_banner_art(assets, static_cast<std::uint8_t>(std::stoi(value("race"))),
                                           value("after") == "custom");
            REQUIRE(art);
            ui::draw_banner_select(surface, **art);
        } else if (kind == "custom") {
            const auto data = content::load_new_game_data(files);
            REQUIRE(data);
            const bool cleared = value("race") == "clear";
            const std::uint8_t race = cleared ? 5 : static_cast<std::uint8_t>(std::stoi(value("race")));
            auto art = ui::load_custom_race_art(assets, game_rules->race, race);
            REQUIRE(art);
            ui::CustomRaceState state;
            state.race = cleared ? sim::CustomRace{} : sim::CustomRace::from_picks(data->picks[race]);
            state.name = value("name").empty() ? (*art)->race_name : value("name");
            std::stringstream tokens(value("clicks"));
            std::string token;
            while (std::getline(tokens, token, ',')) {
                REQUIRE(token.size() >= 2);
                sim::CustomRace shown;
                sim::CustomRace::Click result = sim::CustomRace::Click::done;
                if (token == "accept") {  // refused when the picks left are below 0 (the third box)
                    if (state.race.picks_left(game_rules->race) < 0) {
                        state.warning = (*art)->refusals[2];
                    }
                } else if (token[0] == 's') {
                    result = state.race.click_stat(game_rules->race, static_cast<std::size_t>(token[1] - '0'),
                                                   static_cast<std::size_t>(token[3] - '0'), &shown);
                } else if (token[0] == 'g') {
                    result = state.race.click_government(game_rules->race,
                                                         static_cast<std::size_t>(std::stoi(token.substr(1))), &shown);
                } else {
                    REQUIRE(token[0] == 'a');
                    result = state.race.click_ability(game_rules->race,
                                                      static_cast<std::size_t>(std::stoi(token.substr(1))), &shown);
                }
                // box=N: the capture was taken while the box of a refused click stood (the screen displays the state
                // with the click applied); without it the box was closed again and only the kept state shows.
                if (value("box").empty()) {
                    state.warning.clear();
                } else if (result == sim::CustomRace::Click::refused_penalties) {
                    state.race = shown;
                    state.warning = (*art)->refusals[1];
                } else if (result == sim::CustomRace::Click::refused_rock_eater) {
                    state.race = shown;
                    state.warning = (*art)->refusals[0];
                }
            }
            // box=N: the lights of the refusal box stand at step N (the capture's phase is not known: try 0..6)
            state.warning_frame = value("box").empty() ? 0 : std::stoi(value("box"));
            ui::draw_custom_race(surface, **art, state);
            if (!value("held").empty()) {  // a button held down: 0 clear, 1 accept
                const auto b = static_cast<std::size_t>(std::stoi(value("held")));
                surface.draw(*(*art)->pressed_buttons.at(b), b == 0 ? ui::kCustomClearAt : ui::kCustomAcceptAt);
            }
        } else if (kind == "galaxy") {
            const auto v = numbers(value("seed"));
            REQUIRE(v.size() == 5);
            const std::string seed_text = value("seed").substr(0, value("seed").find(','));
            std::vector<std::uint8_t> races;
            for (const int r : numbers(value("races"))) {
                races.push_back(static_cast<std::uint8_t>(r));
            }
            sim::NewGameSettings settings;
            settings.galaxy_size = static_cast<std::uint8_t>(v[1]);
            settings.galaxy_age = static_cast<std::uint8_t>(v[2]);
            settings.players = static_cast<std::uint8_t>(v[3]);
            settings.difficulty = static_cast<std::uint8_t>(v[4]);
            const auto data = content::load_new_game_data(files);
            REQUIRE(data);
            const auto inputs = content::load_galaxy_inputs(files);
            REQUIRE(inputs);
            const auto rules =
                content::load_galaxy_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
            REQUIRE(rules);
            std::vector<sim::RaceTraits> traits;
            for (const std::uint8_t r : races) {
                traits.push_back(data->traits[r]);
            }
            const auto gs =
                sim::make_galaxy_settings(settings, traits, static_cast<std::uint32_t>(std::stoull(seed_text)));
            const auto galaxy = sim::generate_galaxy(*rules, *inputs, gs);
            REQUIRE(galaxy);
            std::vector<std::string> homes;
            for (const std::uint8_t r : races) {
                homes.push_back(data->home_star_names[r]);
            }
            const auto banner = value("banner").empty() ? 0 : std::stoi(value("banner"));
            const sim::GalaxyView view =
                sim::new_game_galaxy_view(*galaxy, inputs->star_names, homes, static_cast<std::uint8_t>(banner));
            auto art = ui::load_galaxy_map_art(assets, view);
            REQUIRE(art);
            constexpr std::array<std::uint16_t, 4> kScale{10, 15, 20, 30};
            ui::MapViewport viewport = ui::MapViewport::whole_galaxy(kScale[settings.galaxy_size % 4],
                                                                     static_cast<std::int16_t>(settings.galaxy_size));
            viewport.black_hole_frame = static_cast<std::uint8_t>(value("hole").empty() ? 0 : std::stoi(value("hole")));
            viewport.turn_button = value("prompt").empty();
            ui::draw_galaxy_map(surface, **art, view, viewport);
            if (!value("prompt").empty()) {
                auto prompt_art = ui::load_home_prompt_art(assets);
                REQUIRE(prompt_art);
                ui::RulerNameState prompt_state;
                prompt_state.name = value("prompt") == "@" ? homes[0] : value("prompt");
                std::ranges::replace(prompt_state.name, '_', ' ');
                prompt_state.cursor_on = value("cursor") == "1";
                ui::draw_home_prompt(surface, **prompt_art, prompt_state);
            }
            // This view has no panel values (the case has no save to read them from).
            for (const render::Rect& r : std::vector<render::Rect>{{545, 25, 75, 17},
                                                                   {545, 90, 75, 30},
                                                                   {545, 175, 75, 20},
                                                                   {545, 250, 75, 20},
                                                                   {545, 325, 75, 20},
                                                                   {545, 385, 75, 32}}) {
                ignore.push_back(r);
            }
        } else {
            FAIL("unknown screen '" << kind << "' in " << cases_file);
        }
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        const formats::Palette pal = surface.rgb_palette(value("fade").empty() ? 10 : std::stoi(value("fade")));
        if (const std::string dump = content::environment_variable("OPENMOO2_NEWGAME_DUMP"); !dump.empty()) {
            std::vector<std::uint8_t> rgb;
            for (const std::uint8_t index : surface.pixels().pixels()) {
                rgb.insert(rgb.end(), {pal.colors[index].r, pal.colors[index].g, pal.colors[index].b});
            }
            const auto file = content::from_utf8(capture_path).filename().string();
            std::ofstream out(content::from_utf8(dump) / file, std::ios::binary);
            const auto png_bytes = formats::encode_png_rgb(640, 480, rgb);
            out.write(
                reinterpret_cast<const char*>(png_bytes.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
                static_cast<std::streamsize>(png_bytes.size()));
        }
        // tolerance=N: a channel may differ by N (the original keeps palette entries of earlier screens that the remake
        // does not have, and maps pictures to the nearest colour it has)
        const int tolerance = value("tolerance").empty() ? 0 : std::stoi(value("tolerance"));
        int equal = 0;
        int ignored = 0;
        int differ = 0;
        render::Point first{-1, -1};
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                if (std::abs(png->rgb[at] - c.r) <= tolerance && std::abs(png->rgb[at + 1] - c.g) <= tolerance &&
                    std::abs(png->rgb[at + 2] - c.b) <= tolerance) {
                    ++equal;
                } else if (inside(ignore, {x, y})) {
                    ++ignored;
                } else {
                    if (differ == 0) {
                        first = {x, y};
                    }
                    ++differ;
                }
            }
        }
        INFO(kind << " vs " << capture_path << ": " << equal << " equal, " << ignored << " ignored, " << differ
                  << " differ (first at " << first.x << "," << first.y << ")");
        CHECK(differ == 0);
        WARN(capture_path << " (" << kind << "): " << equal << " of 307200 pixels equal, " << ignored << " ignored, "
                          << differ << " differ (first at " << first.x << "," << first.y << ")");
        ++checked;
    }
    CHECK(checked > 0);
}

TEST_CASE("new game screens: the note of a closed race follows the language of now (#1920, needs MOO2_LBX_DIR)",
          "[ui][native][newgame][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    const auto game_rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(game_rules);
    ui::Assets assets(files);
    const auto art = ui::load_race_select_art(assets, game_rules->race);
    REQUIRE(art);
    ui::set_access_look({});  // whatever a test before has left
    ui::RaceSelectScreen screen(*art, [](std::uint8_t) { return ui::Transition::stay(); });
    std::array<bool, ui::kRaceButtons> closed{};
    closed[0] = true;
    screen.set_closed(closed, {.en = "This race is closed here.", .de = "Dieses Volk ist hier gesperrt."});
    const auto english = screen.state().closed_note.lines;
    REQUIRE_FALSE(english.empty());
    ui::Surface surface;
    ui::set_access_look({}, Language::german);
    screen.draw(surface);
    ui::set_access_look({});
    CHECK(screen.state().closed_note.lines != english);
}
