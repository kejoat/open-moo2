// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// For tests that use a window with keys alone (docs/design/play-without-mouse.md).
#include <catch2/catch_test_macros.hpp>
#include <initializer_list>
#include <memory>
#include <utility>

#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::test {

// One window in a stack of the Remake or of Classic.
struct KeyWalk {
    ui::ScreenStack stack;
    explicit KeyWalk(std::unique_ptr<ui::Screen> screen, bool classic = false) {
        stack.set_original_keys([classic] { return classic; });
        stack.push(std::move(screen));
    }
    void press(std::initializer_list<ui::Key> keys) {
        for (const ui::Key k : keys) {
            ui::InputEvent e;
            e.key = k;
            stack.handle(e);
        }
    }
    void letter(char c) {
        ui::InputEvent e;
        e.key = ui::Key::character;
        e.character = c;
        stack.handle(e);
    }
    void wait(int ticks) {
        for (int n = 0; n < ticks; ++n) {
            stack.tick();
        }
    }
    // Shows the mark and takes it to a place with Tab.
    void go_to(std::size_t place) {
        const std::size_t count = stack.top()->mark_fields().places.size();
        REQUIRE(place < count);
        if (!stack.marked_place()) {
            press({ui::Key::tab});
        }
        for (std::size_t n = 0; n < count && stack.top()->marked() != place; ++n) {
            press({ui::Key::tab});
        }
        REQUIRE(stack.top()->marked() == place);
    }
    // Presses the place, whatever came before.
    void choose(std::size_t place) {
        go_to(place);
        wait(ui::kMarkRestTicks);
        press({ui::Key::enter});
    }
};

}  // namespace openmoo2::test
