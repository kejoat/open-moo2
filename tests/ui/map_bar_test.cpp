// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// DESIGN and CODEX in the bottom bar of the galaxy map (#1892): where they are, what they do, and where they are not.
#include "openmoo2/ui/map_bar.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/settings_pages.hpp"
#include "openmoo2/ui/tooltips.hpp"

using namespace openmoo2;
using ui::BarButton;
using ui::MapLayout;

namespace {

constexpr std::array<render::Rect, ui::kPaintedBar> kOriginal{
    ui::kColoniesButton, ui::kPlanetsButton, ui::kFleetsButton, ui::kLeadersButton, ui::kRacesButton, ui::kInfoButton};

MapLayout long_layout(render::Size canvas) {
    MapLayout l = MapLayout::for_canvas(canvas);
    l.long_bar = true;
    return l;
}

// The fields of the long bar from left to right, ZOOM left out.
std::vector<render::Rect> fields(const MapLayout& l) {
    std::vector<render::Rect> out;
    for (const render::Rect& r : kOriginal) {
        out.push_back(l.place(r));
    }
    out.insert(out.begin() + 3, l.bar_button(BarButton::design));
    out.push_back(l.bar_button(BarButton::codex));
    return out;
}

ui::InputEvent press(render::Point at, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = button;
    e.pos = at;
    return e;
}

render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

// A made-up galaxy.
sim::GalaxyView galaxy() {
    sim::GalaxyView v;
    v.width = 1518;
    v.height = 1200;
    v.stars.push_back({.x = 300, .y = 300, .size = 0});
    return v;
}

// A map whose handlers write down what was asked.
struct Map {
    explicit Map(render::Size canvas, bool remake = true) {
        screen.set_canvas(canvas);
        if (remake) {
            screen.set_design_handler([this] { return note("design "); });
            screen.set_bar_buttons(
                {.shown = [this] { return on; },
                 .codex = [this] { return note("codex "); },
                 .explain =
                     [this](BarButton b) { return note(b == BarButton::design ? "about-design " : "about-codex "); }});
        }
        screen.set_fleets_handler([this] { return note("fleets "); });
        screen.set_info_handler([this] { return note("info "); });
    }
    ui::Transition note(const char* what) {
        did += what;
        return ui::Transition::stay();
    }
    std::string click(render::Point at, ui::MouseButton button = ui::MouseButton::left) {
        did.clear();
        (void)screen.handle(press(at, button));
        return did;
    }
    bool on = true;
    std::string did;
    ui::GalaxyMapScreen screen{galaxy(), ui::MapViewport::whole_galaxy(30, 3), nullptr};
};

// A sprite with every pixel drawn.
std::shared_ptr<const render::Sprite> filled(render::Size size, auto&& colour) {
    auto out = std::make_shared<render::Sprite>();
    out->size = size;
    for (std::int32_t y = 0; y < size.h; ++y) {
        out->runs.push_back({.row = y,
                             .skip_from = 0,
                             .column = 0,
                             .offset = static_cast<std::uint32_t>(out->bytes.size()),
                             .count = static_cast<std::uint32_t>(size.w)});
        for (std::int32_t x = 0; x < size.w; ++x) {
            out->bytes.push_back(static_cast<std::uint8_t>(colour(x, y)));
        }
    }
    return out;
}

}  // namespace

TEST_CASE("long bar: only windows of 16:9 and wider have it", "[ui][galaxy][map_bar]") {
    for (const render::Size canvas : {render::Size{640, 480},
                                      {768, 480},
                                      {800, 600},
                                      {1024, 768},
                                      {1280, 800},
                                      {1280, 1024},
                                      {1920, 1200},
                                      {838, 470},
                                      {1080, 1920}}) {
        CAPTURE(canvas.w, canvas.h);
        CHECK_FALSE(ui::long_bar_fits(canvas));
    }
    for (const render::Size canvas : {render::Size{852, 480},
                                      {854, 480},
                                      {960, 540},
                                      {1146, 480},
                                      {1280, 480},
                                      {1280, 720},
                                      {1706, 480},
                                      {3440, 1440}}) {
        CAPTURE(canvas.w, canvas.h);
        CHECK(ui::long_bar_fits(canvas));
    }
}

