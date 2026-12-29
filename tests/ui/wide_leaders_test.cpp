// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The leaders screen on a canvas wider than the original's 640 columns (#164): wider rows, more columns of ships, every
// click area where its part is drawn, and 640 columns are the original. Synthetic data only.
#include "openmoo2/ui/wide_leaders.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "click_parts.hpp"
#include "held_walk.hpp"
#include "key_walk.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/map_names.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "width_change.hpp"

using namespace openmoo2;

namespace {

// Canvas widths, and the colours that mark each part of the made-up art.
constexpr std::array<std::int32_t, 5> kWidths{640, 854, 960, 1120, 1280};
constexpr std::uint8_t kPortrait = 201, kShipTab = 202, kColonyTab = 203, kDullHire = 204, kShip = 205, kThumb = 206,
                       kStar = 207, kShipTabOn = 208, kColonyTabOn = 209;

// A one-colour picture and the art of the screen.
std::shared_ptr<render::Sprite> block(std::int32_t w, std::int32_t h, std::uint8_t colour) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(w * h), colour);
    return s;
}

// Every column has a colour of its own in turn: 1 + x % 190.
std::shared_ptr<const render::Sprite> striped(std::int32_t w, std::int32_t h) {
    auto s = block(w, h, 0);
    for (std::int32_t i = 0; i < w * h; ++i) {
        s->bytes[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(1 + i % w % 190);
    }
    return s;
}

std::shared_ptr<const ui::LeadersArt> art() {
    auto a = std::make_shared<ui::LeadersArt>();
    a->background = striped(640, 480);
    a->fleet_box = striped(330, 189);
    a->colony_box = striped(329, 189);
    a->hire_bar = block(237, 30, 199);
    a->ship_tab = {block(140, 23, kShipTab), block(140, 23, kShipTabOn)};
    a->colony_tab = {block(150, 23, kColonyTab), block(150, 23, kColonyTabOn)};
    a->prev = block(35, 21, 1);
    a->next = block(35, 21, 1);
    a->return_button = block(80, 27, 1);
    a->scroll_up = block(10, 19, 1);
    a->scroll_down = block(11, 21, 1);
    a->dull_hire = block(74, 27, kDullHire);
    a->thumb = block(1, 124, kThumb);
    for (auto& star : a->map_stars) {
        star = block(5, 5, kStar);
    }
    auto fleets = std::make_shared<ui::FleetsArt>();
    for (auto& picture : fleets->small_icons) {
        picture[0] = block(10, 9, 200);
    }
    fleets->ships[0] = block(11, 11, kShip);
    a->fleets = fleets;
    return a;
}

// Two officers and three colony leaders, three stars, one own fleet of `ships` warships.
sim::LeadersView view_of(std::size_t ships) {
    sim::LeadersView v;
    v.viewer = 1;
    v.map_scale = 15;
    for (std::size_t kind = 0; kind < 2; ++kind) {
        for (std::size_t i = 0; i < 2 + kind; ++i) {
            sim::LeaderRow row;
            row.record = static_cast<std::uint8_t>(10 * kind + i);
            v.rows[kind].push_back(row);
        }
    }
    for (std::int32_t k = 0; k < 3; ++k) {
        sim::LeadersStar star;
        star.map.x = static_cast<std::uint16_t>(100 + 200 * k);
        star.map.y = 200;
        v.stars.push_back(star);
        v.fleets.stars.push_back(star.map);
    }
    v.has_colony = {true, false, true};
    v.capital_star = 0;
    v.fleets.viewer = 1;
    v.fleets.map_scale = 15;
    v.fleets.star_facts.resize(3);
    sim::FleetSight f;
    f.owner = 1;
    f.picture = 1;
    f.spot = sim::FleetSpot::star_primary;
    f.star = 0;
    v.fleets.icons = {f};
    v.fleets.ships.resize(1);
    for (std::size_t i = 0; i < ships; ++i) {
        sim::FleetsShip s;
        s.slot = static_cast<std::uint16_t>(10 + i);
        v.fleets.ships[0].push_back(s);
    }
    return v;
}

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    return e;
}
// Input events for the screen under test.
ui::InputEvent move(render::Point at) {
    return mouse(ui::InputEvent::Type::mouse_move, at);
}
ui::InputEvent press(render::Point at) {
    return mouse(ui::InputEvent::Type::mouse_down, at);
}

// Pressed and let go: the buttons act on the release (docs/re/input-fields.md).
void click(ui::ScreenStack& stack, const ui::InputEvent& down) {
    stack.handle(down);
    ui::InputEvent up = down;
    up.type = ui::InputEvent::Type::mouse_up;
    stack.handle(up);
}

