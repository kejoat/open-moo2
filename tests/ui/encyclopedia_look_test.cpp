// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How the encyclopedia looks (#2627 to #2632): plain letters in the list, its arrow and headings, the room behind the
// pictures. No game data: made-up letters and pictures on a palette with the colours of the window.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <map>
#include <memory>
#include <numeric>
#include <string>
#include <vector>

#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/encyclopedia_screen.hpp"
#include "openmoo2/ui/stop_picture.hpp"
#include "openmoo2/ui/tech_tree_screen.hpp"
#include "openmoo2/ui/turning_picture.hpp"

using namespace openmoo2;
using Area = ui::BookArea;
using Kind = ui::Transition::Kind;

namespace {

// Places in the palette: the greens and whites of the window, two shades of the room's lines, a picture.
constexpr std::uint8_t kShade = 5, kLacks = 6, kPlain = 7, kHas = 8, kBright = 9, kWhite = 10, kBrightWhite = 11;
constexpr std::uint8_t kBand = 12, kFaintLine = 20, kLine = 21, kPictureColour = 77;

// Every letter is two pixels, one of its body and one of its shade.
std::shared_ptr<ui::MetalArt> letter_art() {
    auto fonts = std::make_shared<render::FontSet>();
    for (render::FontFace& face : fonts->faces) {
        face.height = 7;
        face.advance.fill(6);
        for (auto& glyph : face.glyphs) {
            glyph = {{.x = 2, .y = 3, .slot = 1}, {.x = 3, .y = 3, .slot = 0}};
        }
    }
    auto art = std::make_shared<ui::MetalArt>();
    art->fonts = std::move(fonts);
    for (std::uint8_t grey = 0; grey < 64; ++grey) {  // the colour search passes over the highest red a palette has
        art->palette[std::size_t{100} + grey] = {grey, grey, grey};
    }
    art->palette[kShade] = {11, 11, 13};
    art->palette[kBand] = {1, 14, 1};
    art->palette[kLacks] = {18, 36, 14};
    art->palette[kPlain] = {25, 42, 19};
    art->palette[kHas] = {34, 50, 24};
    art->palette[kBright] = {46, 57, 34};
    art->palette[kWhite] = {52, 52, 55};
    art->palette[kBrightWhite] = {60, 60, 62};
    art->palette[kFaintLine] = {0, 5, 0};
    art->palette[kLine] = {0, 19, 0};
    return art;
}

ui::BookPage page_named(const std::string& name, ui::BookState state = ui::BookState::general) {
    ui::BookPage page;
    page.name = page.key = name;
    page.state = state;
    return page;
}

// A still picture in one colour; so many columns at its left are clear.
std::shared_ptr<const render::Sprite> still_picture(render::Size size, std::int32_t clear = 0) {
    auto sprite = std::make_shared<render::Sprite>();
    sprite->size = size;
    sprite->coding = render::Sprite::Coding::raw;
    for (std::int32_t i = 0; i < size.w * size.h; ++i) {
        sprite->bytes.push_back(i % size.w < clear ? std::uint8_t{0} : kPictureColour);
    }
    return sprite;
}

ui::InputEvent pointer(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = ui::MouseButton::left;
    return e;
}
void point_at(ui::Screen& s, render::Point at) {
    s.handle(pointer(ui::InputEvent::Type::mouse_move, at));
}
void press(ui::Screen& s, ui::Key which) {
    ui::InputEvent e;
    e.key = which;
    s.handle(e);
}

// How many pixels of a place have each colour; black ones do not count.
std::map<int, int> colours_in(const ui::Surface& surface, const render::Rect& place) {
    std::map<int, int> out;
    for (std::int32_t y = place.y; y < place.y + place.h; ++y) {
        for (std::int32_t x = place.x; x < place.x + place.w; ++x) {
            if (const int colour = surface.pixels().at({x, y}); colour != 0) {
                ++out[colour];
            }
        }
    }
    return out;
}
int all_of(const std::map<int, int>& colours) {
    return std::accumulate(colours.begin(), colours.end(), 0, [](int sum, const auto& c) { return sum + c.second; });
}

// The names of an entry's line, without the arrow before them.
render::Rect names_of(const ui::EncyclopediaScreen& s, std::size_t entry) {
    const render::Rect whole = s.entry_rect(entry).value();
    const std::int32_t left = s.layout().list.x - 1;
    return {left, whole.y, whole.x + whole.w - left, whole.h};
}

}  // namespace

