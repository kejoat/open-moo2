// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the owner saw while playing the tutorial (#1805 to #1811), measured in its pictures: every frame stands exactly
// round what it marks, a glow lies on the letters of its button, the box hides nothing it speaks of, and its words are
// true and name the button. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../test_tmp.hpp"
#include "keep_picture.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/ground_screen.hpp"
#include "openmoo2/ui/landing_screen.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/tutorial_layer.hpp"
#include "openmoo2/ui/tutorial_marks.hpp"
#include "tutorial_play.hpp"

using namespace openmoo2;
using namespace openmoo2::test::tutorial;
using Kind = ui::TutorialMarkKind;

namespace {

std::string data_dir() {
    return content::environment_variable("MOO2_LBX_DIR");
}

// A new folder for one play.
fs::path folder(const std::string& name) {
    const fs::path root = test::unique_root(name);
    fs::remove_all(root);
    fs::create_directories(root / "saves");
    return root;
}

// The picture of the screens alone, without the box and the marks.
ui::Surface plain(Play& play) {
    ui::Surface s;
    s.set_size(play.stack.picture_size());
    play.stack.draw(s);
    return s;
}

// How light a pixel is, 0 .. 63.
double light(const ui::Surface& s, render::Point at) {
    const formats::Vga6& c = s.palette()[s.pixels().at(at)];
    return (c.r * 3 + c.g * 6 + c.b) / 10.0;
}

bool in_picture(const ui::Surface& s, render::Point at) {
    return render::Rect{0, 0, s.width(), s.height()}.contains(at);
}

// The smallest rectangle round all pixels of `area` in which two pictures differ.
render::Rect changed(const ui::Surface& a, const ui::Surface& b, render::Rect area) {
    std::int32_t x1 = 1 << 20, y1 = x1, x2 = -1, y2 = -1;
    for (std::int32_t y = area.y; y < area.y + area.h; ++y) {
        for (std::int32_t x = area.x; x < area.x + area.w; ++x) {
            if (in_picture(a, {x, y}) && a.pixels().at({x, y}) != b.pixels().at({x, y})) {
                x1 = std::min(x1, x);
                y1 = std::min(y1, y);
                x2 = std::max(x2, x);
                y2 = std::max(y2, y);
            }
        }
    }
    return x2 < 0 ? render::Rect{} : render::Rect{x1, y1, x2 - x1 + 1, y2 - y1 + 1};
}

render::Rect grown(render::Rect r, std::int32_t by) {
    return {r.x - by, r.y - by, r.w + 2 * by, r.h + 2 * by};
}

// Plays the tutorial by its guide; `look` sees every page once, a moment after its box was drawn.
void play_all(Play& play, const std::function<void(const ui::TutorialBox&, const ui::Screen&)>& look) {
    std::string last;
    int stands = 0;
    while (!play.over() && play.ticks < kMostTicks) {
        play.step();
        if (!play.guide->running() && play.stack.top()->name() == "titled-box") {
            play.stack.next_key_counts();  // no player: the test does not wait
            play.stack.handle({.type = ui::InputEvent::Type::key_down, .key = ui::Key::enter});
            continue;
        }
        const auto& box = play.guide->layer().shown();
        if (!box || play.ticks % 4 != 0 || box->screen != play.stack.top()->name()) {
            continue;
        }
        // A mark may come later than the words: the menu of an audience, after the entrance.
        const std::string now = box->title + box->text + box->screen + (box->mark ? " marked" : "");
        stands = now == last ? stands + 1 : 0;
        last = now;
        if (stands == 2) {
            const ui::TutorialBox seen = *box;
            look(seen, *play.stack.top());
        }
    }
    INFO("stopped at step " << play.guide->step() + 1);
    CHECK(play.over());
}

struct Size {
    std::string_view name;
    render::Size canvas;
    bool german;
};
constexpr std::array<Size, 3> kSizes{
    {{"640x480", {640, 480}, false}, {"1280x720", {1280, 720}, true}, {"1720x720", {1720, 720}, false}}};

}  // namespace