// The leftmost pixel of a colour in a row.
std::optional<std::int32_t> first_of(const ui::Surface& s, std::int32_t y, std::uint8_t colour) {
    for (std::int32_t x = 0; x < s.width(); ++x) {
        if (s.pixels().at({x, y}) == colour) {
            return x;
        }
    }
    return std::nullopt;
}

}  // namespace

TEST_CASE("wide leaders: 640 columns are the original's layout", "[ui][leaders][wide]") {
    const auto l = ui::LeadersLayout::for_width(640);
    CHECK(l == ui::LeadersLayout{});
    CHECK(l.ships() == 15);
    CHECK(l.cell_at(0) == ui::kLeaderGridAt);
    CHECK(l.cell_at(14) == render::Point{ui::kLeaderGridAt.x + 4 * 62, ui::kLeaderGridAt.y + 2 * 60});
    CHECK(l.map().box == ui::kLeaderMapBox);
    const std::array<int, 4> skills{1, 0, 3, 2};
    for (const bool ship_page : {false, true}) {
        for (const std::size_t ships : {0U, 4U, 15U}) {
            CHECK(l.help(ship_page, skills, ships).areas == ui::help::leaders(ship_page, skills, ships).areas);
        }
    }
    CHECK(ui::LeadersLayout::for_width(200).width == 640);
    CHECK(ui::LeadersLayout::for_width(855).width == 854);
}

TEST_CASE("wide leaders: wider rows, more ships, and the picture fills every width", "[ui][leaders][wide]") {
    CHECK(ui::LeadersLayout::for_width(854).columns == 7);
    CHECK(ui::LeadersLayout::for_width(960).columns == 9);
    CHECK(ui::LeadersLayout::for_width(1280).columns == 14);
    for (std::int32_t width = 640; width <= 1280; width += 2) {
        CAPTURE(width);
        const auto l = ui::LeadersLayout::for_width(width);
        CHECK(l.rows_growth == l.extra() - (l.columns - 5) * 62);
        CHECK(l.rows_growth >= std::min(l.extra(), 60));
        CHECK(l.rows_growth < 122);
        for (std::size_t page = 0; page < 2; ++page) {
            std::int32_t next = 0;
            for (const ui::PictureBand& band : l.bands(page)) {
                REQUIRE(band.top == next);
                next = band.bottom;
                std::int32_t at = 0;
                for (const ui::ColumnInsert& i : band.inserts) {
                    REQUIRE(i.at >= at);
                    REQUIRE(i.count >= 0);
                    REQUIRE(i.length >= 1);
                    REQUIRE(i.from >= 0);
                    REQUIRE(i.from + i.length <= 640);
                    at = i.at;
                }
                REQUIRE(ui::inserted_columns(band.inserts).size() == static_cast<std::size_t>(width));
            }
            REQUIRE(next == 480);
        }
    }
}

TEST_CASE("wide leaders: the ship page is clicked where it is drawn", "[ui][leaders][wide]") {
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        auto owned = std::make_unique<ui::LeadersScreen>(view_of(100), art());
        ui::LeadersScreen& screen = *owned;
        ui::ScreenStack stack;
        stack.set_canvas_width(width);
        stack.push(std::move(owned));
        ui::Surface s;
        stack.draw(s);
        REQUIRE(s.width() == width);
        const ui::LeadersLayout& l = screen.layout();
        REQUIRE(l.width == width);
        const std::int32_t dx = width - 640;

        // The tabs: the ship officers' one is at the end of the wider row.
        const auto tab = first_of(s, 20, kShipTab);
        REQUIRE(tab == ui::kLeaderShipTabAt.x + l.rows_growth);
        click(stack, press({*tab + 5, 20}));
        CHECK(screen.state().page == 0);
        stack.draw(s);
        CHECK(first_of(s, 20, kShipTabOn) == *tab);
        CHECK(first_of(s, 450, kDullHire) == ui::kLeaderHireAt.x + l.rows_growth);

        // A leader is scanned up to the row's end.
        stack.handle(move({296 + l.rows_growth, 60}));
        CHECK(screen.state().hover == 0);
        stack.handle(move({299 + l.rows_growth, 60}));
        CHECK(screen.state().hover == -1);

        for (std::int32_t cell = 0; cell < l.ships(); ++cell) {
            const render::Point at = l.cell_at(cell);
            CHECK(s.pixels().at({at.x + 29, at.y + 30}) == kShip);
            stack.handle(move({at.x + 5, at.y + 5}));
            CHECK(screen.state().hover_ship == cell);
        }
        CHECK(l.cell_at(l.columns - 1).x + 57 < ui::kLeaderScrollBar.x + dx);
        CHECK(first_of(s, 100, kThumb) == ui::kLeaderScrollBar.x + dx);
        click(stack, press({ui::kLeaderScrollDownAt.x + dx + 3, ui::kLeaderScrollDownAt.y + 5}));
        CHECK(screen.state().first_row == 1);
        stack.handle(move({l.cell_at(0).x + 5, l.cell_at(0).y + 5}));
        CHECK(screen.state().hover_ship == l.columns);
        click(stack, press({ui::kLeaderScrollUpAt.x + dx + 3, ui::kLeaderScrollUpAt.y + 5}));
        CHECK(screen.state().first_row == 0);
        stack.handle(press({ui::kLeaderBarField.x + dx + 5, 166}));
        const std::int32_t end = screen.state().first_row;
        CHECK(end == l.rows_of(100) - 3);
        stack.handle(move({ui::kLeaderBarField.x + dx + 5, 45}));
        CHECK(screen.state().first_row == 0);

        if (width > 640) {
            click(stack, press({ui::kLeaderReturnAt.x + 45, 450}));  // where RETURN was
            CHECK(stack.size() == 1);
        }
        click(stack, press({ui::kLeaderReturnAt.x + dx + 5, 450}));
        CHECK(stack.empty());
    }
}