TEST_CASE("encyclopedia: the line under the pointer is bright, and only that one (#2417)", "[ui][book]") {
    constexpr render::Size kCanvas{1280, 540};
    auto made = std::make_shared<ui::Book>();
    made->pages = {page_named("Alpha"), page_named("Beta")};
    made->pages[0].links.assign(3, ui::BookLink{.label = "Link", .page = 1});
    ui::EncyclopediaScreen s(letter_art(), made, Language::english, 0);
    ui::Surface surface;
    s.set_canvas(kCanvas);
    surface.set_size(kCanvas);
    const auto bright = [&](const render::Rect& place) {
        s.draw(surface);
        return colours_in(surface, place).contains(kBright);
    };
    REQUIRE(s.entry_rect(1));
    const render::Rect line = names_of(s, 1);
    const render::Point on_line{line.x + 5, line.y + 4};
    CHECK_FALSE(bright(line));
    point_at(s, on_line);
    CHECK(bright(line));
    // The keys have their own light: the pointer's goes out, and the first movement brings it back (review of #2417).
    press(s, ui::Key::tab);
    CHECK_FALSE(bright(line));
    point_at(s, {on_line.x + 1, on_line.y});
    CHECK(bright(line));
    // A button is held and the mouse goes over the list: letting go there presses no line, so none is lit.
    s.handle(pointer(ui::InputEvent::Type::mouse_down, {s.layout().close.x + 5, s.layout().close.y + 5}));
    point_at(s, on_line);
    CHECK_FALSE(bright(line));
    CHECK(s.handle(pointer(ui::InputEvent::Type::mouse_up, on_line)).kind == Kind::stay);
    CHECK(bright(line));
    // Another window lay over it: where the pointer is now is not known.
    s.shown_again();
    CHECK_FALSE(bright(line));
    // A link and an area as well.
    REQUIRE(s.link_rect(1));
    for (const render::Rect& place : {*s.link_rect(1), s.layout().areas[3]}) {
        CHECK_FALSE(bright(place));
        point_at(s, {place.x + 5, place.y + 4});
        CHECK(bright(place));
    }
    // Text, the empty part of the list and the title are nothing to click.
    const auto lit_dots = [&] {
        s.draw(surface);
        return colours_in(surface, {0, 0, kCanvas.w, kCanvas.h}).at(kBright);
    };
    point_at(s, {kCanvas.w - 2, 2});
    const int resting = lit_dots();
    for (const render::Point at : {render::Point{s.layout().page.x + 5, s.layout().page.y + 30},
                                   render::Point{s.layout().list.x + 5, s.layout().list.y + 40},
                                   render::Point{s.layout().page.x + 5, s.layout().page.y + 4}}) {
        point_at(s, at);
        CHECK(lit_dots() == resting);
    }
}

TEST_CASE("encyclopedia: a line is plain letters that differ in brightness only, no edge and no band (#2627, #2628)",
          "[ui][book]") {
    using State = ui::BookState;
    auto made = std::make_shared<ui::Book>();
    made->pages = {page_named("T0"), page_named("T1", State::have), page_named("T2", State::reachable),
                   page_named("T3")};
    for (std::size_t i = 1; i < made->pages.size(); ++i) {
        made->pages[0].links.push_back({"Link", i});
    }
    for (const render::Size canvas : {render::Size{640, 480}, {1280, 540}}) {
        CAPTURE(canvas.w);
        ui::EncyclopediaScreen s(letter_art(), made, Language::english, 0);
        ui::Surface surface;
        s.set_canvas(canvas);
        surface.set_size(canvas);
        const auto seen = [&](render::Point at, const render::Rect& place) {
            point_at(s, at);
            s.draw(surface);
            return colours_in(surface, place);
        };
        const render::Point elsewhere{canvas.w - 2, 2};
        s.draw(surface);
        // The two letters of a name are two pixels of the body and two of the shade. Nothing else is in the line.
        const auto letters = [](int colour) { return std::map<int, int>{{kShade, 2}, {colour, 2}}; };
        constexpr std::array<std::uint8_t, 4> kResting{kBright, kHas, kLacks, kPlain};  // the first page is open
        for (std::size_t i = 0; i < kResting.size(); ++i) {
            CAPTURE(i);
            REQUIRE(s.entry_rect(i));
            const render::Rect line = names_of(s, i);
            CHECK(seen(elsewhere, line) == letters(kResting.at(i)));
            CHECK(seen({line.x + 5, line.y + 5}, line) == letters(kBright));
        }
        // The same for a link, for the switch above the list and for an area.
        REQUIRE(s.link_rect(0));
        REQUIRE(s.mine_rect());
        for (const render::Rect& place : {*s.link_rect(0), *s.mine_rect(), s.layout().areas[3]}) {
            CAPTURE(place.x, place.y);
            const auto resting = seen(elsewhere, place);
            const auto pointed = seen({place.x + 5, place.y + 4}, place);
            CHECK(all_of(resting) == all_of(pointed));
            CHECK_FALSE(resting.contains(kBright));
            CHECK(pointed.contains(kBright));
        }
    }
}