TEST_CASE(
    "tutorial places: every frame stands exactly round what it marks (#1805, #1806, #1807, #2434, needs MOO2_LBX_DIR)",
    "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const Size& size : kSizes) {
        CAPTURE(size.name);
        Play play(data_dir(), folder("tutorial-frames"), 0, 60);
        play.session.language = size.german ? Language::german : Language::english;
        play.stack.set_canvas(size.canvas);
        int stars = 0, planets = 0, exact = 0, words = 0, fields = 0, corners = 0;
        play_all(play, [&](const ui::TutorialBox& box, const ui::Screen& top) {
            corners += box.text.find(size.german ? "Ecken" : "corners") != std::string::npos ? 1 : 0;
            if (!box.mark) {
                return;
            }
            const render::Rect frame = box.mark->place;
            INFO(box.title << " on '" << top.name() << "'");
            if (box.mark->kind == Kind::star) {
                const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(&top);
                map = map != nullptr ? map : dynamic_cast<const ui::GalaxyMapScreen*>(play.stack.under());
                REQUIRE(map != nullptr);
                double nearest = 1e9;
                for (const sim::StarSight& star : map->view().stars) {
                    const render::Point at = map->viewport().to_screen(star.x, star.y);
                    nearest = std::min(nearest, std::max(std::abs(frame.x + (frame.w - 1) / 2.0 - at.x),
                                                         std::abs(frame.y + (frame.h - 1) / 2.0 - at.y)));
                }
                CHECK(nearest == 0.0);  // before #1805 it stood some pixels too high
                ++stars;
            } else if (top.name() == "planets-list" && box.mark->kind == Kind::planet) {
                // The dark field round the planet: as much of it above the frame as below, at the left as at the right.
                play.stack.handle(mouse(ui::InputEvent::Type::mouse_move, {1, 1}));
                const ui::Surface s = plain(play);
                const auto room = [&](render::Point at, render::Point by) {
                    const std::uint8_t ground = s.pixels().at(at);
                    std::int32_t n = 0;
                    while (in_picture(s, {at.x + by.x, at.y + by.y}) &&
                           s.pixels().at({at.x + by.x, at.y + by.y}) == ground) {
                        at = {at.x + by.x, at.y + by.y};
                        ++n;
                    }
                    return n;
                };
                const render::Point last{frame.x + frame.w - 1, frame.y + frame.h - 1};
                const std::int32_t above = room({frame.x, frame.y}, {0, -1}), below = room(last, {0, 1});
                const std::int32_t left = room({frame.x, frame.y}, {-1, 0}), right = room(last, {1, 0});
                CAPTURE(frame.x, frame.y, frame.w, frame.h, above, below, left, right);
                CHECK(above > 0);
                CHECK(above == below);  // before #2434 it stood four rows too high
                CHECK(std::abs(left - right) <= 1);
                ++fields;
                if (const std::string to = content::environment_variable("OPENMOO2_MARK_PICTURES"); !to.empty()) {
                    ui::Surface whole = plain(play);
                    play.guide->draw(whole);
                    test::keep_picture(content::from_utf8(to) / ("tutorial-" + std::string{size.name} + ".ppm"),
                                       whole.pixels(), whole.palette());
                }
            } else if (top.name() == "battle-target" || top.name() == "audience") {
                // The game lights the same thing when the pointer is on it: its brackets, or the words of the menu.
                play.stack.handle(mouse(ui::InputEvent::Type::mouse_move, {1, 1}));
                const ui::Surface without = plain(play);
                play.stack.handle(
                    mouse(ui::InputEvent::Type::mouse_move, {frame.x + frame.w / 2, frame.y + frame.h / 2}));
                const ui::Surface with = plain(play);
                const render::Rect area = grown(frame, 4);
                const render::Rect own = changed(without, with, area);
                CAPTURE(frame.x, frame.y, frame.w, frame.h, own.x, own.y, own.w, own.h);
                REQUIRE_FALSE(own.empty());
                if (top.name() == "battle-target") {
                    // With the German data the game's words about the planet reach over its left and upper corners.
                    CHECK(own.x + own.w == frame.x + frame.w);
                    CHECK(own.y + own.h == frame.y + frame.h);
                    exact += own == frame ? 1 : 0;
                    ++planets;
                } else {
                    const std::int32_t left = own.x - frame.x, high = own.y - frame.y;
                    CHECK(left > 0);
                    CHECK(left == high);
                    CHECK(frame.x + frame.w - own.x - own.w == left);
                    CHECK(frame.y + frame.h - own.y - own.h == left);
                    ++words;
                }
            }
        });
        CHECK(corners == 1);  // the sentence that says how a place is marked; with light it is another (#2501)
        CHECK(stars == 3);    // the home star, the scout's and the fleet's
        CHECK(planets == 1);
        CHECK((exact == 1 || data_dir().ends_with("-de")));
        CHECK(words == 1);
        CHECK(fields == 1);
    }
}