TEST_CASE("long bar: four buttons a side in the original's order, ZOOM in the middle", "[ui][galaxy][map_bar]") {
    const render::Size canvas =
        GENERATE(render::Size{840, 480}, render::Size{854, 480}, render::Size{960, 540}, render::Size{1146, 480},
                 render::Size{1280, 480}, render::Size{1720, 720}, render::Size{4096, 1080});
    CAPTURE(canvas.w, canvas.h);
    const MapLayout l = long_layout(canvas);
    const MapLayout six = MapLayout::for_canvas(canvas);
    const std::vector<render::Rect> f = fields(l);
    REQUIRE(f.size() == ui::kLongBar);
    const render::Rect zoom = l.place(ui::kZoomInButton);
    CHECK(zoom == six.place(ui::kZoomInButton));
    CHECK(l.place(ui::kZoomOutButton) == six.place(ui::kZoomOutButton));
    CHECK(l.place(ui::kTurnButton) == six.place(ui::kTurnButton));
    CHECK(l.place(ui::kGameButton) == six.place(ui::kGameButton));
    for (std::size_t k = 0; k < f.size(); ++k) {
        CAPTURE(k);
        CHECK(f[k].w >= 64);
        CHECK(f[k].y == (k < ui::kBarSide ? 434 : 435) + l.extra_rows());
        if (k > 0) {
            CHECK(f[k].x > f[k - 1].x + f[k - 1].w);
        }
        // All of one side are as wide as each other, but for a rounded column and the leaning ends.
        CHECK(std::abs(f[k].w - f[k < ui::kBarSide ? 0 : ui::kBarSide].w) <= 5);
    }
    CHECK(f[3].x + f[3].w < zoom.x);
    CHECK(f[4].x > zoom.x + zoom.w);
    CHECK(f.back().x + f.back().w < l.place(ui::kTurnButton).x);
    CHECK(f.front().x == ui::kColoniesButton.x);
    CHECK(six.bar_button(BarButton::design).empty());
}

TEST_CASE("long bar: the buttons do what their keys do, and a right click explains them", "[ui][galaxy][map_bar]") {
    Map m({1146, 480});
    REQUIRE(m.screen.long_bar());
    const MapLayout l = long_layout({1146, 480});
    const render::Point design = middle(l.bar_button(BarButton::design));
    const render::Point codex = middle(l.bar_button(BarButton::codex));
    CHECK(m.screen.bar_button_at(design) == BarButton::design);
    CHECK(m.screen.bar_button_at(codex) == BarButton::codex);
    CHECK(m.click(design) == "design ");
    CHECK(m.click(codex) == "codex ");
    CHECK(m.click(design, ui::MouseButton::right) == "about-design ");
    CHECK(m.click(codex, ui::MouseButton::right) == "about-codex ");
    CHECK(m.click(middle(l.place(ui::kFleetsButton))) == "fleets ");
    CHECK(m.click(middle(l.place(ui::kInfoButton))) == "info ");
    CHECK(m.screen.click_sound(design) == ui::ClickSound::button);
    // A box over the map gives way to them, also for the explanation.
    CHECK(m.screen.pass_for(press(design)) == ui::BoxPass::hide);
    CHECK(m.screen.pass_for(press(codex, ui::MouseButton::right)) == ui::BoxPass::hide);

    // Without a mouse: the bar is one area, the new buttons stand in it at their places.
    const ui::MarkFields marks = m.screen.mark_fields();
    const auto has = [&](const render::Rect& r) { return std::ranges::find(marks.places, r) != marks.places.end(); };
    CHECK(has(l.bar_button(BarButton::design)));
    CHECK(has(l.bar_button(BarButton::codex)));
    CHECK(std::ranges::count_if(m.screen.held_buttons(), [&](const ui::HeldButton& b) {
              return b.field == l.bar_button(BarButton::design) || b.field == l.bar_button(BarButton::codex);
          }) == 2);
}