namespace {

// Three groups; the last one has so many entries that the list scrolls.
std::shared_ptr<const ui::Book> three_groups() {
    auto made = std::make_shared<ui::Book>();
    made->groups = {"First", "Second", "Third"};
    for (int i = 0; i < 90; ++i) {
        made->pages.push_back(page_named("T" + std::to_string(10 + i)));
        made->pages.back().group = std::min(i / 4, 2);
    }
    return made;
}

}  // namespace

TEST_CASE("encyclopedia: an arrow has one colour and leaves room before the name (#2629, #2630)", "[ui][book]") {
    for (const render::Size canvas : {render::Size{640, 480}, {1280, 540}}) {
        CAPTURE(canvas.w);
        ui::EncyclopediaScreen s(letter_art(), three_groups(), Language::english, 2);
        ui::Surface surface;
        s.set_canvas(canvas);
        surface.set_size(canvas);
        // What stands left of the names between the heading and the end of an entry's line: only the arrow, in its
        // colour, and so many free columns before the names.
        const auto check_arrow = [&](int group, std::size_t entry, int colour) {
            CAPTURE(group, entry);
            REQUIRE(s.heading_rect(group));
            REQUIRE(s.entry_rect(entry));
            const render::Rect heading = *s.heading_rect(group);
            const render::Rect line = *s.entry_rect(entry);
            const std::int32_t top = heading.y + heading.h;
            const render::Rect place{line.x, top, s.layout().list.x - line.x, line.y + line.h - top};
            s.draw(surface);
            const auto found = colours_in(surface, place);
            REQUIRE(found.size() == 1);
            CHECK(found.begin()->first == colour);
            CHECK(found.begin()->second > 40);
            std::int32_t free = 0;
            while (free < place.w && colours_in(surface, {place.x + place.w - 1 - free, place.y, 1, place.h}).empty()) {
                ++free;
            }
            CHECK(free == 4);  // it was 2
        };
        check_arrow(0, 2, kBright);
        // The pointer on an entry of the next group: a second, weaker arrow.
        const render::Rect other = s.entry_rect(6).value();
        point_at(s, {other.x + 40, other.y + 4});
        check_arrow(1, 6, kPlain);
        check_arrow(0, 2, kBright);
    }
}

namespace {

// Two groups of two entries: the list has no scroll bar, so its lines go on where that would be.
std::shared_ptr<const ui::Book> short_groups() {
    auto made = std::make_shared<ui::Book>();
    made->groups = {"First", "Second"};
    for (int i = 0; i < 4; ++i) {
        made->pages.push_back(page_named("T" + std::to_string(i)));
        made->pages.back().group = i / 2;
    }
    return made;
}

}  // namespace

TEST_CASE("encyclopedia: beside a short list the group of the line under the pointer is lit, too (#2631)",
          "[ui][book]") {
    ui::EncyclopediaScreen s(letter_art(), short_groups(), Language::english, 0);
    ui::Surface surface;
    s.draw(surface);
    const render::Rect line = s.entry_rect(3).value();
    point_at(s, {s.layout().entry_bar.x + 3, line.y + 4});
    s.draw(surface);
    CHECK(colours_in(surface, names_of(s, 3)).contains(kBright));
    const auto heading = [&](int group) {
        const render::Rect place = s.heading_rect(group).value();
        return colours_in(surface, {place.x, place.y, place.w, place.h - 1});
    };
    CHECK_FALSE(heading(0).contains(kBrightWhite));
    CHECK(heading(1).contains(kBrightWhite));
}