TEST_CASE("wide leaders: the stars and the arrows of the colony page", "[ui][leaders][wide]") {
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        ui::LeadersScreen screen(view_of(3), art());
        openmoo2::test::walk_held(screen);
        screen.set_canvas_width(width);
        const ui::LeadersLayout& l = screen.layout();
        ui::Surface s;
        s.set_width(width);
        screen.draw(s);
        const render::Point third = ui::leaders_star_at(view_of(3), 2, l);
        CHECK(s.pixels().at(third) == kStar);
        // The map reaches over the whole box: the stars go apart from left to right, never up or down.
        const render::Rect box = l.map().box;
        CHECK(box.x == ui::kLeaderMapBox.x + l.rows_growth);
        CHECK(box.x + box.w == ui::kLeaderMapBox.x + ui::kLeaderMapBox.w + l.right());
        CHECK(third.y == ui::leaders_star_at(view_of(3), 2).y);
        const std::int32_t whole = (third.x - box.x) * ui::kLeaderMapBox.w;
        const std::int32_t narrow = (ui::leaders_star_at(view_of(3), 2).x - ui::kLeaderMapBox.x) * box.w;
        CHECK(std::abs(whole - narrow) <= 2 * box.w);
        screen.handle(press(third));
        CHECK(screen.state().star == 2);
        CHECK(screen.state().chosen == 2);
        screen.handle(press({ui::kLeaderNextAt.x + width - 640 + 5, ui::kLeaderNextAt.y + 5}));
        CHECK(screen.state().star == 0);
        screen.handle(press({ui::kLeaderPrevAt.x + l.rows_growth + 5, ui::kLeaderPrevAt.y + 5}));
        CHECK(screen.state().star == 2);
    }
}

TEST_CASE("wide leaders: the portraits show through the holes of the background", "[ui][leaders][wide]") {
    auto a = std::make_shared<ui::LeadersArt>(*art());
    for (std::uint8_t record = 10; record < 13; ++record) {
        a->portraits[record] = block(73, 88, kPortrait);
    }
    // A background of rows coded as a plain picture has no holes: the frame covers the portrait at every width.
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        ui::LeadersScreen screen(view_of(3), a);
        screen.set_canvas_width(width);
        ui::Surface s;
        s.set_width(width);
        screen.draw(s);
        CHECK(s.pixels().at({50, 80}) == 1 + 50);
        auto open = std::make_shared<ui::LeadersArt>(*a);
        open->background = block(640, 480, 0);  // colour 0 is see-through
        ui::LeadersScreen seen(view_of(3), open);
        seen.set_canvas_width(width);
        seen.draw(s);
        CHECK(s.pixels().at({50, 80}) == kPortrait);
    }
}

