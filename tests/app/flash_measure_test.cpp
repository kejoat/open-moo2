// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Measures flashes by hand (#2438, docs/design/even-pictures.md "Flashes"): how often a second, and over how much of a
// view, the light of what the battles show goes up and down, at each speed of the animations and with "Calm pictures".
// Nothing here fails for a flash: a part of them is the original's own. MOO2_LBX_DIR names the data folder.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../flash_check.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/ground.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/ground_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tactical_beams.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

using namespace openmoo2;

namespace {

constexpr int kTicks = 60;  // a second

// One line of the table.
void tell(const std::string& name, const test::FlashCheck& check) {
    std::cout << std::format(
                     "{:<44} {:>6} pictures {:>6} new | {:>2} a second | {:.3f} of a view, near {:.3f} (at {}) | "
                     "blink {:.5f}\n",
                     name, check.pictures(), check.moved(), check.rate(), check.worst(), check.worst_near(),
                     check.worst_at(), check.blink())
              << std::flush;
}

// OPENMOO2_FLASH_PICTURES: a folder for single pictures, for looking at them.
void keep(const render::Rgba32Image& picture, const std::string& name) {
    const std::string folder = content::environment_variable("OPENMOO2_FLASH_PICTURES");
    if (folder.empty()) {
        return;
    }
    std::vector<std::uint8_t> rgb;
    for (std::size_t i = 0; i + 3 < picture.bytes.size(); i += 4) {
        rgb.insert(rgb.end(), {picture.bytes[i], picture.bytes[i + 1], picture.bytes[i + 2]});
    }
    const auto png = formats::encode_png_rgb(static_cast<std::uint32_t>(picture.size.w),
                                             static_cast<std::uint32_t>(picture.size.h), rgb);
    std::ofstream(content::from_utf8(folder) / (name + ".png"), std::ios::binary)
        .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
}

// The next picture of a screen; with a name it is kept.
void look_at(test::FlashCheck& check, const ui::Surface& surface, const std::string& name = {}) {
    render::Rgba32Image picture;
    render::to_rgba32(surface.pixels(), surface.rgb_palette(), picture);
    check.add(picture.bytes.data(), picture.size.w, picture.size.h, 4);
    if (!name.empty()) {
        keep(picture, name);
    }
}

// A screen in the program's own stack, at a speed of the animations.
test::FlashCheck watch(std::unique_ptr<ui::Screen> screen, int speed, int count) {
    ui::ScreenStack stack;
    stack.set_animation_speed(speed);
    stack.push(std::move(screen));
    test::FlashCheck check(kTicks);
    for (int n = 0; n < count && !stack.finished(); ++n) {
        stack.tick();
        ui::Surface surface;
        stack.draw(surface);
        look_at(check, surface);
    }
    return check;
}

// Every speed, without and with "Calm pictures".
template <class Look>
void each_way(const std::string& name, const Look& look) {
    for (const std::string_view how : {"", " calm"}) {
        AccessSettings access;
        access.calm = how == " calm";
        ui::set_access_look(access);
        for (const int speed : {100, 200, 400}) {
            tell(std::format("{} {} %{}", name, speed, how), look(speed));
        }
    }
    ui::set_access_look({});
}

}  // namespace