TEST_CASE("tutorial places: the home star is in the middle of its frame at every distance (#1805, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    constexpr std::size_t kLook = 6;  // the step that shows the home star
    constexpr std::uint16_t kHome = 4;
    for (const bool seamless : {false, true}) {
        for (const Size& size : kSizes) {
            CAPTURE(seamless, size.name);
            Play play(data_dir(), folder("tutorial-star"), 0, 60);
            play.session.comforts.seamless_zoom = seamless;
            play.stack.set_canvas(size.canvas);
            while (!(play.guide->step() == kLook && play.guide->layer().shown() &&
                     play.stack.top()->name() == "galaxy-map") &&
                   play.ticks < kMostTicks) {
                play.step();
            }
            const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(play.stack.top());
            REQUIRE(map != nullptr);
            int measured = 0;
            for (int turn = 0; turn < 5; ++turn) {
                const sim::StarSight& star = map->view().stars[kHome];
                if (turn > 0) {  // past the guide: the wheel brings the map closer to the star
                    ui::InputEvent wheel =
                        mouse(ui::InputEvent::Type::mouse_wheel, map->viewport().to_screen(star.x, star.y));
                    wheel.wheel = 1;
                    play.stack.handle(wheel);
                }
                for (int i = 0; i < 24; ++i) {
                    play.stack.tick();
                }
                play.stack.draw(play.surface);
                play.guide->draw(play.surface);
                const auto& box = play.guide->layer().shown();
                REQUIRE(box);
                if (!box->mark) {
                    continue;
                }
                const auto exact = map->viewport().to_screen_exactly(star.x, star.y);
                const render::Rect frame = box->mark->place;
                CAPTURE(turn, exact.x, exact.y, frame.x, frame.y, frame.w, frame.h);
                CHECK(std::abs(frame.x + (frame.w - 1) / 2.0 - exact.x) <= 1.0);
                CHECK(std::abs(frame.y + (frame.h - 1) / 2.0 - exact.y) <= 1.0);
                CHECK(frame.w == frame.h);
                ++measured;
            }
            CHECK(measured > 0);
        }
    }
}

TEST_CASE(
    "tutorial places: the ring of a star stays on the map, off the fleet's box and beside the words (#2463, needs "
    "MOO2_LBX_DIR)",
    "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const Size& size : kSizes) {
        CAPTURE(size.name);
        Play play(data_dir(), folder("tutorial-ring"), 0, 40);
        play.stack.set_canvas(size.canvas);
        AccessSettings look;
        look.calm = true;
        ui::set_access_look(look);
        int on_map = 0, beside_fleet = 0;
        play_all(play, [&](const ui::TutorialBox& box, const ui::Screen& top) {
            if (!box.mark || !box.mark->ring_in) {
                return;
            }
            const auto live = top.live_box();
            CAPTURE(box.title, box.screen);
            (live ? beside_fleet : on_map) += 1;
            const render::Rect map = ui::tutorial_inside("galaxy-map", play.stack.picture_size());
            CHECK(box.mark->ring_in == map);
            CHECK(box.mark->ring_out.empty() == !live);
            const ui::Surface bare = plain(play);
            const ui::TutorialLayer& layer = play.guide->layer();
            const render::Rect ring = ui::star_ring_area(box.mark->place);
            int lit = 0, wrong = 0, hidden = 0;
            for (std::int32_t y = ring.y; y < ring.y + ring.h; ++y) {
                for (std::int32_t x = ring.x; x < ring.x + ring.w; ++x) {
                    const render::Point at{x, y};
                    if (!in_picture(bare, at)) {
                        continue;
                    }
                    if (layer.covers(at)) {
                        ++hidden;
                        continue;
                    }
                    if (play.surface.pixels().at(at) == bare.pixels().at(at)) {
                        continue;
                    }
                    const bool on_box = live && top.in_picture(live->box).contains(at);
                    ++(map.contains(at) && !on_box ? lit : wrong);
                }
            }
            CHECK(lit > 100);
            CHECK(wrong == 0);
            CHECK(hidden == 0);
        });
        ui::set_access_look({});
        CHECK(on_map > 0);
        CHECK(beside_fleet > 0);
    }
}