TEST_CASE("encyclopedia: a short list opens the line that is pressed at its right end (#2468)", "[ui][book]") {
    ui::EncyclopediaScreen s(letter_art(), short_groups(), Language::english, 0);
    ui::Surface surface;
    s.draw(surface);
    const render::Point at{s.layout().entry_bar.x + 3, s.entry_rect(3).value().y + 4};
    CHECK(s.click_sound(at) == ui::ClickSound::field);
    s.handle(pointer(ui::InputEvent::Type::mouse_down, at));
    CHECK(s.page() == 3);
}

TEST_CASE("encyclopedia: the heading of the group that is looked through is a brighter white (#2631)",
          "[ui][book][mark]") {
    for (const render::Size canvas : {render::Size{640, 480}, {1280, 540}}) {
        CAPTURE(canvas.w);
        const auto made = three_groups();
        ui::EncyclopediaScreen s(letter_art(), made, Language::english, 2);
        ui::Surface surface;
        s.set_canvas(canvas);
        surface.set_size(canvas);
        // The groups in sight whose heading is lit; the letters are the same ones, without a bloom.
        const auto lit = [&] {
            std::vector<int> out;
            s.draw(surface);
            for (int group = 0; group < 3; ++group) {
                const auto place = s.heading_rect(group);
                if (!place) {
                    continue;
                }
                // Without its last row, in which an arrow begins.
                const auto found = colours_in(surface, {place->x, place->y, place->w, place->h - 1});
                const int letters = static_cast<int>(made->groups.at(static_cast<std::size_t>(group)).size());
                CHECK(all_of(found) == 2 * letters);
                CHECK(found.contains(kBrightWhite) != found.contains(kWhite));
                if (found.contains(kBrightWhite)) {
                    CHECK(found.at(kBrightWhite) == letters);
                    out.push_back(group);
                }
            }
            return out;
        };
        using Groups = std::vector<int>;
        // Opened by a key: the open entry is the marked one.
        CHECK(lit() == Groups{0});
        // The entry under the pointer, or the heading itself; elsewhere nobody goes through a group.
        const render::Rect other = s.entry_rect(6).value();
        point_at(s, {other.x + 40, other.y + 4});
        CHECK(lit() == Groups{1});
        point_at(s, {other.x + 40, s.heading_rect(0).value().y + 4});
        CHECK(lit() == Groups{0});
        point_at(s, {s.layout().page.x + 30, s.layout().page.y + 30});
        CHECK(lit().empty());
        // The keys go on to the next group; in another part of the window they go through none.
        press(s, ui::Key::down);
        CHECK(lit() == Groups{0});
        press(s, ui::Key::down);
        CHECK(s.page() == 4);
        CHECK(lit() == Groups{1});
        press(s, ui::Key::tab);
        CHECK(lit().empty());
        // At the scroll bar it is the group at the top of the list, also when its heading is out of sight.
        const render::Rect bar = s.layout().entry_bar;
        const render::Point on_bar{bar.x + bar.w / 2, bar.y + bar.h / 2};
        point_at(s, on_bar);
        CHECK(lit() == Groups{0});
        ui::InputEvent wheel = pointer(ui::InputEvent::Type::mouse_wheel, on_bar);
        wheel.wheel = -1;
        s.handle(wheel);
        s.handle(wheel);
        REQUIRE_FALSE(s.heading_rect(0));
        REQUIRE(s.heading_rect(2));
        CHECK(lit().empty());  // the second group is at the top
    }
}

