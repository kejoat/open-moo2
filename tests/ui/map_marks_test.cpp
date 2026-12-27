// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Marked names and icons, the marks at a star and the map that goes on under a box (docs/re/galaxy-map.md, #254).
#include "openmoo2/ui/map_marks.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <vector>

#include "galaxy_fixture.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// A named star and a small view of such stars.
sim::StarSight star_at(std::uint16_t x, std::uint16_t y, std::string name, sim::NameTone tone,
                       std::uint8_t colour = 0xFF) {
    return {.x = x,
            .y = y,
            .size = 2,
            .spectral = sim::StarClass::white,
            .name = std::move(name),
            .name_tone = tone,
            .owner_colour = colour,
            .explored = true};
}

sim::GalaxyView small_view(std::vector<sim::StarSight> stars) {
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    view.stars = std::move(stars);
    return view;
}

// A box over the map that keeps it going (or not).
class Box final : public ui::Screen {
public:
    Box(std::optional<LiveBox> live, bool disables, int* pressed = nullptr)
        : live_(live), disables_(disables), pressed_(pressed) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] std::optional<LiveBox> live_box() const override { return live_; }
    [[nodiscard]] bool takes_beside(render::Point at) const override {
        return render::Rect{400, 100, 50, 20}.contains(at);  // its strip
    }
    [[nodiscard]] bool disables_map() const noexcept override { return disables_; }
    [[nodiscard]] ui::ClickSound click_sound(render::Point /*at*/) const override { return ui::ClickSound::field; }
    ui::Transition handle(const ui::InputEvent& event) override {
        if (pressed_ != nullptr && event.type == ui::InputEvent::Type::mouse_down) {
            ++*pressed_;
        }
        return event.type == ui::InputEvent::Type::key_down
                   ? ui::Transition::replace(std::make_unique<Box>(std::nullopt, false))
                   : ui::Transition::stay();
    }
    void draw(ui::Surface& /*surface*/) override {}

private:
    std::optional<LiveBox> live_;
    bool disables_;
    int* pressed_;  // counts the presses it gets
};

// The screen below: counts what it is told.
class Below final : public ui::Screen {
public:
    struct Seen {
        int ticks = 0;
        std::optional<render::Point> pointer{};
        std::optional<std::size_t> star{};
        bool disabled = false;
    };
    explicit Below(Seen& seen) : seen_(&seen) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "below"; }
    [[nodiscard]] ui::ClickSound click_sound(render::Point at) const override {
        return at.x < 300 ? ui::ClickSound::none : ui::ClickSound::button;
    }
    [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override { return {{.field = {380, 90, 100, 100}}}; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void tick_below(std::optional<render::Point> pointer) override {
        ++seen_->ticks;
        seen_->pointer = pointer;
        seen_->star = box_above() ? box_above()->star : std::nullopt;
    }
    void draw(ui::Surface& /*surface*/) override { seen_->disabled = disabled_by_box(); }

private:
    Seen* seen_;
};

}  // namespace

TEST_CASE("map marks: a star or fleet pointed out is marked like under the pointer, until it ends", "[ui][galaxy]") {
    ui::GalaxyMapScreen map(
        small_view({star_at(100, 100, "A", sim::NameTone::owner, 0), star_at(300, 300, "B", sim::NameTone::owner, 0)}),
        ui::MapViewport::whole_galaxy(15, 1), nullptr);
    ui::InputEvent away;
    away.type = ui::InputEvent::Type::mouse_move;
    away.pos = {600, 470};
    (void)map.handle(away);
    (void)map.tick();
    CHECK_FALSE(map.viewport().marks.hover_star);
    map.point_out(1, std::nullopt);
    (void)map.tick();
    CHECK(map.viewport().marks.hover_star == 1U);
    // The pointer comes first.
    away.pos = map.viewport().to_screen(100, 100);
    (void)map.handle(away);
    (void)map.tick();
    CHECK(map.viewport().marks.hover_star == 0U);
    away.pos = {600, 470};
    (void)map.handle(away);
    map.point_out(std::nullopt, std::nullopt);
    (void)map.tick();
    CHECK_FALSE(map.viewport().marks.hover_star);
}

TEST_CASE("map marks: the brightness of a marked name goes up and down with every name drawn", "[ui][galaxy]") {
    ui::MapMarks marks;
    std::vector<int> names;
    for (int i = 0; i < 9; ++i) {
        names.push_back(marks.take_name(false).name);
    }
    CHECK(names == std::vector<int>{0, 1, 2, 3, 2, 1, 0, -1, 0});
    CHECK(marks.glow == 0);  // only names in several colours move the second counter
    ui::MapMarks shared;
    std::vector<int> glows;
    for (int i = 0; i < 7; ++i) {
        glows.push_back(shared.take_name(true).glow);
    }
    CHECK(glows == std::vector<int>{0, 1, 2, 3, 2, 1, 0});
}