TEST_CASE("long bar: not in Classic, not in a narrow window, not with the switch off", "[ui][galaxy][map_bar]") {
    CHECK_FALSE(ComfortFeatures::none().map_buttons);  // what Classic uses
    const render::Rect design = long_layout({1146, 480}).bar_button(BarButton::design);
    const auto six = [&](Map& m, render::Size canvas) {
        CHECK_FALSE(m.screen.long_bar());
        CHECK_FALSE(m.screen.bar_button_at(middle(design)));
        // Nothing of them for the keyboard either, not even an empty place.
        const ui::MarkFields marks = m.screen.mark_fields();
        CHECK(std::ranges::find(marks.places, design) == marks.places.end());
        CHECK(std::ranges::none_of(marks.places, [](const render::Rect& r) { return r.empty(); }));
        const MapLayout l = MapLayout::for_canvas(canvas);
        CHECK(m.click(middle(l.place(ui::kFleetsButton))) == "fleets ");
        CHECK(m.click(middle(l.place(ui::kInfoButton))) == "info ");
    };
    Map classic({1146, 480}, false);
    six(classic, {1146, 480});
    for (const render::Size canvas : {render::Size{640, 480}, {768, 480}, {1280, 800}}) {
        Map narrow(canvas);
        six(narrow, canvas);
    }
    // The switch works at once, both ways.
    Map m({1146, 480});
    ui::Surface surface;
    surface.set_width(1146);
    m.on = false;
    m.screen.draw(surface);
    six(m, {1146, 480});
    m.on = true;
    m.screen.draw(surface);
    CHECK(m.screen.long_bar());
    // The window becomes narrow and wide again.
    m.screen.set_canvas({768, 480});
    CHECK_FALSE(m.screen.long_bar());
    m.screen.set_canvas({854, 480});
    CHECK(m.screen.long_bar());
}

TEST_CASE("long bar: the help of the original's buttons follows them", "[ui][galaxy][map_bar]") {
    const render::Size canvas = GENERATE(render::Size{854, 480}, render::Size{1280, 480}, render::Size{1720, 720});
    const MapLayout l = long_layout(canvas);
    const ui::ScreenHelp help = ui::help::galaxy_map(canvas, true);
    constexpr std::array<std::size_t, ui::kPaintedBar> kRecords{293, 294, 295, 297, 298, 299};
    for (std::size_t k = 0; k < kOriginal.size(); ++k) {
        const render::Point at = middle(l.place(kOriginal.at(k)));
        CHECK(help.record_at(at) == kRecords.at(k));
        // The same for a box over the map, whose own frame starts elsewhere.
        CHECK(ui::help::map_popup(canvas, {100, 0}, {}, true).record_at({at.x - 100, at.y}) == kRecords.at(k));
    }
    CHECK(help.record_at(middle(l.place(ui::kZoomInButton))) == 300U);
    CHECK(help.record_at(middle(l.place(ui::kTurnButton))) == 296U);
    // The new ones have words of our own and no record.
    for (const BarButton b : ui::kBarButtons) {
        const render::Rect r = l.bar_button(b);
        for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
            REQUIRE_FALSE(help.record_at({x, r.y + r.h / 2}));
        }
    }
}

TEST_CASE("long bar: the words about the new buttons", "[ui][galaxy][map_bar]") {
    CHECK(ui::bar_button_tooltip(BarButton::design, "D", Language::english).starts_with("Ship design (D)\n"));
    CHECK(ui::bar_button_tooltip(BarButton::codex, "", Language::german).starts_with("Enzyklopädie\n"));
    for (const BarButton b : ui::kBarButtons) {
        for (const Language language : {Language::english, Language::german}) {
            const ui::BarButtonHelp help = ui::bar_button_help(b, "Q", language);
            CHECK_FALSE(help.title.empty());
            CHECK(help.text.find("Q") != std::string::npos);
            // The page of the settings by its name there.
            const auto page = ui::settings_page_info(ui::SettingsPage::interface_page).title.in(language);
            CHECK(help.text.find(page) != std::string::npos);
        }
    }
}