// The shield of a planet while ships fire at it without a pause: volleys of eight weapons that stay in the shield.
TEST_CASE("measure: the shield of a planet under many beams", "[.][flash-shield]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string battles = content::environment_variable("OPENMOO2_TACTICAL_BATTLES");
    if (data.empty() || battles.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TACTICAL_BATTLES is not set");
    }
    content::DataFiles files{content::from_utf8(data)};
    ui::Assets assets(files);
    // The state before the battle; the file goes on with what came out.
    std::ifstream lines(content::from_utf8(battles) / "cap-colT.case");
    std::string text;
    for (std::string line; std::getline(lines, line) && !line.starts_with("=== end");) {
        std::erase(line, '\r');
        text += line.starts_with("expect ") || line.starts_with("option ") ? "" : line + "\n";
    }
    const auto parsed = sim::parse_tactical_state(text);
    REQUIRE(parsed);
    constexpr std::array<int, 5> kMiddle{30, 40, 60, 70, 80};  // of the planet's picture, by its size
    for (int size = 0; size < 5; ++size) {
        for (int type = 0; type < 10; ++type) {
            ui::TacticalSetup setup = ui::tactical_setup_at(parsed->state, 0, {});
            setup.planet_type = type;
            setup.planet_size = size;
            ui::TacticalShip* planet = nullptr;
            ui::TacticalShip* ship = nullptr;
            for (ui::TacticalShip& s : setup.ships) {
                planet = s.slot == 0 ? &s : planet;
                ship = s.slot == 2 ? &s : ship;
            }
            REQUIRE(planet != nullptr);
            REQUIRE(ship != nullptr);
            // The planet left of the middle, the ship to its right.
            ship->x = planet->x + 14;
            ship->y = planet->y + 3;
            setup.view_x = std::max(0, planet->x - 8);
            setup.view_y = std::max(0, planet->y - 5);
            const auto art = ui::load_tactical_art(assets, setup);
            REQUIRE(art);
            for (const int weapon : {3, 8, 12}) {
                if (weapon != 3 && type != 0) {  // the other planets only with one weapon
                    continue;
                }
                ui::TacticalVolley v;
                v.event.kind = sim::TacticalEvent::Kind::volley;
                v.event.ship = 2;
                v.event.target = 0;
                v.event.x = ship->x * 20;
                v.event.y = ship->y * 20;
                v.event.x2 = planet->x * 20;
                v.event.y2 = planet->y * 20;
                v.event.centre = 20;
                v.event.centre2 = kMiddle.at(static_cast<std::size_t>(size));
                for (int k = 0; k < 8; ++k) {
                    v.event.shots.push_back({.weapon = weapon, .count = 1, .absorbed = 20, .shield_hit = true});
                }
                v.view_x = setup.view_x * 20;
                v.view_y = setup.view_y * 20;
                v.from = {.size = 1, .hull = 1, .picture = ship->picture};
                v.to = {.size = std::min(size + 4, 7), .hull = 3, .owner = 1, .edge = 2};
                const auto frames = ui::plan_beams(v, (*art)->beams.get());
                REQUIRE(frames.size() > 20);
                each_way(std::format("shield: size {} planet {} weapon {}", size, type, weapon), [&](int speed) {
                    test::FlashCheck check(kTicks);
                    std::size_t last = frames.size();
                    ui::Surface surface;
                    for (int n = 0; n < 4 * kTicks; ++n) {
                        const auto at = static_cast<std::size_t>(std::int64_t{n} * 182 * speed / 100 / (10 * kTicks)) %
                                        frames.size();
                        std::string name;
                        if (at != last) {
                            surface = {};
                            ui::draw_tactical(surface, **art, setup);
                            surface.set_clip(ui::tactical_map_clip(surface));
                            ui::draw_beam_frame(surface, **art, nullptr, setup, frames[at]);
                            surface.clear_clip();
                            if (type == 0 && weapon == 3 && speed == 100 && n < kTicks) {
                                name =
                                    std::format("shield-{}{}-{:02}", size, ui::access_look().calm ? "-calm" : "", at);
                            }
                        }
                        last = at;
                        look_at(check, surface, name);
                    }
                    return check;
                });
            }
        }
    }
}

