// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// For tests that use a window with keys alone (docs/design/play-without-mouse.md).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::test {

// With the arrows alone every place can be reached from the first one.
inline bool arrows_reach_all(const ui::MarkFields& fields) {
    std::vector<bool> seen(fields.places.size());
    std::vector<std::size_t> open{fields.first};
    seen.at(fields.first) = true;
    while (!open.empty()) {
        const std::size_t at = open.back();
        open.pop_back();
        for (const auto step : {ui::MarkStep::left, ui::MarkStep::right, ui::MarkStep::up, ui::MarkStep::down}) {
            if (const std::size_t to = ui::next_place(fields.places, at, step); !seen[to]) {
                seen[to] = true;
                open.push_back(to);
            }
        }
    }
    return std::ranges::count(seen, false) == 0;
}

// The same inside each area of a window that has some.
inline bool arrows_reach_areas(const ui::MarkFields& fields) {
    for (std::size_t a = 0; a < fields.areas.size(); ++a) {
        if (!arrows_reach_all(fields.inside(a))) {
            return false;
        }
    }
    return !fields.areas.empty();
}

// One window in a stack of the Remake or of Classic.
struct KeyWalk {
    ui::ScreenStack stack;
    explicit KeyWalk(std::unique_ptr<ui::Screen> screen, bool classic = false) {
        stack.set_original_keys([classic] { return classic; });
        stack.push(std::move(screen));
    }
    // Enter and Space as somebody presses them who has looked; press_quickly() does not wait.
    void press(std::initializer_list<ui::Key> keys) {
        for (const ui::Key k : keys) {
            if (k == ui::Key::enter || k == ui::Key::space) {
                wait(ui::kMarkRestTicks);
            }
            press_quickly(k);
        }
    }
    void press_quickly(ui::Key k) {
        ui::InputEvent e;
        e.key = k;
        stack.handle(e);
    }
    void letter(char c) {
        ui::InputEvent e;
        e.key = ui::Key::character;
        e.character = c;
        stack.handle(e);
    }
    void function(std::uint8_t number) {
        ui::InputEvent e;
        e.key = ui::Key::function;
        e.number = number;
        stack.handle(e);
    }
    // The pointer of somebody with a mouse.
    void point(render::Point at) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_move;
        e.pos = at;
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
    [[nodiscard]] std::size_t area() {
        wait(1);  // the stack looks where the mark is now
        return stack.top()->mark_fields().area_of(stack.top()->marked().value_or(0));
    }
    // Shows the mark and takes it to an area with Tab.
    void to_area(std::size_t to) {
        if (!stack.marked_place()) {
            press({ui::Key::tab});
        }
        const std::size_t count = stack.top()->mark_fields().areas.size();
        for (std::size_t n = 0; n < count && area() != to; ++n) {
            press({ui::Key::tab});
        }
        REQUIRE(area() == to);
    }
    // Shift + Enter.
    void explain() {
        ui::InputEvent e;
        e.key = ui::Key::enter;
        e.shift = true;
        stack.handle(e);
    }
    // Presses the place, whatever came before.
    void choose(std::size_t place) {
        go_to(place);
        wait(ui::kMarkRestTicks);
        press({ui::Key::enter});
    }
};

}  // namespace openmoo2::test