TEST_CASE(
    "tutorial places: the ring of the home star is whole in the area of a green empire, with calm pictures and with "
    "light "
    "(#2516, needs MOO2_LBX_DIR)",
    "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const MapAreaStyle style : {MapAreaStyle::off, MapAreaStyle::soft, MapAreaStyle::glow}) {
        for (const bool light : {false, true}) {
            CAPTURE(static_cast<int>(style), light);
            Play play(data_dir(), folder("tutorial-green"), 0, 40);
            play.session.overlays.areas = style;
            play.settings.comforts.tutorial_light = light;
            AccessSettings look;
            look.calm = true;
            ui::set_access_look(look);
            const auto star = [&play] {
                const auto& box = play.guide->layer().shown();
                return play.ticks % 4 == 0 && box && box->screen == "galaxy-map" && box->mark && box->mark->ring_in;
            };
            while (!star() && play.ticks < kMostTicks) {
                play.step();
            }
            const bool found = star();
            const ui::Surface bare = plain(play);
            ui::set_access_look({});
            REQUIRE(found);
            const render::Rect place = play.guide->layer().shown()->mark->place;
            // The middle line of the ring, all the way round.
            const double radius = std::hypot(place.w, place.h) / 2.0 + 14.0;
            int lit = 0;
            for (int i = 0; i < 100; ++i) {
                const double turn = i * 0.0628318;
                const render::Point at{
                    static_cast<std::int32_t>(std::lround(place.x + (place.w - 1) / 2.0 + radius * std::cos(turn))),
                    static_cast<std::int32_t>(std::lround(place.y + (place.h - 1) / 2.0 + radius * std::sin(turn)))};
                lit += in_picture(bare, at) && ::light(play.surface, at) > ::light(bare, at) + 15.0 ? 1 : 0;
            }
            CHECK(lit >= 90);
        }
    }
}

TEST_CASE(
    "tutorial places: with light every mark has its ring or its whole frame, in its own window and beside the words "
    "(#2501, needs MOO2_LBX_DIR)",
    "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const Size& size : kSizes) {
        CAPTURE(size.name);
        Play play(data_dir(), folder("tutorial-light"), 0, 40);
        play.session.language = size.german ? Language::german : Language::english;
        play.settings.comforts.tutorial_light = true;
        play.stack.set_canvas(size.canvas);
        int rings = 0, frames = 0, broken = 0, under_words = 0, lines = 0, framed = 0, named = 0, chosen = 0;
        play_all(play, [&](const ui::TutorialBox& /*seen*/, const ui::Screen& top) {
            const ui::Surface bare = plain(play);
            ui::Surface again = bare;
            play.guide->draw(again);
            const ui::TutorialBox box = play.guide->layer().shown().value();
            std::vector<ui::TutorialMark> marks = box.more_marks;
            if (box.mark) {
                marks.push_back(*box.mark);
            }
            INFO(box.text);
            CHECK(box.text.find(size.german ? "Ecken" : "corners") == std::string::npos);
            framed += box.text.find(size.german ? "umrahmt" : "framed") != std::string::npos ? 1 : 0;
            for (const ui::TutorialMark& mark : marks) {
                INFO(box.title << " on '" << top.name() << "'");
                REQUIRE(mark.light);
                if (mark.on_boxes) {
                    continue;  // at these sizes a box has the dots of the picture
                }
                // The mark with light and without, both without brackets: what differs is the light.
                const auto with = [&](bool light) {
                    ui::Surface s = bare;
                    ui::TutorialMark one = mark;
                    one.light = light;
                    const formats::Vga6Palette palette = bare.palette();
                    ui::NativePainter painter(s, palette, nullptr);
                    ui::draw_star_ring(painter, one);
                    ui::draw_tutorial_mark(painter, nullptr, one, 0);
                    return s;
                };
                const ui::Surface lit = with(true), dark = with(false);
                const render::Rect window =
                    mark.ring_in ? *mark.ring_in
                                 : mark.light_in.value_or(render::Rect{0, 0, bare.width(), bare.height()});
                const render::Rect area = render::intersect(ui::mark_light_area(mark), window);
                int wrong = 0, dots = 0, hidden = 0;
                std::vector<int> columns(static_cast<std::size_t>(area.w)), rows(static_cast<std::size_t>(area.h));
                for (std::int32_t y = 0; y < bare.height(); ++y) {
                    for (std::int32_t x = 0; x < bare.width(); ++x) {
                        if (lit.pixels().at({x, y}) == dark.pixels().at({x, y})) {
                            continue;
                        }
                        if (!area.contains({x, y})) {
                            ++wrong;
                            continue;
                        }
                        ++dots;
                        hidden += play.guide->layer().covers({x, y}) ? 1 : 0;
                        ++columns[static_cast<std::size_t>(x - area.x)];
                        ++rows[static_cast<std::size_t>(y - area.y)];
                    }
                }
                CHECK(wrong == 0);
                CHECK((mark.framed ? dots == 0 : dots > 100));
                // The frame of a line stands round its words: they are where the letters get brighter with the mark.
                if (mark.kind == Kind::line && mark.parts.size() < 2 && !mark.frame) {
                    REQUIRE(mark.words);
                    const render::Rect words = *mark.words;
                    const render::Rect glow = changed(bare, dark, render::intersect(mark.place, grown(words, 1)));
                    CAPTURE(words.x, words.y, words.w, words.h, glow.x, glow.y, glow.w, glow.h);
                    CHECK(words.w > 10);
                    CHECK(words.h > 5);
                    CHECK(words.h < 20);
                    CHECK(std::abs(glow.x - std::max(words.x, mark.place.x)) <= 1);
                    CHECK(std::abs(glow.y - std::max(words.y, mark.place.y)) <= 1);
                    CHECK(std::abs(glow.x + glow.w - words.x - words.w) <= 1);
                    CHECK(std::abs(glow.y + glow.h - words.y - words.h) <= 1);
                    ++lines;
                }
                named += mark.frame && top.name() == "colonies-list" ? 1 : 0;
                chosen += mark.frame && top.name() == "colony-popup" ? 1 : 0;
                under_words += hidden > 0 ? 1 : 0;
                ++(mark.ring_in ? rings : frames);
                // Two sides of the frame cross every column and row of its middle part; letters may take some away.
                if (!mark.ring_in && !mark.framed) {
                    const auto seen = [](const std::vector<int>& sides) {
                        return std::ranges::count_if(sides, [](int n) { return n >= 4; }) * 10 >= std::ssize(sides) * 7;
                    };
                    if (!seen(columns) || !seen(rows)) {
                        ++broken;
                        UNSCOPED_INFO("broken frame: " << box.title << " on '" << top.name() << "'");
                    }
                }
            }
        });
        CAPTURE(rings, frames, broken, under_words, lines);
        CHECK(framed == 1);  // the sentence that says how a place is marked (#2501)
        CHECK(lines == 2);   // the project and the freighters
        CHECK(named == 1);   // the whole field of the colony's name (#2613)
        CHECK(chosen == 1);  // one frame round INVADE and BOMBARD (#2617)
        CHECK(rings == 3);
        CHECK(frames > 35);
        CHECK(broken == 0);
        CHECK(under_words <= 3);  // where a window leaves only a strip free, the words stand over a part of the light
    }
}