// A fight on the ground with as many soldiers as the picture shows, by itself and hurried on by a click; and the bombs
// on a planet, one after the other and all at once.
TEST_CASE("measure: fights on the ground and bombs", "[.][flash-ground]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_SPEECH_SAVE");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_SPEECH_SAVE is not set");
    }
    content::DataFiles files{content::from_utf8(data)};
    ui::Assets assets(files);
    const auto save = save::read_save_file(content::from_utf8(file));
    REQUIRE(save);
    std::size_t colony = 0;
    while (colony + 1 < save->colonies.size() && save->colonies[colony].owner >= 8) {
        ++colony;
    }
    const auto view = save::to_colony_view(*save, static_cast<std::uint16_t>(colony), save->colonies[colony].owner, {});
    REQUIRE(view);
    const auto backdrop = ui::load_colony_screen_art(assets, *view);
    REQUIRE(backdrop);
    ui::GroundSideArt other{};
    other.colour = 1;
    const auto art = ui::load_ground_art(assets, *backdrop, *view, {ui::GroundSideArt{}, other});
    REQUIRE(art);
    for (const int cls : {0, 1}) {
        for (const std::uint32_t seed : {11U, 99U, 4711U}) {
            sim::InvasionResult fight;
            fight.seed = seed;
            fight.screen_seed = seed ^ 0x5A5AU;
            const sim::ground::Troop troop{};
            for (sim::ground::Block* block : {&fight.attacker, &fight.defender}) {
                (*block)[static_cast<std::size_t>(0xA + 2 * cls)] = 60;
                sim::ground::side_setup(*block, troop, &troop);
            }
            for (const bool fast : {false, true}) {
                each_way(std::format("ground: class {} seed {}{}", cls, seed, fast ? " fast" : ""), [&](int speed) {
                    auto screen = std::make_unique<ui::GroundScreen>(*art, ui::GroundTexts{},
                                                                     std::array<std::vector<ui::GroundLine>, 2>{},
                                                                     fight, [] { return ui::Transition::stay(); });
                    if (fast) {
                        ui::InputEvent hurry;
                        hurry.type = ui::InputEvent::Type::key_down;
                        hurry.key = ui::Key::enter;
                        (void)screen->handle(hurry);
                    }
                    return watch(std::move(screen), speed, 40 * kTicks);
                });
            }
        }
    }
    for (const bool all : {false, true}) {
        for (const int type : {0, 3, 8}) {
            for (const bool bio : {false, true}) {
                each_way(std::format("bombs: planet {}{}{}", type, all ? " all" : "", bio ? " bio" : ""),
                         [&](int speed) {
                             auto now = std::make_shared<sim::ColonyPopupView>();
                             now->planet_type = type;
                             now->planet_size = 4;
                             now->population = 20;
                             now->buildings = 12;
                             now->bombs = 400;
                             now->biological = bio;
                             const auto pictures = ui::load_colony_popup_art(assets, *now, "x");
                             REQUIRE(pictures);
                             ui::ColonyPopup::Model model;
                             model.view = [now] { return *now; };
                             model.drop = [now] { return now->bombs = std::max(0, now->bombs - 5); };
                             auto screen = std::make_unique<ui::ColonyPopup>(*pictures, std::move(model));
                             if (all) {
                                 ui::InputEvent drop;
                                 drop.type = ui::InputEvent::Type::key_down;
                                 drop.key = ui::Key::character;
                                 drop.character = (*pictures)->keys.at(sim::ColonyPopupButton::drop_all);
                                 (void)screen->handle(drop);
                             }
                             return watch(std::move(screen), speed, 10 * kTicks);
                         });
            }
        }
    }
}

// Any run of the program: OPENMOO2_FLASH_RUNS names a file with a line for each, NAME FROM COUNT and its options, with
// tabs between them. FROM: so many pictures are not looked at (with --real-time milliseconds).
TEST_CASE("measure: runs of the program", "[.][flash-runs]") {
    const std::string list = content::environment_variable("OPENMOO2_FLASH_RUNS");
    if (list.empty()) {
        SKIP("OPENMOO2_FLASH_RUNS is not set");
    }
    std::ifstream lines(content::from_utf8(list));
    REQUIRE(lines);
    for (std::string line; std::getline(lines, line);) {
        std::erase(line, '\r');
        if (line.empty() || line.front() == '#') {
            continue;
        }
        std::vector<std::string> words;
        std::stringstream parts(line);
        for (std::string part; std::getline(parts, part, '\t');) {
            words.push_back(part);
        }
        REQUIRE(words.size() > 3);
        const std::vector<std::string_view> given(words.begin() + 3, words.end());
        app::ParseResult parsed = app::parse_options(given);
        INFO(line << ": " << parsed.error);
        REQUIRE(parsed.error.empty());
        app::Options o = std::move(parsed.options);
        // Never the player's own folders.
        REQUIRE(o.headless);
        REQUIRE_FALSE(o.save_dir.empty());
        REQUIRE_FALSE(o.settings_file.empty());
        const std::int64_t from = std::stoll(words[1]);
        o.frames = std::stoll(words[2]);
        test::FlashCheck check(o.real_time ? 1000 : kTicks);
        std::int64_t seen = 0;
        const auto start = std::chrono::steady_clock::now();
        o.test_picture = [&](const render::Rgba32Image& picture, std::string_view) {
            const auto passed = std::chrono::steady_clock::now() - start;
            const std::int64_t now =
                o.real_time ? std::chrono::duration_cast<std::chrono::milliseconds>(passed).count() : seen;
            ++seen;
            if (now < from || picture.bytes.empty()) {
                return;
            }
            check.add(picture.bytes.data(), picture.size.w, picture.size.h, 4, now);
            if (o.real_time ? check.pictures() <= 40 : check.pictures() % 200 == 1) {
                keep(picture, std::format("{}-{:06}", words[0], now));
            }
        };
        const int code = app::run(o);
        tell(words[0], check);
        CHECK(code == 0);
    }
}