TEST_CASE("wide leaders: the help areas move with what they explain", "[ui][leaders][wide]") {
    const std::array<int, 4> skills{1, 1, 1, 1};
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        const auto l = ui::LeadersLayout::for_width(width);
        const std::int32_t dx = width - 640;
        const std::int32_t left = l.rows_growth;
        for (const bool ship_page : {false, true}) {
            const ui::ScreenHelp help = l.help(ship_page, skills, 3);
            const auto record = [&](std::int32_t x, std::int32_t y) { return help.record_at({x, y}); };
            CHECK(record(50, 20) == 313);
            CHECK(record(160 + left, 20) == 314);
            CHECK(record(295 + left, 130) == (ship_page ? 328 : 316));
            CHECK(record(330 + left, 215) == (ship_page ? 330 : 319));
            CHECK(record(466 + l.middle(), 215) == (ship_page ? 329 : 318));
            CHECK(record(310 + left, 30) == (ship_page ? std::nullopt : std::optional<std::size_t>{315}));
            // Beside the display stands the list of posts, which the original's help does not know.
            if (!ship_page && l.posts_box().w > 0) {
                CHECK(record(l.posts_box().x + 5, 100) == std::nullopt);
            }
            CHECK(record(572 + dx, 215) == (ship_page ? 331 : 320));
            CHECK(record(310 + left, 300) == (ship_page ? 332 : 321));
            CHECK(record(620 + dx, 300) == (ship_page ? 332 : 321));
            CHECK(record(466 + l.middle(), 420) == 322);
            CHECK(record(310 + left, 450) == 323);
            CHECK(record(390 + left, 450) == 324);
            CHECK(record(475 + left, 450) == 325);
            CHECK(record(560 + dx, 450) == 326);
        }
        const ui::ScreenHelp ship_page = l.help(true, skills, 3);
        CHECK(ship_page.record_at({616 + dx, 30}) == 334);
        CHECK(ship_page.record_at({616 + dx, 100}) == 335);
        for (std::int32_t cell = 0; cell < l.ships(); ++cell) {
            const render::Point at = l.cell_at(cell);
            CHECK(ship_page.record_at({at.x + 28, at.y + 28}) ==
                  (cell < 3 ? std::nullopt : std::optional<std::size_t>{333}));
        }
    }
}

namespace {

// A view with `posts` own stars in a row, a leader at the third one and one on the way to the first.
sim::LeadersView view_with_posts(std::size_t posts) {
    sim::LeadersView v = view_of(30);
    v.stars.clear();
    v.fleets.stars.clear();
    v.fleets.star_facts.clear();
    v.has_colony.assign(posts, true);
    for (std::size_t i = 0; i < posts; ++i) {
        sim::LeadersStar star;
        star.map.x = static_cast<std::uint16_t>(20 + 700 * i / posts);
        star.map.y = static_cast<std::uint16_t>(40 + 90 * (i % 4));
        star.map.name = "S" + std::string(1, static_cast<char>('z' - i % 26));
        v.stars.push_back(star);
        v.fleets.stars.push_back(star.map);
    }
    v.fleets.star_facts.resize(posts);
    v.stars[2].leader = "There";
    v.stars[0].leader = "Coming";
    v.stars[0].leader_eta = 3;
    v.rows[1][0].status = 1;
    v.rows[1][0].place_index = 2;
    return v;
}

// A screen on a canvas with the Remake's extras, which a test changes like the settings.
struct Extras {
    ui::LeadersExtras now{.names = true, .card = true, .keys = true};
    std::unique_ptr<ui::LeadersScreen> screen;

    Extras(sim::LeadersView view, std::int32_t width) {
        screen = std::make_unique<ui::LeadersScreen>(std::move(view), art());
        ui::LeadersHost host;
        host.extras = [this] { return now; };
        host.keep_extras = [this](const ui::LeadersExtras& e) { now = e; };
        screen->set_canvas_width(width);
        screen->set_host(std::move(host));
    }
};

ui::InputEvent letter(char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}

}  // namespace

TEST_CASE("wide leaders: map and posts first, the card where there is room", "[ui][leaders][wide]") {
    for (std::int32_t width = 640; width <= 1280; width += 2) {
        CAPTURE(width);
        const auto l = ui::LeadersLayout::for_width(width, true);
        const render::Rect posts = l.posts_box();
        const render::Rect card = l.card_box();
        CHECK(l.map().box.w == ui::kLeaderMapBox.w + l.panel());
        CHECK((posts.w > 0) == (width >= 824));
        CHECK((card.w > 0) == (width >= 1134));
        if (posts.w > 0) {
            CHECK(posts.w >= 122);
            CHECK(posts.x + posts.w == 628 + l.right());
            CHECK(l.system() == l.rows_growth);
        }
        if (card.w > 0) {
            CHECK(card.w == 246);
            CHECK(posts.w >= 184);
            CHECK(card.x + card.w == 628 + l.extra());
            CHECK(card.x >= posts.x + posts.w);
        }
        CHECK(l.cell_at(l.columns - 1).x + 57 < ui::kLeaderScrollBar.x + l.right());
        for (std::size_t page = 0; page < 2; ++page) {
            for (const ui::PictureBand& band : l.bands(page)) {
                REQUIRE(ui::inserted_columns(band.inserts).size() == static_cast<std::size_t>(width));
            }
        }
    }
    CHECK(ui::LeadersLayout::for_width(960).posts_box().w == 246);  // Full HD
}