TEST_CASE("map marks: an unmarked icon of the same picture holds a marked one at its second frame", "[ui][galaxy]") {
    sim::GalaxyView view = small_view({star_at(150, 150, "A", sim::NameTone::plain)});
    view.fleets.push_back({.picture = 1, .star = 0});
    view.fleets.push_back({.picture = 2, .star = 0});
    view.fleets.push_back({.picture = 2, .star = 0});
    ui::MapMarks marks;
    marks.hover_fleet = 0;
    for (int i = 0; i < 5; ++i) {
        marks.pass(view, std::nullopt);
    }
    CHECK(marks.icon_frame[1] == 6);  // alone: one frame with every pass, from frame 1
    marks = {};
    marks.hover_fleet = 1;
    for (int i = 0; i < 5; ++i) {
        marks.pass(view, std::nullopt);
    }
    CHECK(marks.icon_frame[2] == 2);  // the other one sets it back each time
    CHECK(marks.take_icon(2, false) == 0);
    CHECK(marks.take_icon(2, true) == 1);
    CHECK(marks.take_icon(200, true) == 0);  // no such picture
}

TEST_CASE("map marks: a pass counts the trip line's star, the pointer's and the box's, hidden names not",
          "[ui][galaxy]") {
    const sim::GalaxyView view =
        small_view({star_at(150, 150, "A", sim::NameTone::plain), star_at(300, 300, "B", sim::NameTone::hidden)});
    ui::MapMarks marks;
    marks.hover_star = 0;
    marks.pass(view, 0);
    CHECK(marks.name == 2);
    marks.hover_star = 1;
    marks.pass(view, std::nullopt);
    CHECK(marks.name == 2);
    marks.box_star = 0;
    marks.pass(view, std::nullopt);
    CHECK(marks.name == 3);
}

TEST_CASE("galaxy map: names of outposts, of promised stars and of marked stars", "[ui][galaxy]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-marks"));
    ui::Assets assets(files);
    // The letter A: slot 0 at (0,0), slot 1 at (2,0). Scale 15, step 1, size 2: top-left = (screen x - 1, y + 9).
    sim::GalaxyView view = small_view({star_at(300, 300, "A", sim::NameTone::owner, 0),  // screen (221, 221)
                                       star_at(150, 300, "A", sim::NameTone::plain),     // screen (121, 221)
                                       star_at(450, 300, "A", sim::NameTone::owner, 1)});
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    const auto drawn = [&](const ui::MapViewport& viewport) {
        auto s = std::make_unique<ui::Surface>();
        ui::draw_galaxy_map(*s, **art, view, viewport);
        return s;
    };
    ui::MapViewport viewport = ui::MapViewport::whole_galaxy(15, 1);
    CHECK(drawn(viewport)->pixels().at({222, 230}) == 79);
    CHECK(drawn(viewport)->pixels().at({122, 230}) == 12);

    viewport.marks.hover_star = 0;
    viewport.marks.name = 2;
    CHECK(drawn(viewport)->pixels().at({222, 230}) == 82);  // 79 + 2 * 3 / 2
    CHECK(drawn(viewport)->pixels().at({222, 230}) == 82);  // drawing again moves nothing
    viewport.marks.hover_star = 1;
    CHECK(drawn(viewport)->pixels().at({122, 230}) == 15);  // 12 + 2 * 9 / 5
    viewport.marks = {};

    view.stars[0].promised_to_colour = 4;  // a line of two rows below the 8 x 8 letters
    const auto promised = drawn(viewport);
    std::vector<int> column;
    for (std::int32_t y = 231; y < 250; ++y) {
        const std::uint8_t c = promised->pixels().at({219, y});
        if (c == 0x86 || c == 0x87) {
            column.push_back(c);
        }
    }
    CHECK(column == std::vector<int>{0x86, 0x87});
}

TEST_CASE("galaxy map: a name shared by two empires has columns of both colours and no outline", "[ui][galaxy]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-shared-name"));
    ui::Assets assets(files);
    sim::GalaxyView view = small_view({star_at(300, 300, "AA", sim::NameTone::owner, 0)});
    view.stars[0].shares = {{.colour = 0, .colonies = 1}, {.colour = 1, .colonies = 1}};
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    ui::Surface s;
    ui::draw_galaxy_map(s, **art, view, ui::MapViewport::whole_galaxy(15, 1));
    // "AA": width 8, left = 221 + 1 - 4 = 218; the second letter starts at 222, where the second half does.
    CHECK(s.pixels().at({218, 230}) == 74);
    CHECK(s.pixels().at({220, 230}) == 79);
    CHECK(s.pixels().at({222, 230}) == 99);
    CHECK(s.pixels().at({224, 230}) == 104);
    CHECK(s.pixels().at({217, 229}) == 0);
}