TEST_CASE(
    "tutorial places: with light a star under the fleet's box has a frame over it, as the corners are (#2501, needs "
    "MOO2_LBX_DIR)",
    "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    // Until the guide marks the star to fly to beside the open box of the fleet.
    const auto to_the_star = [](Play& play) {
        while (play.ticks < kMostTicks) {
            play.step();
            const auto& box = play.guide->layer().shown();
            if (play.ticks % 4 == 0 && box && box->screen == "fleet-panel" && box->mark &&
                box->mark->kind == Kind::star) {
                return;
            }
        }
        FAIL("the star was never marked");
    };
    const auto under_box = [](Play& play, const render::Rect& mark) {
        const ui::Screen& panel = *play.stack.top();
        return panel.in_picture(panel.live_box().value().box).contains({mark.x + mark.w / 2, mark.y + mark.h / 2});
    };
    // A star of the map that lies under that box, and is no place of the tutorial.
    int hidden = -1;
    {
        Play play(data_dir(), folder("tutorial-under-1"), 0, 40);
        to_the_star(play);
        const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(play.stack.under());
        REQUIRE(map != nullptr);
        const auto& stars = map->view().stars;
        for (std::size_t i = 0; i < stars.size(); ++i) {
            const render::Point at = map->viewport().to_screen(stars[i].x, stars[i].y);
            if (i != 4 && i != 6 && i != 10 && under_box(play, {at.x, at.y, 1, 1})) {
                hidden = static_cast<int>(i);
            }
        }
        REQUIRE(hidden >= 0);
    }
    for (const bool light : {false, true}) {
        CAPTURE(light, hidden);
        const fs::path root = folder("tutorial-under-2");
        const std::string home = R"("places": [{"id": "home", "star": 4})";
        const std::string fly = R"("mark": "star", "place": "colony", "text": "note.send_scout")";
        const fs::path campaign =
            changed_copy(root, {{home, home + std::format(R"(, {{"id": "hidden", "star": {}}})", hidden)},
                                {fly, R"("mark": "star", "place": "hidden", "text": "note.send_scout")"}});
        Play play(data_dir(), root, 0, 40, campaign);
        play.settings.comforts.tutorial_light = light;
        to_the_star(play);
        const ui::TutorialMark mark = *play.guide->layer().shown()->mark;
        REQUIRE(under_box(play, mark.place));
        CHECK(mark.ring_in.has_value() == !light);
        const ui::Surface bare = plain(play);
        ui::Surface shown = bare;
        play.guide->draw(shown);
        const render::Rect round = grown(mark.place, 10);
        int seen = 0;
        for (std::int32_t y = round.y; y < round.y + round.h; ++y) {
            for (std::int32_t x = round.x; x < round.x + round.w; ++x) {
                seen += in_picture(bare, {x, y}) && bare.pixels().at({x, y}) != shown.pixels().at({x, y}) ? 1 : 0;
            }
        }
        CHECK(seen > (light ? 100 : 15));
    }
}

