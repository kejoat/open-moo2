// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The chart of the campaign editor with the player's own pictures and fonts (#1948): every word has room in both
// languages on a canvas of every width, also with larger letters, and a large campaign stays quick. Needs
// MOO2_LBX_DIR.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "../editor/made_up_galaxy.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/chart_art.hpp"
#include "openmoo2/ui/editor_chart.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;
using namespace openmoo2::ui::chart_spot;
using editor::StationKind;

namespace {

std::shared_ptr<EditorDesk> new_desk(bool german) {
    auto desk = std::make_shared<EditorDesk>();
    auto work = editor::Work::begin(german ? "de" : "en", {}, 100, test::made_up_look());
    REQUIRE(work.has_value());
    desk->work = std::move(*work);
    desk->place.page = EditorPage::chart;
    return desk;
}

// A story with so many stations: maps, scenes and choices one after the other, with a side way at each choice.
void grow(editor::Work& work, std::size_t stations) {
    std::string last = "map";
    for (std::size_t n = 0; work.chart().stations.size() < stations; ++n) {
        constexpr std::array kKinds{StationKind::scene, StationKind::map, StationKind::choice, StationKind::scene};
        const StationKind kind = kKinds[n % kKinds.size()];
        const auto did = work.add_station("grow", kind, last);
        REQUIRE(did.fault.en.empty());
        last = did.station;
        if (kind == StationKind::choice && work.chart().stations.size() < stations) {
            REQUIRE(work.add_station("grow", StationKind::scene, editor::WayRef{last, 1}).fault.en.empty());
        }
    }
}

}  // namespace

TEST_CASE("editor, chart: every word has room (needs MOO2_LBX_DIR)", "[ui][editor][chart][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    REQUIRE(files.error().empty());
    Assets assets(files);
    auto loaded = load_editor_art(assets);
    INFO((loaded ? std::string{} : loaded.error()));
    REQUIRE(loaded.has_value());
    // The parts the chart is put together from are all in the data.
    const ChartArt& parts = *(*loaded)->chart;
    CHECK_FALSE(parts.card[0].empty());
    CHECK_FALSE(parts.card[1].empty());
    CHECK_FALSE(parts.pipe.empty());
    CHECK_FALSE(parts.window.empty());
    for (const PixelImage& picture : {parts.plate[1], parts.head_right[0], parts.head_down[1], parts.lamps[2],
                                      parts.signs[4], parts.ships[2], parts.grounds[1], parts.rooms[0]}) {
        CHECK_FALSE(picture.empty());
    }
    std::vector<std::string> tight;
    std::string where;
    auto art = std::make_shared<EditorArt>(**loaded);
    auto metal = std::make_shared<MetalArt>(*art->metal);
    metal->button.drawn = [&](std::string_view label, render::Rect button, std::int32_t width) {
        if (width > button.w - 6) {
            tight.push_back(std::format("{}: button {}: {} of {}", where, label, width, button.w));
        }
    };
    art->metal = metal;
    auto names = std::make_shared<EditorNames>();
    names->races.fill("Wwwwwwwwwww");
    constexpr std::array<render::Size, 9> kCanvases{{{640, 480},
                                                     {854, 480},
                                                     {960, 540},
                                                     {1280, 540},
                                                     {1280, 720},
                                                     {1366, 768},
                                                     {1600, 900},
                                                     {1920, 1080},
                                                     {2560, 720}}};
    for (const bool large : {false, true}) {
        AccessSettings access;
        access.large_boxes = large;
        set_access_look(access);
        for (const Language language : {Language::english, Language::german}) {
            const bool german = language == Language::german;
            for (const render::Size canvas : kCanvases) {
                where = std::format("{} x {}{}{}", canvas.w, canvas.h, german ? " de" : " en", large ? " large" : "");
                const auto desk = new_desk(german);
                REQUIRE(desk->work->tell_story("s", editor::Story::choice).fault.en.empty());
                ChartScreen screen(art, names, desk, language, {});
                screen.set_canvas(canvas);
                screen.own_size_room(true, true, 0);
                screen.set_heard([&](std::string_view text, std::int32_t width, std::int32_t room) {
                    if (width > room) {
                        tight.push_back(std::format("{}: {}: {} of {}", where, text, width, room));
                    }
                });
                Surface surface;
                surface.set_size(canvas);
                const auto look = [&] {
                    for (const auto tab :
                         {ChartPlace::Tab::chart, ChartPlace::Tab::station, ChartPlace::Tab::campaign}) {
                        desk->place.chart.tab = tab;
                        screen.draw(surface);
                    }
                };
                for (const editor::ChartStation& s : std::vector(desk->work->chart().stations)) {
                    desk->place.chart.station = s.id;
                    look();
                    for (std::size_t w = 0; w < s.ways.size(); ++w) {  // a way asks for its target
                        desk->place.chart.pick = editor::WayRef{s.id, w};
                        look();
                    }
                    desk->place.chart.pick.reset();
                }
                // What is said when something is missing.
                (void)desk->work->change_chart("r", [](const editor::ChartEdit& e) { return e.remove("end"); });
                look();
                for (std::size_t n = 0; n < desk->work->points().size(); ++n) {
                    (void)screen.handle({.key = Key::function, .number = 8});
                    look();
                }
            }
        }
    }
    set_access_look({});
    std::ranges::sort(tight);
    tight.erase(std::ranges::unique(tight).begin(), tight.end());
    for (const std::string& t : tight) {
        UNSCOPED_INFO(t);
    }
    CHECK(tight.empty());
}