TEST_CASE("long bar: put together from the painted parts without a hole", "[ui][galaxy][map_bar]") {
    // A frame of even metal with a dark line at every joint; the button that is down is brighter.
    const auto metal = [](std::int32_t x, std::int32_t) {
        const bool joint = x == 82 || x == 158 || x == 384 || x == 460;
        return joint ? 5 : 12;
    };
    const auto frame = filled({640, 480}, metal);
    constexpr std::array<std::int32_t, ui::kPaintedBar> kFoot{4, 82, 158, 308, 384, 460};  // the buttons begin there
    std::array<std::shared_ptr<const render::Sprite>, ui::kPaintedBar> pressed;
    std::array<render::Point, ui::kPaintedBar> at;
    for (std::size_t k = 0; k < pressed.size(); ++k) {
        const std::int32_t corner = k < 3 ? 0 : 306;
        const std::int32_t own = kFoot.at(k);
        pressed.at(k) = filled({k < 3 ? 239 : 237, 52}, [=](std::int32_t x, std::int32_t y) {
            const std::int32_t column = x + corner;
            return column > own && column < own + 74 ? 15 : metal(column, y);
        });
        at.at(k) = {k < 3 ? 0 : 306, 425};
    }
    const auto parts = ui::BarParts::from(frame.get(), pressed, at);
    REQUIRE(parts);
    const std::int32_t width = GENERATE(840, 854, 960, 1146, 1280, 2560);
    CAPTURE(width);
    const ui::PixelImage bar = parts->bar(width);
    REQUIRE(bar.size == render::Size{width, ui::kBarRows});
    CHECK(std::ranges::all_of(bar.pixels, [](std::int16_t v) { return v >= 3 && v <= 12; }));
    // Six dark lines at the foot: three joints on each side of ZOOM.
    const std::int32_t foot = 474 - ui::kBarRow;
    std::vector<std::int32_t> lines;
    for (std::int32_t x = 0; x < width; ++x) {
        if (bar.at(x, foot) == 5) {
            lines.push_back(x);
        }
    }
    const ui::LongBar places{width};
    CHECK(lines == std::vector<std::int32_t>{places.left(1), places.left(2), places.left(3), places.left(5),
                                             places.left(6), places.left(7)});
    // The new words are there: ink on the plates of the two new buttons.
    for (const BarButton b : ui::kBarButtons) {
        const render::Rect r = places.field(b);
        std::int32_t dark = 0;
        for (std::int32_t y = 442 - ui::kBarRow; y < 451 - ui::kBarRow; ++y) {
            for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                dark += bar.at(x, y) < 6 ? 1 : 0;
            }
        }
        CHECK(dark > 20);
    }
    // A button that is down: only its own plate is that of the pressed picture.
    for (std::size_t k = 0; k < ui::kLongBar; ++k) {
        const ui::PixelImage down = parts->bar(width, k);
        for (std::size_t other = 0; other < ui::kLongBar; ++other) {
            const std::int32_t x = (places.left(other) + places.right(other)) / 2;
            CAPTURE(k, other);
            CHECK(down.at(x, foot) == (k == other ? 15 : 12));
        }
    }
    // Pictures that are missing or have another size: no long bar.
    CHECK_FALSE(ui::BarParts::from(nullptr, pressed, at));
    CHECK_FALSE(ui::BarParts::from(filled({320, 200}, metal).get(), pressed, at));
    pressed[4].reset();
    CHECK_FALSE(ui::BarParts::from(frame.get(), pressed, at));
}

namespace {

// The long bar of an even frame whose pixels `colour` gives, with the same picture for every button held down.
std::shared_ptr<const ui::BarParts> parts_of(auto&& colour) {
    std::array<std::shared_ptr<const render::Sprite>, ui::kPaintedBar> pressed;
    std::array<render::Point, ui::kPaintedBar> at;
    for (std::size_t k = 0; k < pressed.size(); ++k) {
        at.at(k) = {k < 3 ? 0 : 306, 425};
        pressed.at(k) = filled({k < 3 ? 239 : 237, 52}, [&, k](std::int32_t x, std::int32_t y) {
            return colour(x + at.at(k).x, y + at.at(k).y);
        });
    }
    return ui::BarParts::from(filled({640, 480}, colour).get(), pressed, at);
}

// The rows from the first to the last of every dark figure in `area`, figures joined over corners.
std::vector<std::int32_t> heights_of_figures(const ui::PixelImage& bar, render::Rect area) {
    ui::PixelImage left = ui::cropped(bar, area);
    const auto dark = [&](std::int32_t x, std::int32_t y) { return left.at(x, y) >= 0 && left.at(x, y) <= 12; };
    std::vector<std::int32_t> out;
    for (std::int32_t x = 0; x < area.w; ++x) {
        for (std::int32_t y = 0; y < area.h; ++y) {
            if (!dark(x, y)) {
                continue;
            }
            std::vector<render::Point> open{{x, y}};
            left.set(x, y, 20);
            std::int32_t top = y;
            std::int32_t foot = y;
            while (!open.empty()) {
                const render::Point p = open.back();
                open.pop_back();
                top = std::min(top, p.y);
                foot = std::max(foot, p.y);
                for (std::int32_t n = 0; n < 9; ++n) {
                    const render::Point q{p.x + n % 3 - 1, p.y + n / 3 - 1};
                    if (dark(q.x, q.y)) {
                        left.set(q.x, q.y, 20);
                        open.push_back(q);
                    }
                }
            }
            out.push_back(foot - top + 1);
        }
    }
    return out;
}

}  // namespace

