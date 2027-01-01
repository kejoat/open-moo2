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
#include "flash_battles.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/ground.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/ground_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/soft_effects.hpp"

using namespace openmoo2;

namespace {

constexpr int kTicks = 60;  // a second

// One line of the table.
void tell(const std::string& name, const test::FlashCheck& check) {
    std::cout
        << std::format(
               "{:<44} {:>6} pictures {:>6} new | {:>2} a second, near {:>2}, any place {:>2} | {:.3f} of a view, "
               "near {:.3f}, more than two near {:.3f} (at {}) | blink {:.5f}\n",
               name, check.pictures(), check.moved(), check.rate(), check.rate_near(), check.most(), check.worst(),
               check.worst_near(), check.third(), check.worst_at(), check.blink())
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

// OPENMOO2_SOFT_WAYS: other numbers than the chosen ones for "Epilepsy friendly", those of ui::SoftWay for the webs and
// then for the shields.
void take_ways() {
    std::istringstream in(content::environment_variable("OPENMOO2_SOFT_WAYS"));
    ui::SoftWays ways;
    for (ui::SoftWay* w : {&ways.web, &ways.shield}) {
        in >> w->ticks >> w->even >> w->blur >> w->follow >> w->fade >> w->hue >> w->ebb >> w->least;
    }
    if (in) {
        ui::set_soft_ways(ways);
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

// Every speed, without a switch, with "Calm pictures" and with "Epilepsy friendly".
template <class Look>
void each_way(const std::string& name, const Look& look) {
    const bool few = !content::environment_variable("OPENMOO2_FLASH_ONLY").empty();
    for (const std::string_view how : {"", " calm", " epilepsy"}) {
        if (few && how != " epilepsy") {
            continue;
        }
        AccessSettings access;
        access.calm = how == " calm";
        access.epilepsy = how == " epilepsy";
        ui::set_access_look(access);
        for (const int speed : {100, 200, 400}) {
            if (few && speed == 400) {
                continue;
            }
            tell(std::format("{} {} %{}", name, speed, how), look(speed));
        }
    }
    ui::set_access_look({});
}

// No limit was named for one of the four.
bool only_all(const std::array<int, 4>& only) {
    return std::ranges::any_of(only, [](int k) { return k < 0; });
}

}  // namespace

// The shield of a planet while ships fire at it without a pause: volleys of eight weapons that stay in the shield, for
// one kind of planet also of one and three. OPENMOO2_FLASH_ONLY = "SIZE PLANET WEAPON SHOTS" (-1: all) takes only some,
// with "Epilepsy friendly" alone.
TEST_CASE("measure: the shield of a planet under many beams", "[.][flash-shield]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string battles = content::environment_variable("OPENMOO2_TACTICAL_BATTLES");
    if (data.empty() || battles.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TACTICAL_BATTLES is not set");
    }
    content::DataFiles files{content::from_utf8(data)};
    ui::Assets assets(files);
    const sim::TacticalState state = test::battle_before(content::from_utf8(battles) / "cap-colT.case");
    take_ways();
    std::array<int, 4> only{-1, -1, -1, -1};
    std::istringstream limits(content::environment_variable("OPENMOO2_FLASH_ONLY"));
    const bool few = static_cast<bool>(limits >> only[0] >> only[1] >> only[2] >> only[3]);
    const auto wanted = [&only](std::size_t k, int value) { return only.at(k) < 0 || only.at(k) == value; };
    for (int size = 0; size < 5; ++size) {
        for (int type = 0; type < 10; ++type) {
            for (const auto& [weapon, shots] : {std::pair{3, 8}, {8, 8}, {12, 8}, {3, 1}, {3, 3}}) {
                if (type != (shots == 8 ? 0 : 1) && (weapon != 3 || shots != 8)) {  // the other planets only with one
                    continue;
                }
                if (!wanted(0, size) || !wanted(1, type) || !wanted(2, weapon) || !wanted(3, shots)) {
                    continue;
                }
                const test::ShieldFire fire(assets, state, size, type, weapon, shots);
                each_way(std::format("shield: size {} planet {} weapon {} x{}", size, type, weapon, shots),
                         [&](int speed) {
                             test::FlashCheck check(kTicks);
                             std::size_t last = fire.frames.size();
                             ui::Surface surface;
                             for (int n = 0; n < 4 * kTicks; ++n) {
                                 ui::tick_access_clock();
                                 const std::size_t at = fire.at(n, speed);
                                 std::string name;
                                 if (few || at != last || ui::soft_effects()) {
                                     surface = {};
                                     fire.draw(surface, at);
                                     if (type <= 1 && weapon == 3 && shots == 8 && speed == 100) {
                                         name = std::format("shield-{}-{}{}-{:02}", size, type,
                                                            ui::access_look().epilepsy ? "-epilepsy"
                                                            : ui::access_look().calm   ? "-calm"
                                                                                       : "",
                                                            at);
                                     }
                                 }
                                 if (few && speed == 100 && !only_all(only)) {
                                     name = std::format("shield-{:03}", n);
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
// tabs between them. OPENMOO2_FLASH_EVERY: keep every picture. FROM: so many pictures are not looked at (with
// --real-time milliseconds).
TEST_CASE("measure: runs of the program", "[.][flash-runs]") {
    const std::string list = content::environment_variable("OPENMOO2_FLASH_RUNS");
    if (list.empty()) {
        SKIP("OPENMOO2_FLASH_RUNS is not set");
    }
    take_ways();
    std::ifstream lines(content::from_utf8(list));
    REQUIRE(lines);
    const bool every = !content::environment_variable("OPENMOO2_FLASH_EVERY").empty();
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
            if (every || (o.real_time ? check.pictures() <= 40 : check.pictures() % 200 == 1)) {
                keep(picture, std::format("{}-{:06}", words[0], now));
            }
        };
        const int code = app::run(o);
        tell(words[0], check);
        CHECK(code == 0);
    }
}