TEST_CASE("wide leaders: a post is chosen in the list as on the map", "[ui][leaders][wide]") {
    CHECK(ui::leader_posts(view_with_posts(5)) == std::vector<std::int16_t>{2, 0, 4, 3, 1});
    for (const std::int32_t width : {854, 960, 1148, 1280}) {
        CAPTURE(width);
        Extras e(view_with_posts(30), width);
        ui::LeadersScreen& screen = *e.screen;
        const std::vector<std::int16_t> order = ui::leader_posts(screen.view());
        const ui::PostsPlaces places = ui::posts_places(screen.layout(), order.size());
        REQUIRE(places.bar);
        REQUIRE(places.visible >= 6);
        const auto middle = [&](std::int32_t row) {
            const render::Rect r = places.row(row);
            return render::Point{r.x + r.w / 2, r.y + r.h / 2};
        };
        screen.handle(move(middle(1)));
        CHECK(screen.state().scanned == order[1]);  // boxed on the map too
        screen.handle(press(middle(4)));
        CHECK(screen.state().star == order[4]);
        CHECK(screen.state().chosen == order[4]);
        screen.handle(press(middle(4)));
        CHECK(screen.state().chosen == -1);
        // The arrows, the wheel and the bar of the list.
        const std::int32_t right = screen.layout().right();
        screen.handle(press({ui::kLeaderScrollDownAt.x + right + 3, ui::kLeaderScrollDownAt.y + 5}));
        CHECK(screen.state().first_post == 1);
        screen.handle(press(middle(0)));
        CHECK(screen.state().star == order[1]);
        ui::InputEvent wheel = move(middle(0));
        wheel.type = ui::InputEvent::Type::mouse_wheel;
        wheel.wheel = -2;
        screen.handle(wheel);
        CHECK(screen.state().first_post == 3);
        screen.handle(press({ui::kLeaderBarField.x + right + 5, 166}));
        CHECK(screen.state().first_post == 30 - places.visible);
        // Every row and the arrows act when let go.
        CHECK(openmoo2::test::walk_held(screen) > 0);
    }
    // A short list has no bar, and a click on an empty row does nothing.
    Extras few(view_with_posts(3), 960);
    const ui::PostsPlaces places = ui::posts_places(few.screen->layout(), 3);
    CHECK_FALSE(places.bar);
    const std::int16_t before = few.screen->state().star;
    few.screen->handle(press({places.row(4).x + 5, places.row(4).y + 5}));
    CHECK(few.screen->state().star == before);
}

TEST_CASE("wide leaders: the card shows the leader under the pointer, else the chosen one", "[ui][leaders][wide]") {
    Extras e(view_with_posts(5), 1280);
    ui::LeadersScreen& screen = *e.screen;
    const auto shown = [&screen] {
        const sim::LeaderRow* row = ui::leaders_card_row(screen.view(), screen.state());
        return row == nullptr ? -1 : static_cast<int>(row->record);
    };
    screen.open_at_star(2);
    CHECK(shown() == 10);  // the leader of the shown star
    screen.handle(move({100, 34 + 109 + 5}));
    CHECK(shown() == 11);
    screen.handle(move({800, 300}));
    CHECK(shown() == 11);  // it stays when the pointer leaves
    ui::LeadersState state = screen.state();
    state.selected = 12;
    CHECK(ui::leaders_card_row(screen.view(), state)->record == 12);
    CHECK(ui::leaders_card_row(sim::LeadersView{}, state) == nullptr);
}

TEST_CASE("wide leaders: the card is switched in the settings or with K, the grid takes its place",
          "[ui][leaders][wide]") {
    Extras e(view_with_posts(5), 1280);
    ui::LeadersScreen& screen = *e.screen;
    ui::Surface s;
    s.set_width(1280);
    screen.draw(s);
    CHECK(screen.layout().columns == 10);
    e.now.card = false;  // as F10 does it
    screen.draw(s);
    CHECK(screen.layout().columns == 14);
    CHECK(screen.layout().card_box().w == 0);
    screen.handle(letter('k'));
    CHECK(e.now.card);
    CHECK(screen.layout().columns == 10);
    screen.handle(letter('n'));
    CHECK_FALSE(e.now.names);
    e.now.keys = false;  // the keys for screens are switched off
    screen.handle(letter('n'));
    CHECK_FALSE(e.now.names);
    // Nothing to switch at the original's width.
    Extras narrow(view_with_posts(5), 640);
    narrow.screen->handle(letter('k'));
    narrow.screen->handle(letter('n'));
    CHECK(narrow.now == ui::LeadersExtras{.names = true, .card = true, .keys = true});
}

