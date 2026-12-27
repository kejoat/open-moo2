// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The guide of the campaign editor on a made-up galaxy under the screen stack (#1638), for its tests: a desk, its
// screen, and the hands of an author with the mouse or with the keys.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <utility>

#include "../editor/made_up_galaxy.hpp"
#include "../test_tmp.hpp"
#include "field_stack.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/ui/editor_screen.hpp"

namespace openmoo2::test {

using namespace openmoo2::ui;
using namespace openmoo2::ui::editor_spot;

struct Desk {
    FieldStack fields{false};
    std::shared_ptr<EditorDesk> desk = std::make_shared<EditorDesk>();
    EditorScreen* screen = nullptr;
    int played = 0, left = 0, shown = 0;
    std::uint32_t seed = 1000;

    explicit Desk(Language language = Language::english) {
        auto work = editor::Work::begin(language == Language::german ? "de" : "en", unique_root("editor-desk"), 100,
                                        made_up_look());
        REQUIRE(work.has_value());
        desk->work = std::move(*work);
        fields.stack.push(std::make_unique<Above>());  // the list below
        EditorScreen::Host host;
        host.play = [this] {
            ++played;
            return Transition::stay();
        };
        host.leave = [this] {
            ++left;
            return Transition::pop();
        };
        host.show_box = [this](const std::string&, const std::string&) {
            ++shown;
            return Transition::stay();
        };
        host.new_seed = [this] { return seed++; };
        screen = &fields.open<EditorScreen>(nullptr, nullptr, desk, language, std::move(host));
        fields.stack.tick();  // the window is seen before the first key (#1420)
    }
    [[nodiscard]] const editor::Plan& plan() const { return desk->work->plan(); }
    [[nodiscard]] EditorScreen::Spot spot(int id) const {
        const auto all = screen->spots();
        const auto at = std::ranges::find(all, id, &EditorScreen::Spot::id);
        INFO("spot " << id);
        REQUIRE(at != all.end());
        return *at;
    }
    [[nodiscard]] bool has(int id) const {
        const auto all = screen->spots();
        return std::ranges::find(all, id, &EditorScreen::Spot::id) != all.end();
    }
    void click(int id) {
        const render::Rect r = spot(id).rect;
        fields.click({r.x + r.w / 2, r.y + r.h / 2});
    }
    // With Tab to a spot, as somebody without a mouse goes.
    void tab_to(int id) {
        for (int n = 0; n < 100 && screen->focus() != id; ++n) {
            fields.key(Key::tab);
        }
        INFO("spot " << id);
        REQUIRE(screen->focus() == id);
    }
    void press(int id) {
        tab_to(id);
        fields.key(Key::enter);
    }
    [[nodiscard]] bool can_be_played() const {
        return campaign::open_package(desk->work->document().files()).has_value();
    }
};

}  // namespace openmoo2::test
