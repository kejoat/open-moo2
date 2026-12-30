// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The table of all texts of the campaign editor (#2515) with the player's own data: every word has room on every
// canvas, in English and German, with large and small letters. Behaviour: editor_texts_test.cpp.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "../editor/made_up_galaxy.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/editor_texts.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

TEST_CASE("editor, all texts: every word has room (needs MOO2_LBX_DIR)", "[ui][editor][texts][native][data]") {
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
    constexpr std::array<render::Size, 8> kCanvases{
        {{640, 480}, {854, 480}, {960, 540}, {1280, 720}, {1366, 768}, {1600, 900}, {1920, 1080}, {2560, 720}}};
    for (const bool german : {false, true}) {
        const auto desk = std::make_shared<EditorDesk>();
        auto work = editor::Work::begin(german ? "de" : "en", test::unique_root("editor-texts-data"), 100,
                                        test::made_up_look());
        REQUIRE(work.has_value());
        desk->work = std::move(*work);
        REQUIRE(desk->work->tell_story("s", editor::Story::choice).fault.en.empty());
        for (const bool two : {false, true}) {
            if (two) {
                REQUIRE(desk->work->begin_language("l", german ? "en" : "de").fault.en.empty());
            }
            for (const bool large : {false, true}) {
                AccessSettings access;
                access.large_boxes = large;
                set_access_look(access);
                for (const render::Size canvas : kCanvases) {
                    where =
                        std::format("{} x {}{}{}", canvas.w, canvas.h, german ? " de" : " en", large ? " large" : "");
                    desk->place.focus = 0;
                    desk->place.page = EditorPage::texts;
                    desk->place.texts = {};
                    TextsScreen screen(art, nullptr, desk, german ? Language::german : Language::english, {});
                    screen.set_canvas(canvas);
                    screen.own_size_room(true, true, 0);
                    screen.set_heard([&](std::string_view text, std::int32_t width, std::int32_t room) {
                        if (width > room) {
                            tight.push_back(std::format("{}: {}: {} of {}", where, text, width, room));
                        }
                    });
                    Surface surface;
                    surface.set_size(canvas);
                    for (std::size_t n = 0; n < screen.table().rows.size(); ++n) {
                        screen.draw(surface);
                        (void)screen.handle({.key = Key::down});
                    }
                    if (two) {  // what taking a table says, with everything it can say
                        const auto spots = screen.spots();
                        for (const int id : {texts_spot::kWrite, texts_spot::kTake}) {
                            const auto at = std::ranges::find(spots, id, &TextsScreen::Spot::id);
                            REQUIRE(at != spots.end());
                            const render::Point middle{at->rect.x + at->rect.w / 2, at->rect.y + at->rect.h / 2};
                            // The table has two translations that are others by then, and a line nobody knows.
                            const std::string other = german ? "en" : "de";
                            const std::string words = id == texts_spot::kWrite ? "A" : "B";
                            for (std::size_t n = 0; n < 2; ++n) {
                                REQUIRE(desk->work->type_translation("t", screen.table().rows[n].key, other, words)
                                            .empty());
                            }
                            if (id == texts_spot::kTake) {
                                std::ofstream(desk->work->table_path(), std::ios::binary | std::ios::app)
                                    << (german ? "nobody;x;y;z\r\n" : "nobody,x,y,z\r\n");
                            }
                            (void)screen.handle({.type = InputEvent::Type::mouse_down, .pos = middle});
                            (void)screen.handle({.type = InputEvent::Type::mouse_up, .pos = middle});
                            if (id == texts_spot::kTake) {  // the path of a written table is cut where it is long
                                CHECK(screen.status().find(german ? "2 davon" : "2 of them") != std::string::npos);
                                screen.draw(surface);
                            }
                        }
                    }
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