TEST_CASE(
    "tutorial places: the colony's whole name field and both buttons of the choice have one frame, in every look "
    "(#2613, #2617, needs MOO2_LBX_DIR)",
    "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    struct Look {
        bool light, calm;
        Size size;
    };
    // Every look once, and every size: a whole play each.
    for (const Look& look : {Look{false, false, kSizes[0]}, Look{true, false, kSizes[1]}, Look{false, true, kSizes[2]},
                             Look{true, true, kSizes[0]}}) {
        const Size& size = look.size;
        CAPTURE(size.name, look.light, look.calm);
        Play play(data_dir(), folder("tutorial-one-frame"), 0, 40);
        play.session.language = size.german ? Language::german : Language::english;
        play.settings.comforts.tutorial_light = look.light;
        play.stack.set_canvas(size.canvas);
        AccessSettings access;
        access.calm = look.calm;
        ui::set_access_look(access);
        int names = 0, choices = 0;
        play_all(play, [&](const ui::TutorialBox& box, const ui::Screen& top) {
            if (!box.mark || (top.name() != "colonies-list" && top.name() != "colony-popup")) {
                return;
            }
            // One button alone is marked as every other: RETURN on the way back out of the list, or CANCEL.
            if (box.mark->kind == Kind::button && box.more_marks.empty()) {
                CHECK_FALSE(box.mark->frame);
                return;
            }
            const ui::Surface bare = plain(play);
            // The rows and columns of the frame's line where the picture is another one than without the mark.
            const auto round = [&](const render::Rect& line) {
                ui::Surface drawn = bare;
                play.guide->draw(drawn);
                int corners = 0;
                for (const std::int32_t x : {line.x + 1, line.x + line.w - 2}) {
                    for (const std::int32_t y : {line.y + 1, line.y + line.h - 2}) {
                        corners += changed(bare, drawn, {x - 3, y - 3, 7, 7}).empty() ? 0 : 1;
                    }
                }
                return corners;
            };
            REQUIRE(box.mark->frame);
            const render::Rect line = *box.mark->frame;
            CAPTURE(line.x, line.y, line.w, line.h);
            CHECK(round(line) == 4);
            if (top.name() == "colonies-list") {
                CHECK(box.more_marks.empty());
                CHECK(line.w > box.mark->place.w - 4);  // not only the words
                CHECK((line.h > 24 && line.h < 31));    // and in this row alone
                ++names;
            } else {
                REQUIRE(box.more_marks.size() == 1);
                const ui::TutorialMark& other = box.more_marks.front();
                CHECK((other.framed && !other.frame && !box.mark->framed));
                for (const render::Rect& button : {box.mark->place, other.place}) {
                    CHECK(render::intersect(line, button) == button);
                }
                // CANCEL, the lowest button, stays outside but for the edge it shares.
                const render::Rect cancel = top.in_boxes(top.held_buttons().front().field);
                CHECK(render::intersect(line, cancel).h <= 1);
                ++choices;
            }
        });
        ui::set_access_look({});
        CHECK(names == 1);
        CHECK(choices >= 1);
    }
}