// The outermost stars of a wide galaxy stand near the border, so a shared name moves in there as any other (#1683).
TEST_CASE("galaxy map: a shared name is whole at both sides of a wide galaxy, and as ever in any other",
          "[ui][galaxy][wide]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-shared-border"));
    ui::Assets assets(files);
    const std::string name(12, 'A');  // 48 pixels wide
    sim::GalaxyView view =
        small_view({star_at(4, 300, name, sim::NameTone::owner, 0), star_at(380, 300, name, sim::NameTone::owner, 0),
                    star_at(755, 300, name, sim::NameTone::owner, 0)});
    for (sim::StarSight& s : view.stars) {
        s.shares = {{.colour = 0, .colonies = 1}, {.colour = 1, .colonies = 1}};
    }
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    for (const bool wide : {false, true}) {
        CAPTURE(wide);
        view.height = wide ? 400 : 600;
        ui::Surface s;
        ui::draw_galaxy_map(s, **art, view, ui::MapViewport::whole_galaxy(15, 1));
        // The pixels in the colours of the two empires, below a star.
        const auto letters = [&s](std::int32_t from, std::int32_t to) {
            int count = 0;
            for (std::int32_t y = 226; y < 245; ++y) {
                for (std::int32_t x = from; x <= to; ++x) {
                    const std::uint8_t c = s.pixels().at({x, y});
                    count += c == 74 || c == 79 || c == 99 || c == 104 ? 1 : 0;
                }
            }
            return count;
        };
        const int whole = letters(200, 350);
        CHECK(whole > 0);
        CHECK((letters(0, 120) == whole) == wide);
        CHECK((letters(430, 639) == whole) == wide);
    }
}

TEST_CASE("galaxy map: the fleet panel's line starts at the icon's centre without any fleet under way (#254)",
          "[ui][galaxy][fleets]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-trip-line"));
    ui::Assets assets(files);
    sim::GalaxyView view = small_view({star_at(150, 150, "A", sim::NameTone::plain)});
    view.fleets.push_back(
        {.owner = 0, .picture = 0, .spot = sim::FleetSpot::star_primary, .star = 0, .x = 150, .y = 150});
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    for (const auto& anchor : (*art)->line_anchors) {
        CHECK(anchor != nullptr);
    }
}

TEST_CASE("screen stack: a live box keeps the screen below going and shows it the pointer beside the box", "[ui]") {
    Below::Seen seen;
    ui::ScreenStack stack;
    stack.push(std::make_unique<Below>(seen));
    stack.push(std::make_unique<Box>(ui::Screen::LiveBox{.box = {100, 100, 50, 50}, .star = 7}, false));
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    move.pos = {10, 20};
    stack.handle(move);
    stack.tick();
    CHECK(seen.ticks == 1);
    CHECK(seen.pointer == render::Point{10, 20});
    CHECK(seen.star == 7);
    move.pos = {120, 120};  // on the box
    stack.handle(move);
    stack.tick();
    CHECK(seen.ticks == 2);
    CHECK_FALSE(seen.pointer.has_value());
    ui::Surface s;
    stack.draw(s);
    CHECK_FALSE(seen.disabled);
}

TEST_CASE("screen stack: under any other box the screen below stands still and hears whether it is disabled", "[ui]") {
    Below::Seen seen;
    ui::ScreenStack stack;
    stack.push(std::make_unique<Below>(seen));
    stack.push(std::make_unique<Box>(std::nullopt, true));
    stack.tick();
    CHECK(seen.ticks == 0);
    ui::Surface s;
    stack.draw(s);
    CHECK(seen.disabled);
    // A message that answers this box stands over the same picture of the map (#254).
    ui::InputEvent key;
    key.type = ui::InputEvent::Type::key_down;
    stack.handle(key);
    stack.draw(s);
    CHECK(seen.disabled);
    stack.handle(key);
    stack.draw(s);
    CHECK(seen.disabled);
}

// The original's table of fields holds the map's own buttons with their own sounds while a box is open (#1419).
TEST_CASE("map box: beside a live box a click sounds like the screen below, under any other box like the box",
          "[ui][galaxy]") {
    Below::Seen seen;
    int pressed = 0;
    ui::ScreenStack live;
    live.push(std::make_unique<Below>(seen));
    live.push(std::make_unique<Box>(Box::LiveBox{.box = {100, 100, 50, 50}}, false, &pressed));
    CHECK(live.click_sound({120, 120}) == ui::ClickSound::field);
    CHECK(live.click_sound({400, 400}) == ui::ClickSound::button);
    CHECK(live.click_sound({20, 20}) == ui::ClickSound::none);
    // The strip of the box lies outside of it, but the click there is its own (#1559).
    CHECK(live.click_sound({410, 110}) == ui::ClickSound::field);
    // The press goes to it at once: a button of the screen below, on which the strip lies, does not hold it back.
    ui::InputEvent press;
    press.type = ui::InputEvent::Type::mouse_down;
    press.button = ui::MouseButton::left;
    press.pos = {410, 110};
    live.handle(press);
    CHECK(pressed == 1);
    ui::ScreenStack still;
    still.push(std::make_unique<Below>(seen));
    still.push(std::make_unique<Box>(std::nullopt, false));
    CHECK(still.click_sound({400, 400}) == ui::ClickSound::field);
}