TEST_CASE("encyclopedia: a room in perspective stands behind a picture and stays while it turns (#2632)",
          "[ui][book]") {
    struct Back {
        ~Back() { ui::set_access_look({}, Language::english); }
    } back;
    ui::set_access_look({}, Language::english);
    // A line that goes to the right and back.
    const auto turning = std::make_shared<ui::TurningPicture>();
    for (std::int32_t f = 0; f < 15; ++f) {
        ui::PixelImage image({60, 50});
        for (std::int32_t y = 0; y < image.size.h; ++y) {
            image.set(f, y, kPictureColour);
        }
        turning->frames.push_back(std::move(image));
    }
    for (const render::Size canvas : {render::Size{640, 480}, {854, 480}, {1280, 540}, {1280, 720}}) {
        for (const bool turns : {false, true}) {
            CAPTURE(canvas.w, canvas.h, turns);
            auto book = std::make_shared<ui::Book>();
            book->pages = {page_named("Alpha"), page_named("Beta")};
            book->pages[0].picture = still_picture({60, 50});
            book->pages[0].turns = turns ? 12 : 0;
            bool moves = true;
            ui::EncyclopediaScreen s(letter_art(), book, Language::english, 0);
            s.set_turning([&](int) { return turning; }, [&moves] { return moves; });
            s.set_motion_switch({.press = [&moves] { moves = !moves; }});
            s.set_canvas(canvas);
            const auto look = [&] {
                ui::Surface surface;
                surface.set_size(canvas);
                s.draw(surface);
                const auto dots = surface.pixels().pixels();
                return std::vector<std::uint8_t>(dots.begin(), dots.end());
            };
            // The edges of all that has one of the two colours; no width = nothing.
            const auto edges = [&](const std::vector<std::uint8_t>& dots, int one, int two) {
                render::Point first{canvas.w, canvas.h};
                render::Point last{-1, -1};
                for (std::int32_t y = 0; y < canvas.h; ++y) {
                    for (std::int32_t x = 0; x < canvas.w; ++x) {
                        if (const int dot = dots.at(static_cast<std::size_t>(y * canvas.w + x));
                            dot == one || dot == two) {
                            first = {std::min(first.x, x), std::min(first.y, y)};
                            last = {std::max(last.x, x), std::max(last.y, y)};
                        }
                    }
                }
                return last.x < 0 ? render::Rect{}
                                  : render::Rect{first.x, first.y, last.x - first.x + 1, last.y - first.y + 1};
            };
            const auto before = look();
            CHECK(std::ranges::count(before, kLine) > 1000);
            const render::Rect room = edges(before, kFaintLine, kLine);
            const render::Rect picture = edges(before, kPictureColour, kPictureColour);
            // It has the original's size, twice that where the third column is wide enough, and at most a little less
            // on the page; it stays inside its column, and the picture stands in it.
            const render::Rect column = s.layout().side.w > 0 ? s.layout().side : s.layout().page;
            const std::int32_t times = s.layout().side.w >= 2 * 180 + 19 ? 2 : 1;
            CHECK(room.w <= 180 * times);
            CHECK(room.w > 145 * times);
            CHECK(room.h <= 139 * times);
            CHECK(room.h > 130 * times);
            CHECK(room.x >= column.x);
            CHECK(room.x + room.w <= column.x + column.w);
            CHECK(picture.x > room.x);
            CHECK(picture.x + picture.w < room.x + room.w);
            CHECK(picture.y > room.y);
            CHECK(picture.y + picture.h < room.y + room.h);
            CHECK(s.motion_rect().has_value() == turns);
            if (const auto button = s.motion_rect()) {  // beside the room
                CHECK((button->x + button->w <= room.x || button->x >= room.x + room.w));
            }
            // Time passes, then the picture is held: nothing in the room but the picture changes.
            const auto same_room = [&](const std::vector<std::uint8_t>& now) {
                for (std::size_t i = 0; i < now.size(); ++i) {
                    const auto at = static_cast<std::int32_t>(i);
                    if (room.contains({at % canvas.w, at / canvas.w}) && now[i] != before[i] &&
                        now[i] != kPictureColour && before[i] != kPictureColour) {
                        return false;
                    }
                }
                return true;
            };
            for (int tick = 0; tick < 20; ++tick) {
                s.tick();
            }
            const auto later = look();
            CHECK((later != before || !turns));
            CHECK(same_room(later));
            moves = false;
            const auto held = look();
            CHECK(same_room(held));
            CHECK(std::ranges::count(held, kLine) > 1000);
            s.open(1);  // a page without a picture has none
            CHECK(edges(look(), kFaintLine, kLine).w == 0);
        }
    }
}