TEST_CASE("tutorial places: a glow lies on the letters of its button (#1810, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const Size& size : kSizes) {
        CAPTURE(size.name);
        Play play(data_dir(), folder("tutorial-glow"), 0, 60);
        play.stack.set_canvas(size.canvas);
        int buttons = 0;
        play_all(play, [&](const ui::TutorialBox& /*seen*/, const ui::Screen& top) {
            // Drawing a box may make its held pictures anew: the marks are asked after it, as in the program.
            const ui::Surface before = plain(play);
            ui::Surface again = before;
            play.guide->draw(again);
            const ui::TutorialBox box = play.guide->layer().shown().value();
            std::vector<ui::TutorialMark> marks = box.more_marks;
            if (box.mark) {
                marks.push_back(*box.mark);
            }
            for (const ui::TutorialMark& mark : marks) {
                if (mark.kind != Kind::button || mark.lit == nullptr || mark.sinks) {
                    continue;
                }
                ui::Surface after = before;
                const formats::Vga6Palette palette = before.palette();
                ui::NativePainter painter(after, palette, nullptr);
                ui::draw_tutorial_mark(painter, nullptr, mark, 0);
                // Every pixel that glows is a letter of the button: darker than the metal beside the word, or lighter.
                const auto glows = [&](render::Point p) {
                    return in_picture(before, p) && before.pixels().at(p) != after.pixels().at(p);
                };
                double metal = 0.0;
                int beside = 0, glowing = 0, darker = 0, lighter = 0;
                for (const bool count : {false, true}) {
                    for (std::int32_t y = mark.place.y; y < mark.place.y + mark.place.h; ++y) {
                        for (std::int32_t x = mark.place.x; x < mark.place.x + mark.place.w; ++x) {
                            const bool is = glows({x, y});
                            if (!count && !is && (glows({x - 1, y}) || glows({x + 1, y}))) {
                                metal += light(before, {x, y});
                                ++beside;
                            } else if (count && is) {
                                ++glowing;
                                darker += light(before, {x, y}) < metal / beside ? 1 : 0;
                                lighter += light(before, {x, y}) > metal / beside ? 1 : 0;
                            }
                        }
                    }
                }
                INFO(box.title << " on '" << top.name() << "': " << glowing << " pixels glow, " << darker
                               << " of them are darker than the metal, " << lighter << " lighter");
                if (glowing == 0) {
                    continue;  // the pointer is on it: the game itself shows it lit
                }
                CHECK(glowing > 50);
                CHECK(std::max(darker, lighter) * 100 >= glowing * 85);
                ++buttons;
            }
        });
        CHECK(buttons > 15);
    }
}

TEST_CASE("tutorial places: the box leaves the ground combat in sight (#1811, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const Size& size : kSizes) {
        CAPTURE(size.name);
        Play play(data_dir(), folder("tutorial-ground"), 0, 400);  // the fight goes on for a while
        play.session.language = size.german ? Language::german : Language::english;
        play.stack.set_canvas(size.canvas);
        int seen = 0, hidden = 0;
        while (!play.over() && play.ticks < kMostTicks) {
            play.step();
            if (!play.guide->running() && play.guide->step() > 0) {
                break;  // the last step is done
            }
            const auto* ground = dynamic_cast<const ui::GroundScreen*>(play.stack.top());
            const auto& box = play.guide->layer().shown();
            if (ground == nullptr || !box || box->screen != "ground-combat") {
                continue;
            }
            const auto at = play.guide->layer().layout();
            REQUIRE(at);
            CHECK_FALSE(play.guide->layer().crowded());
            const ui::ScenePlaces places = ui::ScenePlaces::for_canvas(play.stack.picture_size());
            for (const ui::GroundDraw& d : ground->model().picture()) {
                if (d.kind != ui::GroundDraw::Kind::unit || d.state == ui::UnitState::none) {
                    continue;
                }
                const ui::GroundAnim a = ui::ground_anim(d.side, d.state, d.cls, false);
                const render::Rect troop{d.at.x + places.side_x(d.side), d.at.y + places.rows, a.w, a.h};
                ++seen;
                hidden += render::intersect(troop, at->box).empty() ? 0 : 1;
            }
            for (const std::size_t side : {std::size_t{0}, std::size_t{1}}) {  // who is left
                const render::Rect numbers{ui::kGroundBoxX.at(side) + places.side_x(side), ui::kGroundBoxY,
                                           ui::kGroundBoxW, ui::kGroundBoxH};
                CHECK(render::intersect(numbers, at->box).empty());
            }
        }
        CHECK(seen > 100);
        CHECK(hidden == 0);
    }
}

TEST_CASE("tutorial places: the box leaves the landing in sight (#1811, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const Size& size : kSizes) {
        CAPTURE(size.name);
        Play play(data_dir(), folder("tutorial-landing"), 0, 400);  // the landers come down in four seconds
        play.session.language = size.german ? Language::german : Language::english;
        play.stack.set_canvas(size.canvas);
        std::optional<ui::Surface> first;
        int pictures = 0, seen = 0;
        while (!play.over() && play.guide->step() < 17 && play.ticks < kMostTicks) {
            play.step();
            const auto* landing = dynamic_cast<const ui::LandingScreen*>(play.stack.top());
            const auto& box = play.guide->layer().shown();
            if (landing == nullptr || landing->overlay() != nullptr || !box || box->screen != "landing" ||
                play.ticks % 20 != 0) {
                continue;
            }
            const auto at = play.guide->layer().layout();
            REQUIRE(at);
            CHECK_FALSE(play.guide->layer().crowded());
            // What is new in the landscape after four seconds are the two landers.
            const ui::Surface now = plain(play);
            first = first ? first : now;
            if (++pictures <= 13) {
                continue;
            }
            const render::Rect landers = changed(*first, now, {0, now.height() - 180, now.width(), 180});
            CAPTURE(landers.x, landers.y, landers.w, landers.h, at->box.x, at->box.y, at->box.w);
            CHECK(landers.w > 100);  // both of them
            CHECK(render::intersect(landers, at->box).empty());
            seen += landers.empty() ? 0 : 1;
        }
        CHECK(seen > 3);
    }
}

