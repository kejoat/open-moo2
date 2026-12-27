// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// One comparison for everything a player can look at (#1470): two games that differ only in something he must not know
// have to look the same to him. The running program without its window opens every screen, moves the pointer over all
// of it and clicks all over it; every picture, pointer, sound and window that opens has to be equal in both games. A
// new screen that belongs to the player is added to places() in same_view_places.hpp and is then covered as well.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/surface.hpp"
#include "seat_table.hpp"

namespace same_view {

using namespace openmoo2;

// A screen of the player and how he gets there from his map; false = it cannot be opened in this game.
struct Place {
    std::string name{};
    std::function<bool(seat_test::Table&)> open{};
    int hover = 10;                           // pixels between two places of the pointer
    int click = 32;                           // ... and between two clicks
    render::Rect clicked{0, 0, 640, 480};     // where he clicks
    std::vector<render::Rect> not_clicked{};  // what leaves the turn or the game
    bool in_short = false;                    // also in the short comparison of every suite run: it showed a leak once
};

// What one look or click gave: what it was, and everything seen as one number.
struct Seen {
    std::string where{};
    std::uint64_t number = 0;
};

// The windows and the picture that stand there now, with the pointer at `at`.
inline std::uint64_t look(seat_test::Table& t, render::Point at) {
    ui::Surface surface;
    t.stack.draw(surface);
    std::uint64_t h = 1469598103934665603ULL;  // FNV-1a
    const auto add = [&h](std::uint64_t v) { h = (h ^ v) * 1099511628211ULL; };
    for (const std::uint8_t p : surface.pixels().pixels()) {
        add(p);
    }
    for (const std::string_view name : t.stack.names()) {
        for (const char c : name) {
            add(static_cast<unsigned char>(c));
        }
    }
    add(static_cast<std::uint64_t>(t.stack.pointer_cursor(at)));
    add(static_cast<std::uint64_t>(t.stack.click_sound(at)));
    add(static_cast<std::uint64_t>(t.stack.top()->music_theme()));
    return h;
}

// Time for a window that opens; the comparison switches the fades off (look_around).
inline constexpr int kTicks = 12;
inline void wait(seat_test::Table& t, int ticks = kTicks) {
    for (int n = 0; n < ticks; ++n) {
        t.stack.tick();
    }
}

inline void send(seat_test::Table& t, ui::InputEvent::Type type, render::Point at,
                 ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = button;
    t.stack.handle(e);
}

// A press on the keyboard, then time for what it opens.
inline void press(seat_test::Table& t, ui::Key which, char c = '\0') {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = which;
    e.character = c;
    t.stack.handle(e);
    wait(t);
}

// The map of the game as it was when he sat down, and the place opened over it.
inline bool go_to(seat_test::Table& t, const std::shared_ptr<const save::SaveFile>& game, const Place& place) {
    t.session.save = game;
    auto map = app::build_galaxy_map(t.session, t.session.save_name);
    REQUIRE(map.has_value());
    t.stack.reset(std::move(*map));
    wait(t);
    return place.open(t);
}

// Everything one player sees at one place.
inline std::vector<Seen> look_around(seat_test::Table& t, const std::shared_ptr<const save::SaveFile>& game,
                                     const Place& place) {
    std::vector<Seen> out;
    t.stack.set_fade_speed(0);
    if (!go_to(t, game, place)) {
        out.push_back({place.name + ": not opened", 0});
        return out;
    }
    out.push_back({place.name + ": opened", look(t, {0, 0})});
    for (int y = 1; y < 480; y += place.hover) {
        for (int x = 1; x < 640; x += place.hover) {
            send(t, ui::InputEvent::Type::mouse_move, {x, y});
            t.stack.tick();
            out.push_back({std::format("{}: pointer at {},{}", place.name, x, y), look(t, {x, y})});
        }
    }
    for (const ui::MouseButton button : {ui::MouseButton::left, ui::MouseButton::right}) {
        const std::string_view what = button == ui::MouseButton::left ? "click" : "right click";
        bool fresh = false;
        std::shared_ptr<const save::SaveFile> opened;  // a talk gives an order of its own when it opens
        for (int y = place.clicked.y + 5; y < place.clicked.y + place.clicked.h; y += place.click) {
            for (int x = place.clicked.x + 5; x < place.clicked.x + place.clicked.w; x += place.click) {
                const render::Point at{x, y};
                if (std::ranges::any_of(place.not_clicked, [at](const render::Rect& r) { return r.contains(at); })) {
                    continue;
                }
                if (!fresh) {
                    REQUIRE(go_to(t, game, place));
                    opened = t.session.save;
                }
                std::vector<std::string> before;
                for (const std::string_view name : t.stack.names()) {
                    before.emplace_back(name);
                }
                send(t, ui::InputEvent::Type::mouse_move, at);
                send(t, ui::InputEvent::Type::mouse_down, at, button);
                send(t, ui::InputEvent::Type::mouse_up, at, button);
                wait(t);
                REQUIRE_FALSE(t.stack.empty());
                out.push_back(
                    {std::format("{}: {} at {},{} -> {}", place.name, what, x, y, t.stack.top()->name()), look(t, at)});
                // Another window or an order given: the next click starts from the beginning.
                fresh = t.session.save == opened && std::ranges::equal(before, t.stack.names());
            }
        }
    }
    return out;
}

// The first differences of two looks at the same place; empty = he cannot tell the two games apart.
inline std::string differences(const std::vector<Seen>& a, const std::vector<Seen>& b) {
    std::string out;
    std::size_t count = a.size() == b.size() ? 0 : 1;
    for (std::size_t k = 0; k < std::min(a.size(), b.size()); ++k) {
        if (a[k].number == b[k].number && a[k].where == b[k].where) {
            continue;
        }
        if (++count <= 6) {
            out += "\n  " + a[k].where + (a[k].where == b[k].where ? std::string{} : "  |  " + b[k].where);
        }
    }
    return count == 0 ? out : std::format("{} differences:{}", count, out);
}

}  // namespace same_view
