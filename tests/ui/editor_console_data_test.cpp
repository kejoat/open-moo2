// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The large page of the campaign editor with the player's own pictures and fonts (#1726): every word has room in both
// languages on a canvas of every width, also with larger letters, and the words on the large keys stand out from their
// ground as the plan asks (at least 4.5 to 1, on a key that cannot be pressed 3 to 1). Needs MOO2_LBX_DIR.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../editor/made_up_galaxy.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/console_frame.hpp"
#include "openmoo2/ui/editor_screen.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;
using namespace openmoo2::ui::editor_spot;

namespace {

// How bright a colour is by the common rule for texts on screens (WCAG 2), 0 to 1.
double brightness(const formats::Rgb& c) {
    const auto part = [](std::uint8_t v) {
        const double s = v / 255.0;
        return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * part(c.r) + 0.7152 * part(c.g) + 0.0722 * part(c.b);
}

// The letters of a word against its ground: the commonest colour inside the field is the ground, the letters are the
// pixels farthest from it, of which a word has many.
double contrast_in(const Surface& surface, render::Rect field) {
    std::map<std::uint8_t, int> count;
    for (std::int32_t y = field.y + 1; y < field.y + field.h - 1; ++y) {
        for (std::int32_t x = field.x + 1; x < field.x + field.w - 1; ++x) {
            ++count[surface.pixels().at({x, y})];
        }
    }
    const formats::Palette palette = surface.rgb_palette();
    const auto ground = std::ranges::max_element(count, {}, [](const auto& c) { return c.second; });
    const double under = brightness(palette.colors.at(ground->first));
    std::vector<std::pair<double, int>> others;
    for (const auto& [index, n] : count) {
        const double over = brightness(palette.colors.at(index));
        others.emplace_back((std::max(over, under) + 0.05) / (std::min(over, under) + 0.05), n);
    }
    std::ranges::sort(others, std::greater{});
    int seen = 0;
    for (const auto& [contrast, n] : others) {
        seen += n;
        if (seen >= 25) {
            return contrast;
        }
    }
    return 1;
}

}  // namespace

TEST_CASE("editor, large page: every word has room, and the keys can be read (needs MOO2_LBX_DIR)",
          "[ui][editor][console][native][data]") {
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
    names->races.fill("Wwwwwwwwwww");  // wider than any of the game
    const auto press = [](Key what) { return InputEvent{.key = what}; };
    constexpr std::array<render::Size, 8> kCanvases{
        {{640, 480}, {854, 480}, {960, 540}, {1280, 720}, {1366, 768}, {1600, 900}, {1920, 1080}, {2560, 720}}};
    double least = 99, least_dim = 99;
    for (const bool large : {false, true}) {
        AccessSettings access;
        access.large_boxes = large;
        set_access_look(access);
        for (const Language language : {Language::english, Language::german}) {
            const bool german = language == Language::german;
            for (const render::Size canvas : kCanvases) {
                where = std::format("{} x {}{}{}", canvas.w, canvas.h, german ? " de" : " en", large ? " large" : "");
                auto desk = std::make_shared<EditorDesk>();
                auto work = editor::Work::begin(german ? "de" : "en", {}, 100, test::made_up_look());
                REQUIRE(work.has_value());
                desk->work = std::move(*work);
                editor::Plan full = desk->work->plan();
                full.rivals.push_back({.id = "b", .race = 1});
                for (const auto card :
                     {editor::Card::settle, editor::Card::ally, editor::Card::destroy, editor::Card::hold}) {
                    auto task = editor::new_task(card, full, desk->work->galaxy(), german);
                    REQUIRE(task.has_value());
                    task->until = 999;
                    task->treaty = sim::TreatyKind::non_aggression;
                    full.tasks.push_back(*task);
                }
                REQUIRE(desk->work->change("full", full).empty());
                desk->place.page = EditorPage::console;
                EditorScreen screen(art, names, desk, language, {});
                screen.set_canvas(canvas);
                screen.own_size_room(true, false, 0);  // one end of the zoom can be pressed, the other cannot
                screen.set_heard([&](std::string_view text, std::int32_t width, std::int32_t room) {
                    if (width > room) {
                        tight.push_back(std::format("{}: {}: {} of {}", where, text, width, room));
                    }
                });
                Surface surface;
                surface.set_size(canvas);
                const ConsoleFrame frame{canvas, 0};  // the keys do not depend on the panel
                for (int view = 0; view < 3; ++view) {
                    screen.draw(surface);
                    std::size_t key = 0;
                    for (const EditorScreen::Spot& s : screen.spots()) {
                        if (s.kind != EditorScreen::Spot::Kind::key || s.id == kZoom || s.id == kZoom + 1) {
                            continue;
                        }
                        render::Rect field = frame.go();
                        field = {field.x + 7, field.y + 6, 51, 14};
                        if (s.id != kPlay) {
                            field = frame.word(key++);
                        }
                        double& lowest = s.enabled ? least : least_dim;
                        const double now = contrast_in(surface, field);
                        INFO(where << ", key " << s.label << ": " << now);
                        CHECK(now >= (s.enabled ? 4.5 : 3.0));
                        lowest = std::min(lowest, now);
                    }
                    // Everything the keys can open, once.
                    for (std::size_t n = 0; n < screen.spots().size() + 3; ++n) {
                        (void)screen.handle(press(Key::tab));
                        screen.draw(surface);
                    }
                    (void)screen.handle(press(Key::page_down));
                }
                const editor::Plan good = desk->work->plan();
                const auto with = [&](auto&& spoil) {
                    editor::Plan bad = good;
                    spoil(bad);
                    (void)desk->work->change("bad", bad);
                    screen.draw(surface);
                };
                with([](editor::Plan& p) { p.tasks[0].count = 70; });
                with([](editor::Plan& p) { p.tasks[0].until = 2; });
                with([](editor::Plan& p) { p.tasks[1].until = 1; });
                with([](editor::Plan& p) { p.tasks[1].star = 7; });
                with([](editor::Plan& p) { p.title = std::string(60, 'W'); });
                with([](editor::Plan& p) { p.title.clear(); });
                with([](editor::Plan& p) { p.race = 11; });
                with([](editor::Plan& p) { p.tasks.clear(); });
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
    INFO("lowest contrast " << least << ", of a dim key " << least_dim);
    CHECK((least < 99 && least_dim < 99));
}

TEST_CASE("editor, large page: the number of lines and \"saved\" have places of their own (needs MOO2_LBX_DIR)",
          "[ui][editor][console][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    Assets assets(files);
    auto art = load_editor_art(assets);
    REQUIRE(art.has_value());
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{960, 540}, render::Size{1280, 720}}) {
        // The upper right corner of the panel, where the lamp's word stands: with a short and with a long text.
        const auto corner = [&](int lines) {
            auto desk = std::make_shared<EditorDesk>();
            auto work = editor::Work::begin("en", {}, 100, test::made_up_look());
            REQUIRE(work.has_value());
            desk->work = std::move(*work);
            editor::Plan plan = desk->work->plan();
            plan.begin = "line";
            for (int n = 1; n < lines; ++n) {
                plan.begin += "\nline";
            }
            REQUIRE(desk->work->change("text", plan).empty());
            desk->place.page = EditorPage::console;
            desk->place.view = ConsoleView::words;
            EditorScreen screen(*art, std::make_shared<EditorNames>(), desk, Language::english, {});
            screen.set_canvas(canvas);
            Surface surface;
            surface.set_size(canvas);
            screen.draw(surface);
            std::vector<std::uint8_t> out;
            for (std::int32_t y = 27; y < 47; ++y) {
                for (std::int32_t x = canvas.w - 120; x < canvas.w - 30; ++x) {
                    out.push_back(surface.pixels().at({x, y}));
                }
            }
            return out;
        };
        const std::vector<std::uint8_t> with_short = corner(2);
        INFO("canvas " << canvas.w << " x " << canvas.h);
        CHECK(std::ranges::adjacent_find(with_short, std::not_equal_to{}) != with_short.end());  // the word is there
        CHECK(std::ranges::equal(with_short, corner(60)));  // says yes or no, not two thousand pixels
    }
}

// How long one picture takes in the widest window with the largest galaxy. Hidden: run it by its tag.
TEST_CASE("editor, large page: time for a picture (needs MOO2_LBX_DIR)", "[.editor-speed][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    Assets assets(files);
    auto art = load_editor_art(assets);
    REQUIRE(art.has_value());
    const editor::Work::Look many = [](const editor::Plan& plan,
                                       const std::string& /*rules*/) -> Expected<editor::GalaxyFacts, editor::Words> {
        editor::GalaxyFacts out = test::made_up_galaxy(plan);
        out.width = 2000;
        out.height = 1300;
        while (out.stars.size() < 254) {
            const int n = static_cast<int>(out.stars.size());
            out.stars.push_back({.x = 50 + n % 20 * 97, .y = 50 + n / 20 * 95, .bodies = 3, .good = 1});
        }
        return out;
    };
    auto desk = std::make_shared<EditorDesk>();
    auto work = editor::Work::begin("en", {}, 100, many);
    REQUIRE(work.has_value());
    desk->work = std::move(*work);
    editor::Plan full = desk->work->plan();
    for (const auto card : {editor::Card::settle, editor::Card::ally, editor::Card::destroy, editor::Card::hold}) {
        full.tasks.push_back(*editor::new_task(card, full, desk->work->galaxy(), false));
    }
    for (int n = 0; n < 20; ++n) {
        full.begin += " Our probes have found an old gate, and the neighbours know it, too.";
    }
    REQUIRE(desk->work->change("full", full).empty());
    desk->place.page = EditorPage::console;
    EditorScreen screen(*art, std::make_shared<EditorNames>(), desk, Language::english, {});
    for (const render::Size canvas : {render::Size{960, 540}, render::Size{2560, 720}}) {
        screen.set_canvas(canvas);
        Surface surface;
        surface.set_size(canvas);
        screen.draw(surface);  // the frame is put together once
        constexpr int kPictures = 60;
        const auto begin = std::chrono::steady_clock::now();
        for (int n = 0; n < kPictures; ++n) {
            screen.draw(surface);
        }
        const std::chrono::duration<double, std::milli> all = std::chrono::steady_clock::now() - begin;
        WARN(canvas.w << " x " << canvas.h << ": " << all.count() / kPictures << " ms for a picture");
    }
}