TEST_CASE("wide leaders: 640 columns stay the original's with every extra on, Classic has none",
          "[ui][leaders][wide][classic]") {
    const auto pixels = [](bool extras, bool ship_page) {
        Extras e(view_with_posts(12), 640);
        if (!extras) {
            e.now = {};
        }
        if (ship_page) {
            e.screen->handle(letter('s'));
        }
        ui::Surface s;
        e.screen->draw(s);
        CHECK(e.screen->layout() == ui::LeadersLayout{.page = ship_page ? 0U : 1U});
        return std::vector<std::uint8_t>(s.pixels().pixels().begin(), s.pixels().pixels().end());
    };
    CHECK(pixels(true, false) == pixels(false, false));
    CHECK(pixels(true, true) == pixels(false, true));
    CHECK_FALSE(ComfortFeatures::none().leader_names);
    CHECK_FALSE(ComfortFeatures::none().leader_card);
    ComfortSettings stored;
    CHECK((stored.comforts.leader_names && stored.comforts.leader_card));
    const ComfortSettings classic = effective_comfort_settings(stored, true);
    CHECK_FALSE((classic.comforts.leader_names || classic.comforts.leader_card));
}

TEST_CASE("wide leaders: names stand on the map without touching a star, an icon or each other (needs MOO2_LBX_DIR)",
          "[ui][leaders][wide][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto fonts = assets.fonts();
    REQUIRE(fonts);
    auto a = std::make_shared<ui::LeadersArt>(*art());
    a->fonts = *fonts;
    const sim::LeadersView view = view_with_posts(40);
    CHECK(ui::leaders_map_labels(view, *a, ui::LeadersLayout::for_width(640)).empty());
    for (const std::int32_t width : {854, 960, 1280}) {
        CAPTURE(width);
        const auto l = ui::LeadersLayout::for_width(width, true);
        const auto labels = ui::leaders_map_labels(view, *a, l);
        CHECK(labels.size() >= 35);
        REQUIRE_FALSE(labels.empty());
        CHECK(labels.front().star == 2);
        CHECK(labels.front().text == "Sx (There)");
        int touched = 0;
        for (const ui::LeadersMapLabel& label : labels) {
            for (std::size_t i = 0; i < view.stars.size(); ++i) {
                const render::Point star = ui::leaders_star_at(view, i, l);
                touched += ui::overlaps(label.box, {star.x - 5, star.y - 5, 11, 12}) ? 1 : 0;
            }
            for (const ui::LeadersMapLabel& other : labels) {
                touched += &other != &label && ui::overlaps(label.box, other.box) ? 1 : 0;
            }
        }
        CHECK(touched == 0);
    }
}

TEST_CASE("width change: the leaders screen", "[ui][wide]") {
    test::check_width_change([] { return std::make_unique<ui::LeadersScreen>(view_of(100), art()); });
}

// ---- more than 480 rows (#505, docs/design/tall-screens.md) ----

namespace {

constexpr std::array<std::int32_t, 6> kHeights{480, 525, 526, 533, 540, 600};

}  // namespace

TEST_CASE("tall leaders: 480 rows are the layout of today, new rows are shared without a rest", "[ui][leaders][tall]") {
    for (const std::int32_t width : kWidths) {
        for (std::size_t page = 0; page < 2; ++page) {
            ui::LeadersLayout today = ui::LeadersLayout::for_width(width, true);
            today.page = page;
            CHECK(ui::LeadersLayout::for_canvas({width, 480}, true, page) == today);
            for (std::int32_t height = 480; height <= 600; ++height) {
                CAPTURE(width, height, page);
                const auto l = ui::LeadersLayout::for_canvas({width, height}, true, page);
                const std::int32_t down = height - 480;
                for (const auto& rows : {l.left_inserts(), l.right_inserts()}) {
                    std::int32_t sum = 0;
                    for (const ui::RowInsert& i : rows) {
                        REQUIRE(i.count >= 0);
                        sum += i.count;
                    }
                    REQUIRE(sum == down);
                }
                // The places of the four leaders follow each other down to the end of the plate.
                std::int32_t next = ui::kLeaderPanelTop;
                for (std::size_t s = 0; s < 4; ++s) {
                    REQUIRE(l.leader_field(s).y == next);
                    REQUIRE(l.portrait_field(s).y == next);
                    next += l.leader_field(s).h;
                }
                REQUIRE(next == 470 + down);
                const render::Rect map = l.map().box;
                REQUIRE(map.y == ui::kLeaderMapBox.y + l.upper());
                REQUIRE(map.y + map.h == ui::kLeaderMapBox.y + ui::kLeaderMapBox.h + down);
                if (page == 0) {
                    REQUIRE(l.cell_at(l.ships() - 1).y + 60 == ui::kLeaderGridAt.y + 180 + l.upper());
                }
            }
        }
    }
    CHECK(ui::LeadersLayout::for_canvas({960, 540}, false, 0).grid_rows() == 4);
    CHECK(ui::LeadersLayout::for_canvas({960, 600}, false, 0).grid_rows() == 5);
    CHECK(ui::LeadersLayout::for_canvas({960, 526}, false, 0).grid_rows() == 3);
}