TEST_CASE("long bar: the ribs run evenly from joint to joint, whatever the painted ones do", "[ui][galaxy][map_bar]") {
    // Ribs about as far apart as the painted ones, dark on every fifth column, and in each button one that is far too
    // bright and one too wide.
    const auto ribs = [](std::int32_t x, std::int32_t) {
        const std::int32_t in_button = (x < 300 ? x - 4 : x - 308) % 76;
        return in_button == 40 ? 28 : in_button >= 50 && in_button < 53 ? 4 : 12 + 3 * (x % 5 != 0);
    };
    const auto parts = parts_of(ribs);
    REQUIRE(parts);
    const std::int32_t width = GENERATE(840, 854, 960, 1146, 1280, 1706);
    CAPTURE(width);
    const ui::PixelImage bar = parts->bar(width);
    const ui::LongBar places{width};
    for (std::size_t k = 0; k < ui::kLongBar; ++k) {
        for (const std::int32_t row : {456, 462, 470}) {
            CAPTURE(k, row);
            for (std::int32_t x = places.left(k) + 14; x < places.right(k) - 12; ++x) {
                CAPTURE(x);
                const std::int32_t v = bar.at(x, row - ui::kBarRow);
                CHECK(v >= 9);
                CHECK(v <= 18);
            }
        }
    }
}

TEST_CASE("long bar: every letter of the words is whole and stands by itself", "[ui][galaxy][map_bar]") {
    const auto parts = parts_of([](std::int32_t, std::int32_t) { return 24; });
    REQUIRE(parts);
    const std::int32_t width = GENERATE(840, 854, 960, 1146, 1280, 1706);
    constexpr std::array<std::size_t, ui::kLongBar> kLetters{8, 7, 6, 6, 7, 5, 4, 5};
    const ui::LongBar places{width};
    for (std::size_t held = 0; held <= ui::kLongBar; ++held) {
        const bool any = held < ui::kLongBar;
        const ui::PixelImage bar = parts->bar(width, any ? std::optional(held) : std::nullopt);
        for (std::size_t k = 0; k < ui::kLongBar; ++k) {
            CAPTURE(width, held, k);
            const std::int32_t top = 441 - ui::kBarRow + (held == k ? 7 : 0);
            const std::vector<std::int32_t> found =
                heights_of_figures(bar, {places.left(k), top, places.right(k) - places.left(k), 11});
            CHECK(found == std::vector<std::int32_t>(kLetters.at(k), 9));
        }
    }
}

TEST_CASE("the Z of ZOOM is whole in the Remake, and nothing else of the frame changes", "[ui][galaxy][map_bar]") {
    const auto metal = [](std::int32_t, std::int32_t) { return 14; };
    const render::Rect z{250, 445, 8, 8};  // without the column before it, which is wiped
    const auto look = [&](const render::Sprite& mended) {
        const ui::PixelImage after = ui::to_pixels(mended);
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                if (!z.contains({x, y})) {
                    REQUIRE(after.at(x, y) == 14);
                }
            }
        }
        // Head and foot are alike and dark over their whole length.
        for (std::int32_t x = z.x; x < z.x + z.w; ++x) {
            CHECK(after.at(x, 446) == 3);
            CHECK(after.at(x, 451) == 3);
            CHECK(after.at(x, 445) == after.at(x, 452));
        }
    };
    const auto frame = filled({640, 480}, metal);
    look(ui::with_whole_z(*frame));
    render::Sprite raw;
    raw.size = {640, 480};
    raw.coding = render::Sprite::Coding::raw;
    raw.bytes.assign(std::size_t{640} * 480, 14);
    look(ui::with_whole_z(raw));
    const auto small = filled({320, 200}, metal);
    CHECK(ui::with_whole_z(*small).bytes == small->bytes);

    // On the map: the Remake has it at the original's size, too; Classic draws the picture as it is.
    auto art = std::make_shared<ui::GalaxyMapArt>();
    art->frame = frame;
    const auto dot = [&](bool remake) {
        ui::GalaxyMapScreen map{galaxy(), ui::MapViewport::whole_galaxy(30, 3), art};
        if (remake) {
            map.set_bar_buttons({.shown = [] { return true; }});
        }
        ui::Surface surface;
        map.draw(surface);
        return surface.pixels().at({z.x, 451});
    };
    CHECK(dot(true) == 3);
    CHECK(dot(false) == 14);
    CHECK(art->frame == frame);
}
