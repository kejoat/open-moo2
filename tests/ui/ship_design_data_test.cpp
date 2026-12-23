// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the ship design screen with DOSBox captures of the original (needs the player's own data and
// saves, owner's PC only; docs/re/ship-design-screen.md "Verification"). Runs when MOO2_LBX_DIR names the data folder
// and OPENMOO2_DESIGN_CASES a local text file with one case per line:
//
//   <save.GAM> <capture.png> slot=N|refit=SHIP [ignore=x,y,w,h]... [filter=BITS] [renamed=1]
//       [steps=STEP|STEP...] [template=HEX] [stored=HEX [price=N]]        (all on one line)
//
// `slot=` is the design slot the capture shows (0..4), `refit=` instead the index of the ship that is refitted.
// `steps=` is the input given before the capture (#246): `x:y` a left click, `r:x:y` a right click, `m:x:y` a pointer
// move, `k:TEXT` or `k:{ENTER}` keys, `w:SECONDS` nothing here; the pointer then rests at (330,10). `filter=` are the
// weapon box's switches at the start (beams 1, missiles 2, bombs 4, specials 8), `renamed=1` says that the name was
// changed before (the original keeps that from the last opening of the screen). Every pixel of the 640x480 screen is
// compared with the capture except the `ignore` rectangles (the mouse pointer of the capture, for instance); lights and
// the text cursor run, so the best moment of the next seconds counts. `template=` is the original's working copy of the
// design at that moment, compared byte by byte. With `stored=` the steps end with BUILD: the 99 bytes the original
// stored are compared with what the order of the design stores (for a refit: with the design the ship gets, `price=` is
// what the build queue then shows), the picture is not.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/ship_design_screen.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"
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

// Plays one scripted step of a case into the screen.
void replay(ui::ShipDesignScreen& screen, const std::string& step) {
    using Type = ui::InputEvent::Type;
    const auto point = [](const std::string& text) {
        const std::size_t colon = text.find(':');
        return render::Point{std::stoi(text.substr(0, colon)), std::stoi(text.substr(colon + 1))};
    };
    ui::InputEvent e;
    if (step.rfind("w:", 0) == 0) {
        return;
    }
    if (step.rfind("k:", 0) == 0) {
        e.type = Type::key_down;
        const std::string keys = step.substr(2);
        if (keys == "{ENTER}" || keys == "{ESC}" || keys == "{BKSP}") {
            e.key = keys == "{ENTER}" ? ui::Key::enter : keys == "{ESC}" ? ui::Key::escape : ui::Key::backspace;
            screen.handle(e);
            return;
        }
        for (const char c : keys) {
            e.key = ui::Key::character;
            e.shift = c >= 'A' && c <= 'Z';
            e.character = e.shift ? static_cast<char>(c - 'A' + 'a') : c;
            screen.handle(e);
        }
        return;
    }
    const bool right = step.rfind("r:", 0) == 0;
    const bool move = step.rfind("m:", 0) == 0;
    const bool hold = step.rfind("d:", 0) == 0;  // the left button goes down and stays down
    const bool let_go = step.rfind("u:", 0) == 0;
    e.pos = point(right || move || hold || let_go ? step.substr(2) : step);
    e.type = Type::mouse_move;
    screen.handle(e);
    if (hold || let_go) {
        e.button = ui::MouseButton::left;
        e.type = hold ? Type::mouse_down : Type::mouse_up;
        screen.handle(e);
    } else if (!move) {
        e.button = right ? ui::MouseButton::right : ui::MouseButton::left;
        e.type = Type::mouse_down;
        screen.handle(e);
        e.type = Type::mouse_up;
        screen.handle(e);
    }
}

}  // namespace