TEST_CASE("editor, chart: the lamp for files changed outside is not cut beside the tabs (#3020, needs MOO2_LBX_DIR)",
          "[ui][editor][chart][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    REQUIRE(files.error().empty());
    Assets assets(files);
    const auto art = load_editor_art(assets);
    REQUIRE(art.has_value());
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        const auto desk = std::make_shared<EditorDesk>();
        auto work =
            editor::Work::begin(german ? "de" : "en", test::unique_root(german ? "editor-lamp-de" : "editor-lamp-en"),
                                100, test::made_up_look());
        REQUIRE(work.has_value());
        desk->work = std::move(*work);
        desk->place.page = EditorPage::chart;
        desk->work->keep();
        REQUIRE(desk->work->save_now());
        // Another program writes into the campaign.
        std::ofstream(desk->work->folder() / "text" / (german ? "de.json" : "en.json"),
                      std::ios::binary | std::ios::app)
            << "\n";
        desk->work->look_outside();
        REQUIRE(desk->work->lamp() == editor::Work::Lamp::outside);
        // The words of the lamp, in one line or, with less room, in two.
        const std::string upper = german ? "außen" : "changed", lower = german ? "geändert" : "outside";
        const std::string whole = upper + " " + lower;
        ChartScreen screen(*art, std::make_shared<EditorNames>(), desk, language, {});
        for (const render::Size canvas : {render::Size{640, 480}, render::Size{960, 540}, render::Size{1280, 540}}) {
            INFO(canvas.w << " x " << canvas.h << (german ? " de" : " en"));
            std::string said;
            screen.set_canvas(canvas);
            screen.own_size_room(true, true, 0);
            screen.set_heard([&](std::string_view text, std::int32_t width, std::int32_t room) {
                if (text == whole || text == upper || text == lower) {
                    INFO(text << ": " << width << " of " << room);
                    CHECK(width <= room);
                    said += (said.empty() ? "" : " ") + std::string{text};
                }
            });
            Surface surface;
            surface.set_size(canvas);
            screen.draw(surface);
            CHECK(said == whole);
            // OPENMOO2_PICTURES_DIR: the picture as a file there, for looking at it; nothing without it.
            if (const std::string folder = content::environment_variable("OPENMOO2_PICTURES_DIR"); !folder.empty()) {
                const formats::Palette palette = surface.rgb_palette();
                std::vector<std::uint8_t> rgb;
                for (const std::uint8_t i : surface.pixels().pixels()) {
                    rgb.insert(rgb.end(), {palette.colors[i].r, palette.colors[i].g, palette.colors[i].b});
                }
                const auto png = formats::encode_png_rgb(static_cast<std::uint32_t>(surface.pixels().width()),
                                                         static_cast<std::uint32_t>(surface.pixels().height()), rgb);
                const std::string name = std::format("lamp-{}x{}-{}.png", canvas.w, canvas.h, german ? "de" : "en");
                std::ofstream(content::from_utf8(folder) / name, std::ios::binary)
                    .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
            }
        }
    }
}

TEST_CASE("editor, chart: a right click on the line at the bottom shows its whole sentence (#2826, needs MOO2_LBX_DIR)",
          "[ui][editor][chart][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    REQUIRE(files.error().empty());
    Assets assets(files);
    const auto art = load_editor_art(assets);
    REQUIRE(art.has_value());
    for (const Language language : {Language::english, Language::german}) {
        const auto desk = new_desk(language == Language::german);
        ChartScreen screen(*art, std::make_shared<EditorNames>(), desk, language, {});
        screen.set_canvas({960, 540});
        InputEvent press;
        press.type = InputEvent::Type::mouse_down;
        press.button = MouseButton::right;
        press.pos = {60, 464};
        const Transition box = screen.handle(press);
        REQUIRE(box.next != nullptr);
        CHECK(box.next->name() == "help-box");
    }
}

// How long a picture, a letter and a step take in a campaign of 60 and of 200 stations. Hidden: run it by its tag.
TEST_CASE("editor, chart: time with many stations (needs MOO2_LBX_DIR)", "[.editor-speed][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    Assets assets(files);
    auto art = load_editor_art(assets);
    REQUIRE(art.has_value());
    using Clock = std::chrono::steady_clock;
    const auto time = [](int times, auto&& what) {
        const auto begin = Clock::now();
        for (int n = 0; n < times; ++n) {
            what();
        }
        return std::chrono::duration<double, std::milli>(Clock::now() - begin).count() / times;
    };
    for (const std::size_t stations : {std::size_t{60}, std::size_t{200}}) {
        const auto desk = new_desk(false);
        grow(*desk->work, stations);
        while (desk->work->look_at_next_map()) {
        }
        ChartScreen screen(*art, std::make_shared<EditorNames>(), desk, Language::english, {});
        const auto press = [&](Key key, char letter = 0) { (void)screen.handle({.key = key, .character = letter}); };
        for (const render::Size canvas : {render::Size{640, 480}, render::Size{960, 540}, render::Size{2560, 720}}) {
            screen.set_canvas(canvas);
            Surface surface;
            surface.set_size(canvas);
            screen.draw(surface);
            const double picture = time(40, [&] { screen.draw(surface); });
            const double arrow = time(40, [&] { press(Key::right); });
            WARN(stations << " stations, " << canvas.w << " x " << canvas.h << ": a picture " << picture
                          << " ms, an arrow " << arrow << " ms");
        }
        const double letter = time(20, [&] { (void)desk->work->type_title("t", "map", "The ring"); });
        const double step = time(20, [&] {
            (void)desk->work->change_chart("a", [](const editor::ChartEdit& e) { return e.move("map", {0, 30}); });
            (void)desk->work->undo();
        });
        WARN(stations << " stations: a letter " << letter << " ms, a step and its undo " << step << " ms");
    }
}