TEST_CASE("tall leaders: ships, bars and buttons are clicked where they are drawn", "[ui][leaders][tall]") {
    for (const std::int32_t height : kHeights) {
        for (const std::int32_t width : {640, 960}) {
            CAPTURE(width, height);
            auto owned = std::make_unique<ui::LeadersScreen>(view_of(100), art());
            ui::LeadersScreen& screen = *owned;
            openmoo2::test::walk_held(screen);
            ui::ScreenStack stack;
            stack.set_canvas({width, height});
            stack.push(std::move(owned));
            const std::int32_t dx = width - 640;
            const std::int32_t down = height - 480;
            click(stack, press({ui::kLeaderShipTabAt.x + screen.layout().rows_growth + 5, 20}));
            REQUIRE(screen.state().page == 0);
            const ui::LeadersLayout l = screen.layout();
            const std::int32_t upper = l.upper();
            CHECK(upper == down / 60 * 60);
            ui::Surface s;
            stack.draw(s);
            REQUIRE(s.pixels().size() == render::Size{width, height});
            CHECK(first_of(s, 450 + down, kDullHire) == ui::kLeaderHireAt.x + l.rows_growth);
            for (std::int32_t cell = 0; cell < l.ships(); ++cell) {
                const render::Point at = l.cell_at(cell);
                CHECK(s.pixels().at({at.x + 29, at.y + 30}) == kShip);
                stack.handle(move({at.x + 5, at.y + 5}));
                CHECK(screen.state().hover_ship == cell);
            }
            // The bar's picture reaches down the longer track; its end shows the last row.
            CHECK(first_of(s, 165 + upper, kThumb) == ui::kLeaderScrollBar.x + dx);
            const std::int32_t last = l.rows_of(100) - l.grid_rows();
            stack.handle(press({ui::kLeaderBarField.x + dx + 5, 166 + upper}));
            CHECK(screen.state().first_row == last);
            stack.handle(move({ui::kLeaderBarField.x + dx + 5, 45}));
            CHECK(screen.state().first_row == 0);
            click(stack, press({ui::kLeaderScrollDownAt.x + dx + 3, ui::kLeaderScrollDownAt.y + upper + 5}));
            CHECK(screen.state().first_row == 1);
            // Below a leader's own rows its place goes on.
            const std::int32_t end = l.leader_field(1).y;
            stack.handle(move({150, end - 1}));
            CHECK(screen.state().hover == 0);
            stack.handle(move({150, end}));
            CHECK(screen.state().hover == 1);
            click(stack, press({ui::kLeaderReturnAt.x + dx + 5, 450 + down}));
            CHECK(stack.empty());
        }
    }
}

TEST_CASE("tall leaders: stars, arrows and the list of posts of the colony page", "[ui][leaders][tall]") {
    for (const std::int32_t height : kHeights) {
        CAPTURE(height);
        ui::LeadersScreen screen(view_with_posts(30), art());
        screen.set_canvas({960, height});
        const ui::LeadersLayout l = screen.layout();
        CHECK(l.upper() == (height - 480) / 2);
        ui::Surface s;
        s.set_size({960, height});
        screen.draw(s);
        const render::Point third = ui::leaders_star_at(screen.view(), 2, l);
        CHECK(s.pixels().at(third) == kStar);
        screen.handle(press(third));
        CHECK(screen.state().star == 2);
        screen.handle(press({ui::kLeaderNextAt.x + l.right() + 5, ui::kLeaderNextAt.y + l.upper() + 5}));
        CHECK(screen.state().star == 3);
        screen.handle(press({ui::kLeaderPrevAt.x + l.rows_growth + 5, ui::kLeaderPrevAt.y + l.upper() + 5}));
        CHECK(screen.state().star == 2);

        const std::vector<std::int16_t> order = ui::leader_posts(screen.view());
        const ui::PostsPlaces places = ui::posts_places(l, order.size());
        CHECK(places.visible == (154 + l.upper()) / places.pitch);
        const render::Rect row = places.row(places.visible - 1);
        CHECK(row.y + row.h <= l.posts_box().y + l.posts_box().h);
        screen.handle(move({row.x + 5, row.y + 5}));
        CHECK(screen.state().scanned == order[static_cast<std::size_t>(places.visible - 1)]);
        screen.handle(press({ui::kLeaderBarField.x + l.right() + 5, 166 + l.upper()}));
        CHECK(screen.state().first_post == 30 - places.visible);
    }
}