TEST_CASE("encyclopedia: the room grows with a larger picture and never leaves its column (#2632)", "[ui][book]") {
    // Where the room and its picture are together, and only the picture.
    struct Seen {
        render::Rect all{};
        render::Rect picture{};
        render::Rect column{};
    };
    const auto look = [](render::Size canvas, std::shared_ptr<const render::Sprite> picture) {
        auto book = std::make_shared<ui::Book>();
        book->pages = {page_named("Alpha")};
        book->pages[0].picture = std::move(picture);
        ui::EncyclopediaScreen s(letter_art(), book, Language::english, 0);
        s.set_canvas(canvas);
        ui::Surface surface;
        surface.set_size(canvas);
        s.draw(surface);
        const auto edges = [&](const std::vector<int>& colours) {
            render::Point first{canvas.w, canvas.h};
            render::Point last{-1, -1};
            for (std::int32_t y = 0; y < canvas.h; ++y) {
                for (std::int32_t x = 0; x < canvas.w; ++x) {
                    if (std::ranges::find(colours, int{surface.pixels().at({x, y})}) != colours.end()) {
                        first = {std::min(first.x, x), std::min(first.y, y)};
                        last = {std::max(last.x, x), std::max(last.y, y)};
                    }
                }
            }
            return render::Rect{first.x, first.y, last.x - first.x + 1, last.y - first.y + 1};
        };
        return Seen{.all = edges({kFaintLine, kLine, kPictureColour}),
                    .picture = edges({kPictureColour}),
                    .column = s.layout().side.w > 0 ? s.layout().side : s.layout().page};
    };
    const auto bottom = [](const render::Rect& r) { return r.y + r.h; };
    // Twice as large it is wider and higher than the room would be: the room is as wide, with the floor below it.
    const Seen grown = look({854, 480}, still_picture({100, 100}));
    CHECK(grown.picture.w == 200);
    CHECK(grown.picture.h == 200);
    CHECK(grown.all.w == 200);
    CHECK(grown.all.h > 210);
    CHECK(grown.all.h <= 222);
    CHECK(bottom(grown.all) > bottom(grown.picture) + 10);
    // Pictures of changed data that are wider than the page: with much that is clear at the left, and full.
    for (const render::Size canvas : {render::Size{640, 480}, {854, 480}}) {
        for (const std::int32_t clear : {380, 0}) {
            CAPTURE(canvas.w, clear);
            const Seen wide = look(canvas, still_picture({480, 139}, clear));
            CHECK(wide.all.x >= wide.column.x);
            CHECK(wide.all.x + wide.all.w <= wide.column.x + wide.column.w);
            CHECK(wide.picture.h >= 139);
        }
    }
}