TEST_CASE("ship design screen: the screen equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][ship_design][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_DESIGN_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_DESIGN_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    const auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto rule_file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(rule_file.has_value());
    const auto turn_rules = sim::TurnRules::from_rule_file(*rule_file);
    REQUIRE(turn_rules.has_value());
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto names = content::load_ship_names(files);
    REQUIRE(names);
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
        int slot = 0;
        int refit = -1;
        auto memory = std::make_shared<ui::DesignScreenMemory>();
        std::vector<std::string> steps;
        std::string expected;
        std::string stored;
        int price = -1;
        std::string word;
        while (words >> word) {
            if (word.rfind("slot=", 0) == 0) {
                slot = std::stoi(word.substr(5));
            } else if (word.rfind("refit=", 0) == 0) {
                refit = std::stoi(word.substr(6));
            } else if (word.rfind("filter=", 0) == 0) {
                const int filter = std::stoi(word.substr(7));
                memory->filter = {.beams = (filter & 1) != 0,
                                  .missiles = (filter & 2) != 0,
                                  .bombs = (filter & 4) != 0,
                                  .specials = (filter & 8) != 0};
            } else if (word.rfind("renamed=", 0) == 0) {
                memory->name_changed = word == "renamed=1";
            } else if (word.rfind("template=", 0) == 0) {
                expected = word.substr(9);
            } else if (word.rfind("stored=", 0) == 0) {
                stored = word.substr(7);
            } else if (word.rfind("price=", 0) == 0) {
                price = std::stoi(word.substr(6));
            } else if (word.rfind("steps=", 0) == 0) {
                std::stringstream list(word.substr(6));
                std::string step;
                while (std::getline(list, step, '|')) {
                    steps.push_back(step);
                }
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
        auto design = refit < 0 ? save::to_design_editor(*save, block->current_player, slot, rules->design,
                                                         rules->combat, *names, save_path)
                                : save::to_refit_editor(*save, block->current_player, static_cast<std::uint16_t>(refit),
                                                        rules->design, rules->combat, *names, save_path);
        REQUIRE(design);
        auto art = ui::load_ship_design_art(assets, {design->view()});
        if (!art) {
            FAIL(art.error());
        }
        if (!stored.empty()) {
            std::optional<sim::DesignEditor> built;
            ui::ShipDesignScreen screen(*design, *art, ui::ShipDesignScreen::Open{}, [&](const sim::DesignEditor& d) {
                built = d;
                return ui::Transition::pop();
            });
            screen.set_memory(memory);
            for (const std::string& step : steps) {
                replay(screen, step);
            }
            INFO(capture_path << " (stored design)");
            REQUIRE(built.has_value());
            std::array<std::uint8_t, 99> record = built->record();
            if (refit < 0) {
                auto state = save::to_turn_state(*save, save_path);
                REQUIRE(state);
                const sim::CommandResult r = sim::apply_command(
                    *state, *turn_rules,
                    {.player = block->current_player,
                     .order = sim::StoreDesign{.slot = static_cast<std::uint8_t>(slot), .design = built->spec()}});
                INFO(r.message);
                REQUIRE(r.ok());
                for (int k = 0; k < 99; ++k) {
                    record[static_cast<std::size_t>(k)] =
                        static_cast<std::uint8_t>(state->players.u8(block->current_player, 0x326 + 99 * slot + k));
                }
            }
            std::string hex;
            for (const std::uint8_t b : record) {
                hex += std::format("{:02x}", b);
            }
            CHECK(hex == stored);
            if (price >= 0) {
                CHECK(built->refit_price() == price);
            }
            ++checked;
            continue;
        }
        // The text under an open box keeps the shade it had at the click: `wait` finds the moment.
        const auto play = [&](int wait) {
            auto screen =
                std::make_unique<ui::ShipDesignScreen>(*design, *art, ui::ShipDesignScreen::Open{},
                                                       [](const sim::DesignEditor&) { return ui::Transition::pop(); });
            screen->set_memory(std::make_shared<ui::DesignScreenMemory>(*memory));
            ui::Surface surface;
            for (int k = 0; k < wait; ++k) {
                screen->tick();
            }
            for (const std::string& step : steps) {
                replay(*screen, step);
                screen->draw(surface);
                speed_test::expect_draw_is_still(*screen, surface);
            }
            if (!steps.empty()) {
                replay(*screen, "m:330:10");
            }
            return screen;
        };
        auto screen = play(0);
        if (!expected.empty()) {
            std::string diff;
            bool name_ended = false;
            // From 0xF5 on: what fits and how many, worked out again for every list the original shows.
            for (std::size_t k = 0; k < 0xF5 && 2 * k + 1 < expected.size(); ++k) {
                const int want = std::stoi(expected.substr(2 * k, 2), nullptr, 16);
                const int got = screen->design().raw().u8(0, static_cast<int>(k));
                // Behind the end of the name the original keeps letters of earlier ones; BUILD copies only the name.
                if (k < 16 && name_ended) {
                    continue;
                }
                name_ended = want == 0 && got == 0;
                if (want != got) {
                    diff += std::format(" {:#x}:{:02x}!={:02x}", k, got, want);
                }
            }
            INFO(capture_path << " template (offset: here != original)" << diff);
            CHECK(diff.empty());
        }
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        int equal = 0;
        int differ = 640 * 480;
        render::Point first{-1, -1};
        // One moment is enough for a still picture; after input the lights and the cursor may be anywhere.
        constexpr int kMoments = 15;
        constexpr int kShades = 10;
        for (int moment = 0; moment < (steps.empty() ? 1 : kMoments * kShades) && differ > 0; ++moment) {
            if (moment > 0 && moment % kMoments == 0) {
                screen = play(4 * moment / kMoments);
            }
            ui::Surface surface;
            screen->draw(surface);
            speed_test::expect_draw_is_still(*screen, surface);
            for (int k = 0; k < 4; ++k) {  // every animation step lasts at least as long
                screen->tick();
            }
            const formats::Palette pal = surface.rgb_palette();
            int same = 0;
            int other = 0;
            render::Point at_first{-1, -1};
            for (std::int32_t y = 0; y < 480 && other < differ; ++y) {
                for (std::int32_t x = 0; x < 640; ++x) {
                    if (inside(ignore, {x, y})) {
                        continue;
                    }
                    const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                    const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                    if (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) {
                        ++same;
                    } else {
                        if (other == 0) {
                            at_first = {x, y};
                        }
                        ++other;
                    }
                }
            }
            if (other < differ) {
                equal = same;
                differ = other;
                first = at_first;
                if (const std::string dump = content::environment_variable("OPENMOO2_DESIGN_DUMP"); !dump.empty()) {
                    std::vector<std::uint8_t> rgb;
                    for (std::int32_t y = 0; y < 480; ++y) {
                        for (std::int32_t x = 0; x < 640; ++x) {
                            const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                            rgb.insert(rgb.end(), {c.r, c.g, c.b});
                        }
                    }
                    const auto name = content::from_utf8(capture_path).stem().string() + ".rgb";
                    std::ofstream(content::from_utf8(dump) / name, std::ios::binary)
                        .write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
                }
            }
        }
        INFO(save_path << " vs " << capture_path << ": " << equal << " equal, " << differ << " differ (first at "
                       << first.x << "," << first.y << ")");
        CHECK(differ == 0);
        CHECK(equal > 150000);  // the ignore rectangles must not hide most of the screen
        WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ");
        ++checked;
    }
    CHECK(checked > 0);
}