TEST_CASE("tall leaders: the help areas move and grow with what they explain", "[ui][leaders][tall]") {
    const std::array<int, 4> skills{1, 0, 1, 2};
    for (const std::int32_t height : kHeights) {
        for (const std::size_t page : {0U, 1U}) {
            CAPTURE(height, page);
            const auto l = ui::LeadersLayout::for_canvas({960, height}, false, page);
            const auto today = ui::LeadersLayout::for_canvas({960, 480}, false, page);
            const ui::ScreenHelp help = l.help(page == 0, skills, 3);
            const ui::ScreenHelp before = today.help(page == 0, skills, 3);
            const std::int32_t down = height - 480;
            if (down == 0) {
                CHECK(help.areas == before.areas);
            }
            const std::int32_t x = 295 + l.rows_growth;
            const std::size_t leader = page == 0 ? 328 : 316;
            for (std::size_t s = 0; s < 4; ++s) {
                const render::Rect field = l.leader_field(s);
                CHECK(help.record_at({x, field.y + field.h - 3}) == leader);
            }
            CHECK(help.record_at({466 + l.middle(), 215 + l.upper()}) == before.record_at({466 + l.middle(), 215}));
            CHECK(help.record_at({466 + l.middle(), 403 + down}) == (page == 0 ? 332U : 321U));
            CHECK(help.record_at({466 + l.middle(), 420 + down}) == 322U);
            for (const std::int32_t button : {310 + l.rows_growth, 475 + l.rows_growth, 560 + l.extra()}) {
                REQUIRE(before.record_at({button, 450}).has_value());
                CHECK(help.record_at({button, 450 + down}) == before.record_at({button, 450}));
            }
            for (std::int32_t cell = 3; page == 0 && cell < l.ships(); ++cell) {
                CHECK(help.record_at({l.cell_at(cell).x + 28, l.cell_at(cell).y + 28}) == 333U);
            }
        }
    }
}

TEST_CASE("height change: the leaders screen", "[ui][tall]") {
    openmoo2::test::check_height_change([] { return std::make_unique<ui::LeadersScreen>(view_of(100), art()); },
                                        ui::kLeadersLargest);
}

TEST_CASE("wide leaders: the mark goes through all posts and the list scrolls with it (#1441)",
          "[ui][leaders][wide][mark]") {
    Extras e(view_with_posts(30), 960);
    const auto& screen = *e.screen;
    openmoo2::test::KeyWalk walk(std::move(e.screen));
    walk.stack.set_canvas_width(960);
    walk.press({ui::Key::tab});
    const std::vector<std::int16_t> posts = ui::leader_posts(screen.view());
    for (const std::int16_t post : posts) {
        CHECK(screen.state().scanned == post);
        CHECK((post != posts.back() || screen.state().first_post > 0));
        walk.press({ui::Key::down});
    }
    walk.press({ui::Key::home});
    CHECK(screen.state().first_post == 0);
}

TEST_CASE("leaders screen: a taller window puts the bar where its list is (#1920)", "[ui][leaders][tall]") {
    const auto scrolled = [](render::Size first, render::Size then) {
        ui::LeadersScreen screen(view_of(100), art());
        screen.keep_page(std::make_shared<std::size_t>(0));  // the ship officers
        screen.set_canvas(first);
        // The arrow below the list, one row down.
        screen.handle(press({ui::kLeaderScrollDownAt.x + 3, ui::kLeaderScrollDownAt.y + screen.layout().upper() + 5}));
        REQUIRE(screen.state().first_row == 1);
        screen.set_canvas(then);
        REQUIRE(screen.state().first_row == 1);
        return screen.state().bar.position - screen.state().bar.track;
    };
    CHECK(scrolled({640, 480}, {640, 540}) == scrolled({640, 540}, {640, 540}));
}

// By the kind of its field; not looked at (#2437).
TEST_CASE("leaders screen: Classic's bar takes a held button", "[ui][leaders][classic][clicks]") {
    openmoo2::test::bar_takes_hold("bar",
                                   [](ui::ScreenStack& stack) {
                                       auto made = std::make_unique<ui::LeadersScreen>(view_of(100), art());
                                       const ui::LeadersScreen& s = *made;
                                       stack.push(std::move(made));
                                       click(stack, press({ui::kLeaderShipTabAt.x + 5, 20}));
                                       REQUIRE(s.state().page == 0);
                                       return [&s] { return std::to_string(s.state().first_row); };
                                   },
                                   {5, 475}, {ui::kLeaderBarField.x + 5, 166});
}