TEST_CASE("encyclopedia, trial: one picture changes into the other in front of the room (#2632, #2499)", "[ui][book]") {
    struct Back {
        ~Back() { ui::set_access_look({}, Language::english); }
    } back;
    ui::set_access_look({}, Language::english);
    // The turning one is an upright bar, the still one a lying bar, so most dots belong to one of them only.
    constexpr std::int16_t kTurning = 192, kStill = 200;
    const auto turning = std::make_shared<ui::TurningPicture>();
    turning->palette = {.start = 192, .colours = {formats::Vga6{50, 40, 30}}};
    ui::PixelImage upright({60, 60});
    auto lying = std::make_shared<render::Sprite>();
    lying->size = {60, 60};
    lying->coding = render::Sprite::Coding::raw;
    for (std::int32_t y = 0; y < 60; ++y) {
        for (std::int32_t x = 0; x < 60; ++x) {
            if (x >= 20 && x < 40) {
                upright.set(x, y, kTurning);
            }
            lying->bytes.push_back(y >= 20 && y < 40 ? static_cast<std::uint8_t>(kStill) : std::uint8_t{0});
        }
    }
    turning->frames.assign(15, upright);
    const formats::PalettePart colours{.start = 200, .colours = {formats::Vga6{20, 30, 60}}};
    // Without the window: at both ends only the dots of that picture are there, on lines as on the black ground.
    ui::StopPicture trial(turning, ui::to_pixels(*lying), colours, 1);
    std::vector<std::uint8_t> light(std::size_t{80} * 80);
    for (std::size_t i = 0; i < light.size(); ++i) {
        light[i] = static_cast<std::uint8_t>(i % 4);
    }
    const ui::StopPicture::Behind behind{
        .light = light, .width = 80, .at = {10, 10}, .colours = {{{}, {0, 5, 0}, {1, 14, 1}, {0, 19, 0}}}};
    const auto dots = [](const ui::PixelImage& image) {
        std::vector<bool> out;
        for (const std::int16_t v : image.pixels) {
            out.push_back(v != ui::PixelImage::kClear);
        }
        return out;
    };
    CHECK((dots(trial.fade(0, 0, behind).image) == dots(upright)));
    CHECK((dots(trial.fade(0, ui::StopPicture::kFadeTicks, behind).image) == dots(trial.still().image)));
    // In the window: the first picture of the change looks like the one before it, the last one like the still one.
    auto book = std::make_shared<ui::Book>();
    book->pages = {page_named("Alpha")};
    book->pages[0].picture = lying;
    book->pages[0].palette = colours;
    book->pages[0].turns = 12;
    for (const render::Size canvas : {render::Size{640, 480}, {1280, 540}}) {
        CAPTURE(canvas.w);
        bool moves = true;
        ui::EncyclopediaScreen s(letter_art(), book, Language::english, 0);
        s.set_turning([&](int) { return turning; }, [&moves] { return moves; });
        s.set_trial([] { return true; });
        s.set_motion_switch({.press = [&moves] { moves = !moves; }});
        s.set_canvas(canvas);
        ui::Surface surface;
        surface.set_size(canvas);
        const auto look = [&] {  // the page without the button, in real colours
            s.draw(surface);
            const render::Rect column = s.layout().side.w > 0 ? s.layout().side : s.layout().page;
            const render::Rect button = s.motion_rect().value();
            std::vector<formats::Vga6> out;
            for (std::int32_t y = column.y; y < column.y + column.h; ++y) {
                for (std::int32_t x = column.x; x < column.x + column.w; ++x) {
                    out.push_back(button.contains({x, y}) ? formats::Vga6{}
                                                          : surface.palette()[surface.pixels().at({x, y})]);
                }
            }
            return out;
        };
        const auto lines = [&surface] { return std::ranges::count(surface.pixels().pixels(), kLine); };
        using Motion = ui::EncyclopediaScreen::Motion;
        const auto before = look();
        moves = false;
        const auto first = look();
        REQUIRE(s.motion() == Motion::fades_out);
        CHECK((first == before));
        std::ptrdiff_t fewest = lines();
        while (s.motion() == Motion::fades_out) {
            (void)look();
            fewest = std::min<std::ptrdiff_t>(fewest, lines());
            s.tick();
        }
        REQUIRE(s.motion() == Motion::still);
        (void)look();
        CHECK(lines() > 1000);
        CHECK(fewest > 1000);
    }
}

TEST_CASE("technology tree: the letters under the pointer have no green edge, their band stays (#2627)", "[ui][book]") {
    constexpr render::Size kCanvas{1280, 540};
    std::vector<ui::TreeBranch> branches(8);
    for (ui::TreeBranch& b : branches) {
        b.lines.push_back({.kind = ui::TreeLineKind::field, .text = "Field"});
        b.lines.push_back({.kind = ui::TreeLineKind::open, .text = "Line", .page = 1});
    }
    ui::TechTreeScreen tree(letter_art(), branches, Language::english,
                            [](std::size_t) { return ui::Transition::stay(); });
    tree.set_canvas(kCanvas);
    ui::Surface surface;
    surface.set_size(kCanvas);
    tree.draw(surface);
    const render::Rect body = tree.layout().body;
    const render::Rect line{body.x, body.y + ui::kTreeLine, tree.layout().column_width - 4, ui::kTreeLine - 1};
    CHECK(colours_in(surface, line).contains(kLacks));  // open: the dark green
    point_at(tree, {line.x + 20, line.y + 4});
    tree.draw(surface);
    const auto found = colours_in(surface, line);
    CHECK(found.contains(kBright));
    CHECK_FALSE(found.contains(kLacks));
    CHECK(found.at(kBand) > 500);
}