TEST_CASE("tutorial places: the words about the best planet are true for the list (#1809, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool german : {false, true}) {
        CAPTURE(german);
        Play play(data_dir(), folder("tutorial-best"), 0, 60);
        play.session.language = german ? Language::german : Language::english;
        bool found = false;
        play_all(play, [&](const ui::TutorialBox& box, const ui::Screen& top) {
            const auto* list = dynamic_cast<const ui::PlanetsListScreen*>(&top);
            if (list == nullptr || !box.mark || box.mark->kind != Kind::planet) {
                return;
            }
            found = true;
            constexpr std::int32_t kPitch = 55;  // about a line of the list
            const auto& order = list->state().list.order;
            const render::Rect frame = box.mark->place;
            const auto line = static_cast<std::size_t>((frame.y + frame.h / 2 - ui::kPlanetFieldTop) / kPitch);
            REQUIRE(line < order.size());
            const auto most = [&](std::size_t at) {
                return static_cast<int>(list->view().planets.at(order[at]).max_population);
            };
            int others = 0;
            const sim::PlanetsListPlanet& best = list->view().planets.at(order[line]);
            for (std::size_t p = 0; p < order.size(); ++p) {
                if (p == line) {
                    continue;
                }
                // Nothing in the list beats it (#1809): the player sees food, minerals, size and room.
                const sim::PlanetsListPlanet& other = list->view().planets.at(order[p]);
                CAPTURE(p, other.food, other.minerals, other.size, best.food, best.minerals, best.size);
                CHECK(other.food <= best.food);
                CHECK(other.minerals <= best.minerals);
                CHECK(other.size <= best.size);
                others = std::max(others, most(p));
            }
            CAPTURE(box.text, most(line), others);
            CHECK(most(line) > others);  // room for more people than anywhere else
            CHECK(box.text.find(std::to_string(most(line)) + (german ? " Leute" : " people")) != std::string::npos);
            // The disc of the planet reaches as far to the left of the frame's middle as to the right (#1812). Up and
            // down the frame stands in the middle of the dark field (#2434, above): the disc lies higher, its name
            // below it, and there is still room over it.
            const ui::Surface s = plain(play);
            const render::Point centre{frame.x + frame.w / 2, frame.y + frame.h / 2};
            const auto ink = [&](render::Point p) { return light(s, p) >= 6.0; };
            std::int32_t left = 0, right = 0, up = 0;
            for (std::int32_t d = 1; d <= 16; ++d) {
                left = ink({centre.x - d, centre.y}) ? d : left;
                right = ink({centre.x + d, centre.y}) ? d : right;
                up = ink({centre.x, centre.y - d}) ? d : up;
            }
            CAPTURE(left, right, up);
            CHECK(left > 5);
            CHECK(std::abs(left - right) <= 1);
            CHECK(up >= left);
            CHECK(up <= frame.h / 2 - 4);
        });
        CHECK(found);
    }
}

TEST_CASE("tutorial places: a way back is called by the word on its button (#1808, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool german : {false, true}) {
        CAPTURE(german);
        Play play(data_dir(), folder("tutorial-back"), 0, 60);
        play.session.language = german ? Language::german : Language::english;
        int backs = 0;
        play_all(play, [&](const ui::TutorialBox& box, const ui::Screen& top) {
            INFO(box.title << " on '" << top.name() << "': " << box.text);
            if (box.text.find(german ? "Hier ist alles getan" : "All is done here") == std::string::npos) {
                return;
            }
            const std::string_view word = top.name() == "fleet-panel" ? "CLOSE" : "RETURN";
            // The word on the button and nothing about its look.
            CHECK(box.text.ends_with(german ? std::format("{}, dann geht es weiter.", word)
                                            : std::format("Press {} to go on.", word)));
            ++backs;
        });
        CHECK(backs >= 5);  // the colony, both fleets, the planets and the races
    }
}
