// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The small screens with 9 to 13 empires (#632, docs/design/more-empires.md "What step 10 built"): number of players,
// banners, humans at one computer, next player, race report, score, star box. With OPENMOO2_LOOK_DIR the hidden case
// writes pictures of them in several sizes: game data, never published.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/more_empires_art.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/report_screen.hpp"
#include "openmoo2/ui/score_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/star_system_popup.hpp"

using namespace openmoo2;

namespace {

constexpr std::array<render::Size, 4> kLookSizes{{{640, 480}, {854, 480}, {1280, 480}, {960, 600}}};

// Writes a picture of the surface as PNG.
void write_look(const std::string& to, const std::string& name, const ui::Surface& s) {
    const formats::Palette pal = s.rgb_palette();
    const render::Size size = s.pixels().size();
    std::vector<std::uint8_t> rgb;
    for (std::int32_t y = 0; y < size.h; ++y) {
        for (std::int32_t x = 0; x < size.w; ++x) {
            const formats::Rgb c = pal.colors[s.pixels().at({x, y})];
            rgb.insert(rgb.end(), {c.r, c.g, c.b});
        }
    }
    const auto png =
        formats::encode_png_rgb(static_cast<std::uint32_t>(size.w), static_cast<std::uint32_t>(size.h), rgb);
    std::ofstream out(std::filesystem::path(content::from_utf8(to)) / (name + ".png"), std::ios::binary);
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));  // NOLINT
    CHECK(out.good());
}

std::shared_ptr<const render::Sprite> plain(render::Size size, std::uint8_t value) {
    auto s = std::make_shared<render::Sprite>();
    s->size = size;
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(size.w * size.h), value);
    return s;
}

ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.button = ui::MouseButton::left;
    e.pos = at;
    return e;
}
// Presses and releases the left button.
void click(ui::ScreenStack& stack, render::Point at) {
    stack.handle(mouse(ui::InputEvent::Type::mouse_down, at));
    stack.handle(mouse(ui::InputEvent::Type::mouse_up, at));
}

// The next-player box with made-up pictures of the original's sizes.
std::shared_ptr<const ui::NextPlayerArt> seat_art(std::size_t humans) {
    auto art = std::make_shared<ui::NextPlayerArt>();
    art->base.console = plain({640, 480}, 1);
    art->base.fonts = std::make_shared<render::FontSet>();
    art->top = plain({479, 81}, 2);
    art->row = plain({479, 36}, 3);
    art->bottom = plain({479, 38}, 4);
    art->banners.assign(humans, plain({25, 28}, 5));
    return art;
}
std::vector<ui::SeatRow> seats(std::size_t humans) {
    std::vector<ui::SeatRow> rows(humans);
    for (std::size_t r = 0; r < humans; ++r) {
        rows[r].empire = static_cast<std::uint16_t>(r);
    }
    return rows;
}

}  // namespace

TEST_CASE("more empires: every human has a line in the next-player box, on every height", "[ui][more-empires]") {
    struct Expected {
        std::size_t humans;
        std::int32_t height, top, pitch;
    };
    // Up to ten humans the original's lines of 36 rows; the others stay inside the picture.
    for (const Expected& e : {Expected{2, 480, 144, 36}, Expected{8, 480, 36, 36}, Expected{10, 480, 0, 36},
                              Expected{11, 480, 0, 33}, Expected{12, 480, 0, 30}, Expected{13, 480, 5, 27},
                              Expected{13, 540, 15, 30}, Expected{13, 600, 6, 36}, Expected{13, 720, 66, 36}}) {
        CAPTURE(e.humans, e.height);
        std::optional<std::uint16_t> chosen;
        ui::ScreenStack stack;
        stack.set_canvas({640, e.height});
        stack.push(std::make_unique<ui::NextPlayerScreen>(seat_art(e.humans), seats(e.humans), [&](std::uint16_t who) {
            chosen = who;
            return ui::Transition::stay();
        }));
        std::int32_t first = -1;
        for (std::int32_t y = 0; y < e.height && first < 0; ++y) {  // the first row that chooses somebody
            click(stack, {300, y});
            first = chosen ? y : -1;
        }
        CHECK(first == e.top + 64);
        for (std::size_t r = 0; r < e.humans; ++r) {
            for (const std::int32_t x : {125, 300}) {  // the banner and the name
                chosen.reset();
                click(stack, {x, e.top + 78 + e.pitch * static_cast<std::int32_t>(r)});
                CHECK(chosen == static_cast<std::uint16_t>(r));
            }
        }
        const std::int32_t end = e.top + 81 + e.pitch * static_cast<std::int32_t>(e.humans - 1) + 38;
        CHECK(end <= e.height);
        ui::Surface s;
        stack.draw(s);
        CHECK(int{s.pixels().at({300, end - 1})} == 4);  // the lower end follows the last line without a gap
        CHECK(int{s.pixels().at({300, end - 39})} == (e.humans > 1 ? 3 : 2));
    }
}

TEST_CASE("more empires: thirteen banners have an opening each, up to eight their old places", "[ui][more-empires]") {
    for (std::size_t c = 0; c < ui::kBannerAt.size(); ++c) {
        CHECK(ui::banner_at_place(c, 8) == ui::kBannerAt[c]);
    }
    constexpr render::Size kBanner{86, 95};  // the largest one
    std::vector<render::Rect> places;
    for (std::size_t c = 0; c < 13; ++c) {
        const render::Point at = ui::banner_at_place(c, 13);
        const render::Rect place{at.x, at.y, kBanner.w, kBanner.h};
        CHECK(place.x > ui::kManyBannersPanelAt.x + 13);
        CHECK(place.x + place.w < ui::kManyBannersPanelAt.x + ui::kManyBannersPanel.w - 13);
        CHECK(place.y > ui::kManyBannersPanelAt.y + 53);
        CHECK(place.y + place.h < ui::kManyBannersPanelAt.y + ui::kManyBannersPanel.h - 12);
        for (const render::Rect& other : places) {
            CHECK((other.x + other.w <= place.x || place.x + place.w <= other.x || other.y + other.h <= place.y ||
                   place.y + place.h <= other.y));
        }
        places.push_back(place);
    }
    auto art = std::make_shared<ui::BannerArt>();
    art->frame = plain({640, 480}, 1);
    art->panel = std::make_shared<const render::Sprite>(ui::make_many_banners_panel(*plain({534, 341}, 7)));
    art->banners.assign(13, plain({84, 94}, 9));
    int chosen = -1;
    ui::ScreenStack stack;
    auto screen = std::make_unique<ui::BannerScreen>(art, [&](std::uint8_t c) {
        chosen = c;
        return ui::Transition::stay();
    });
    ui::BannersTaken taken{};
    taken[3] = taken[12] = true;
    screen->set_seat(taken, nullptr);
    stack.push(std::move(screen));
    for (std::size_t c = 0; c < places.size(); ++c) {
        for (const render::Point at : {render::Point{places[c].x, places[c].y}, {places[c].x + 83, places[c].y + 93}}) {
            chosen = -1;
            click(stack, at);
            CHECK(chosen == (taken.at(c) ? -1 : static_cast<int>(c)));
        }
    }
}

TEST_CASE("more empires: the window for thirteen banners is made of the parts of the old one", "[ui][more-empires]") {
    // A window whose openings, frame and corners have values of their own.
    auto old = std::make_shared<render::Sprite>(*plain({534, 341}, 20));
    const auto fill = [&](render::Rect part, std::uint8_t value) {
        for (std::int32_t y = part.y; y < part.y + part.h; ++y) {
            for (std::int32_t x = part.x; x < part.x + part.w; ++x) {
                old->bytes[static_cast<std::size_t>(y * 534 + x)] = value;
            }
        }
    };
    for (const std::int32_t y : {76, 212}) {
        for (const std::int32_t x : {41, 165, 289, 412}) {
            fill({x, y, 85, 98}, 30);
        }
    }
    fill({0, 0, 3, 3}, 0);  // nothing is drawn at the round corners
    fill({531, 338, 3, 3}, 0);
    const render::Sprite made = ui::make_many_banners_panel(*old);
    CHECK(made.size.w == ui::kManyBannersPanel.w);
    CHECK(made.size.h == ui::kManyBannersPanel.h);
    render::Framebuffer8 fb(made.size, 99);
    render::draw_sprite(fb, made, {0, 0}, nullptr);
    CHECK(int{fb.at({0, 0})} == 99);
    CHECK(int{fb.at({made.size.w - 1, made.size.h - 1})} == 99);
    int openings = 0;
    int holes = 0;
    for (std::int32_t y = 0; y < made.size.h; ++y) {
        for (std::int32_t x = 0; x < made.size.w; ++x) {
            openings += fb.at({x, y}) == 30 ? 1 : 0;
            holes += fb.at({x, y}) == 99 ? 1 : 0;
        }
    }
    CHECK(openings == 13 * 85 * 96);
    CHECK(holes == 18);
}

TEST_CASE("more empires: the stone numbers 9 to 13 are whole and differ", "[ui][more-empires]") {
    // Made-up numbers: grey bars of another width on a coloured ground, with the bar of the "4" where the one is cut.
    formats::Vga6Palette palette{};
    palette[1] = {40, 5, 5};
    palette[2] = {40, 40, 40};
    std::array<std::shared_ptr<const render::Sprite>, ui::kNumberPictures> pictures;
    for (std::size_t k = 0; k < pictures.size(); ++k) {
        auto s = std::make_shared<render::Sprite>(*plain({65, 65}, 1));
        for (std::int32_t y = 3; y < 55; ++y) {
            for (std::int32_t x = 20; x < 40 + static_cast<std::int32_t>(k); ++x) {
                s->bytes[static_cast<std::size_t>(y * 65 + x)] = 2;
            }
        }
        pictures[k] = s;
    }
    std::vector<std::vector<std::uint8_t>> made;
    for (int players = 9; players <= 13; ++players) {
        const render::Sprite s = ui::make_player_number(pictures, players, palette);
        CAPTURE(players);
        CHECK(s.size.w == 65);
        CHECK(s.size.h == 65);
        CHECK(s.bytes.size() == 65U * 65U);  // no holes
        const auto stone = std::ranges::count(s.bytes, std::uint8_t{2});
        CHECK(stone > 500);
        CHECK(std::ranges::find(made, s.bytes) == made.end());
        made.push_back(s.bytes);
    }
    const render::Sprite random = ui::make_random_number(pictures, palette);  // the question mark (#705)
    CHECK(random.bytes.size() == 65U * 65U);
    CHECK(std::ranges::count(random.bytes, std::uint8_t{2}) > 300);
    CHECK(std::ranges::find(made, random.bytes) == made.end());
}

TEST_CASE("more empires: a long list of allies and enemies scrolls in the race report", "[ui][more-empires][report]") {
    auto art = std::make_shared<ui::ReportArt>();
    art->relations.assign(15, "a name");
    const auto wheel = [](std::int32_t rows, std::int32_t x) {
        ui::InputEvent e = mouse(ui::InputEvent::Type::mouse_wheel, {x, 350});
        e.wheel = rows;
        return e;
    };
    const auto key = [](ui::Key k) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = k;
        return e;
    };
    CHECK(ui::shown_relations(0) == 12);
    ui::ReportScreen screen(sim::ReportView{}, art);
    screen.handle(wheel(-1, 100));
    CHECK(screen.state().relation == 1);
    screen.handle(wheel(-1, 300));  // over the technologies: nothing
    CHECK(screen.state().relation == 1);
    screen.handle(wheel(-9, 100));
    CHECK(screen.state().relation == 3);  // the last line is in sight
    screen.handle(key(ui::Key::up));
    CHECK(screen.state().relation == 2);
    screen.handle(key(ui::Key::down));
    CHECK(screen.state().relation == 3);
    const auto arrows = ui::relation_arrows(0);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, {arrows[0].x, arrows[0].y}));
    CHECK(screen.state().relation == 0);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, {arrows[1].x + 12, arrows[1].y + 14}));
    CHECK(screen.state().relation == 3);
    screen.set_canvas({640, 540});  // 60 more rows: all lines are in sight again
    CHECK(ui::shown_relations(60) >= 15);
    CHECK(screen.state().relation == 0);
    screen.handle(wheel(-1, 100));
    CHECK(screen.state().relation == 0);

    ui::ReportScreen few(sim::ReportView{}, std::make_shared<ui::ReportArt>());  // up to eight names: no list
    few.handle(wheel(-3, 100));
    few.handle(key(ui::Key::down));
    CHECK(few.state().relation == 0);
}

TEST_CASE("more empires: the eliminated empires stay in the line of the score", "[ui][more-empires][score]") {
    for (const std::int32_t width : {640, 854, 960, 1280}) {
        const auto places = ui::ScorePlaces::for_width(width);
        CAPTURE(width);
        for (std::int32_t count = 1; count <= 12; ++count) {
            CAPTURE(count);
            for (std::int32_t n = 0; n < count; ++n) {
                if (count <= 8) {
                    CHECK(places.eliminated_x(n, count) == places.left() - 4 + 44 * n);
                }
                CHECK(places.eliminated_x(n, count) + 43 <= places.right());
                if (n > 0) {  // enough of every card is free for the date on it
                    CHECK(places.eliminated_x(n, count) - places.eliminated_x(n - 1, count) >= 28);
                }
            }
        }
        if (width >= 854) {
            CHECK(places.eliminated_x(1, 12) - places.eliminated_x(0, 12) == 44);
        }
    }
}

TEST_CASE("more empires: the fleets in the star box end before the gates, each with a place to point at",
          "[ui][more-empires][popup]") {
    const auto strip = [](std::size_t count) {
        std::vector<ui::PopupIcon> icons(count);
        for (std::size_t k = 0; k < count; ++k) {
            icons[k].sprite = plain({18, 15}, 1);
            icons[k].corner = {18 + 21 * static_cast<std::int32_t>(k), 240};
            icons[k].field = {icons[k].corner.x, 240, 19, 16};
        }
        return icons;
    };
    auto few = strip(8);
    ui::fit_ship_strip(few, 205);
    for (std::size_t k = 0; k < few.size(); ++k) {
        CHECK(few[k].corner.x == 18 + 21 * static_cast<std::int32_t>(k));  // room enough: nothing moves
        CHECK(few[k].field.w == 19);
    }
    for (const std::int32_t end : {205, 217, 246}) {
        auto all = strip(14);  // 13 empires and a monster
        ui::fit_ship_strip(all, end);
        CHECK(all.front().corner.x == 18);
        CHECK(all.back().corner.x + 18 == end);
        for (std::size_t k = 0; k + 1 < all.size(); ++k) {
            CHECK(all[k].field.w >= 12);
            CHECK(all[k].field.x + all[k].field.w <= all[k + 1].field.x);
        }
    }
}

TEST_CASE("more empires: pictures of the small screens for the eye (OPENMOO2_LOOK_DIR)", "[.][empire-screens]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string to = content::environment_variable("OPENMOO2_LOOK_DIR");
    if (dir.empty() || to.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_LOOK_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto data = content::load_new_game_data(files);
    REQUIRE(data);
    const auto strings = assets.e_strings();
    REQUIRE(strings);
    const auto race_name = [&](std::size_t r) {
        const auto text = (*strings)->at(ui::kEStringRaceName + r % 13);
        return text ? std::string{*text} : std::string{};
    };
    const auto ruler = [&](std::size_t r) { return data->ruler_names[(r % 13) * content::kRulerNamesPerRace + 1]; };
    // Every screen in all sizes; `make` gives a new one.
    const auto look = [&](const std::string& name, const auto& make) {
        for (const render::Size size : kLookSizes) {
            ui::ScreenStack stack;
            stack.set_canvas(size);
            stack.push(make());
            stack.tick();
            ui::Surface s;
            stack.draw(s);
            write_look(to, std::format("{}-{}x{}", name, size.w, size.h), s);
        }
    };

    SECTION("number of players") {
        const auto art = ui::load_new_game_options_art(assets);
        REQUIRE(art);
        for (const int players : {8, 9, 10, 11, 12, 13}) {
            ui::Surface s;
            ui::NewGameOptionsState state;
            state.settings.players = static_cast<std::uint8_t>(players);
            ui::draw_new_game_options(s, **art, state);
            write_look(to, std::format("options-{}", players), s);
        }
        // The other way: the picture of the eight stays, only the text says how many.
        ui::NewGameOptionsArt plain_art = **art;
        plain_art.more_players.fill(plain_art.pictures[12 + ui::kNumberPictures - 1]);
        ui::Surface s;
        ui::NewGameOptionsState state;
        state.settings.players = 13;
        ui::draw_new_game_options(s, plain_art, state);
        write_look(to, "options-13-eight", s);
    }
    SECTION("banners") {
        for (const bool signs : {false, true}) {
            AccessSettings access;
            access.signs = signs;
            ui::set_access_look(access);
            const auto art = ui::load_banner_art(assets, 7, false, 13);
            REQUIRE(art);
            look(signs ? "banners-signs" : "banners",
                 [&] { return std::make_unique<ui::BannerScreen>(*art, nullptr); });
        }
        ui::set_access_look(AccessSettings{});
        const auto art = ui::load_banner_art(assets, 11, true, 13);
        REQUIRE(art);
        look("banners-taken", [&] {
            auto screen = std::make_unique<ui::BannerScreen>(*art, nullptr);
            screen->set_seat({true, false, false, false, false, true, false, false, true}, nullptr);
            return screen;
        });
    }
    SECTION("humans") {
        const auto art = ui::load_hotseat_setup_art(assets);
        REQUIRE(art);
        for (const int players : {8, 9, 13}) {
            look(std::format("humans-{}", players),
                 [&] { return std::make_unique<ui::HotseatSetupScreen>(*art, 3, players, nullptr); });
        }
        look("humans-random", [&] { return std::make_unique<ui::HotseatSetupScreen>(*art, 3, 13, nullptr, true); });
    }
    SECTION("next player") {
        for (const std::size_t humans : {std::size_t{8}, std::size_t{10}, std::size_t{11}, std::size_t{13}}) {
            std::vector<ui::SeatRow> rows;
            for (std::size_t r = 0; r < humans; ++r) {
                rows.push_back({.empire = static_cast<std::uint16_t>(r),
                                .race = static_cast<std::uint8_t>(r),
                                .banner = static_cast<std::uint8_t>(r),
                                .done = r == 2 || r == 9,
                                .text = std::format("{}, {}", ruler(r), race_name(r))});
            }
            const auto art = ui::load_next_player_art(assets, rows);
            REQUIRE(art);
            look(std::format("next-{}", humans), [&] {
                auto screen = std::make_unique<ui::NextPlayerScreen>(*art, rows, nullptr);
                screen->set_hover(4);
                return screen;
            });
        }
    }
    SECTION("race report") {
        for (const std::size_t names : {std::size_t{3}, std::size_t{7}, std::size_t{8}, std::size_t{12}}) {
            sim::ReportView view;
            view.race = 4;
            view.colour = 9;
            view.leader = ruler(4);
            view.objective = 2;
            for (std::size_t k = 0; k < names; ++k) {
                (k < names / 2 ? view.allies : view.wars).push_back(race_name(k < 4 ? k : k + 1));
            }
            const auto art = ui::load_report_art(assets, view);
            REQUIRE(art);
            look(std::format("report-{}", names), [&] { return std::make_unique<ui::ReportScreen>(view, *art); });
            look(std::format("report-{}-end", names), [&] {
                auto screen = std::make_unique<ui::ReportScreen>(view, *art);
                ui::InputEvent e;
                e.type = ui::InputEvent::Type::mouse_wheel;
                e.pos = {100, 380};
                e.wheel = -20;
                screen->handle(e);
                return screen;
            });
        }
    }
    SECTION("audience") {
        sim::AudienceView view;
        view.empire = 3;
        view.race = 4;
        view.colour = 9;
        view.leader = ruler(3);
        view.race_name = race_name(3);
        view.viewer_leader = ruler(0);
        view.viewer_race_name = race_name(0);
        view.enabled.fill(true);
        view.offers.demand.fill(true);
        for (std::uint8_t e = 0; e < sim::kMostPlayers; ++e) {
            view.empire_names.push_back(ruler(e));
            if (e != view.viewer && e != view.empire) {
                view.offers.demand_empires.at(2).push_back(e);
            }
        }
        const auto art = ui::load_audience_art(assets, view);
        REQUIRE(art);
        look("audience-list", [&] {
            auto screen = std::make_unique<ui::AudienceScreen>(view, *art);
            screen->set_handlers({.send = [](const sim::Command&, bool) { return sim::CommandResult{}; }});
            screen->stand_still();
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::mouse_down;
            e.button = ui::MouseButton::left;
            e.pos = {60, 190};  // the third entry of the menu, then of the demands
            screen->handle(e);
            screen->handle(e);
            CHECK(screen->state().pick.entries.size() == 12);  // one page: eleven empires and the way back
            return screen;
        });
    }
    SECTION("score") {
        const auto art = ui::load_score_art(assets);
        REQUIRE(art);
        for (const int dead : {7, 8, 9, 12}) {
            sim::ScoreView view;
            view.parts = {.conquest = 50 * dead,
                          .tech = 320,
                          .captured = 60,
                          .people = 214,
                          .time = 90,
                          .total = 934,
                          .percent = 150,
                          .score = 1401};
            view.turns = 212;
            view.people = 214;
            view.captured_colonists = 15;
            view.council_part = dead == 12 ? 1 : 0;
            for (std::size_t k = 0; k < 16; ++k) {
                view.people_icons.push_back({.race = static_cast<std::uint8_t>(k % 13)});
                view.captured_icons.push_back(static_cast<std::uint8_t>(k % 13));
            }
            for (int k = 0; k < dead; ++k) {
                view.eliminated.push_back({.empire = k + 1,
                                           .race = (k + 1) % 13,
                                           .stamp = 35400 + 77 * k,
                                           .leader = ruler(static_cast<std::size_t>(k) + 1)});
            }
            look(std::format("score-{}", dead), [&] { return std::make_unique<ui::ScoreScreen>(view, *art); });
        }
    }
    SECTION("star box") {
        for (const std::size_t empires : {std::size_t{8}, std::size_t{13}}) {
            sim::StarSystemView view;
            view.name = "Alpha";
            view.star_class = 2;
            view.explored = true;
            view.gate_first = view.gate_second = true;
            view.stardate_x10 = 35400;
            for (std::size_t k = 0; k < empires; ++k) {
                view.races.push_back(race_name(k));
                view.leaders.push_back(ruler(k));
                view.gate_first_empires = static_cast<sim::EmpireMask>(view.gate_first_empires | (1U << k));
                sim::SystemFleet fleet{.owner = static_cast<std::uint8_t>(k),
                                       .picture = static_cast<std::uint8_t>(sim::colour_picture(static_cast<int>(k)))};
                fleet.counts.by_hull[k % 5] = 3;
                view.fleets.push_back(fleet);
            }
            view.gate_second_empires = view.gate_first_empires;
            for (std::size_t o = 0; o < 5; ++o) {
                sim::SystemSlot& slot = view.slots[o];
                slot = {.present = true, .planet_type = static_cast<std::uint8_t>(3 + o), .size = 3};
                slot.colony = static_cast<std::uint16_t>(o);
                slot.owner = static_cast<std::uint8_t>(empires - 1 - o);
                slot.owner_colour = static_cast<std::uint8_t>(slot.owner);
                slot.owner_race = race_name(slot.owner);
            }
            const auto art = ui::load_star_system_popup_art(assets, view);
            REQUIRE(art);
            {  // without gates the strip is longer
                view.gate_first = view.gate_second = false;
                const auto plain = ui::load_star_system_popup_art(assets, view);
                REQUIRE(plain);
                ui::Surface s;
                s.set_palette((*assets.font_palette(0))->colours);
                ui::draw_star_system_popup(s, **plain, {147, 104}, 0, {});
                write_look(to, std::format("star-{}-plain", empires), s);
            }
            for (int gate = -1; gate < 2; ++gate) {
                ui::Surface s;
                s.set_palette((*assets.font_palette(0))->colours);
                ui::PopupHover hover;
                if (gate >= 0) {
                    hover.gate = static_cast<std::size_t>(gate);
                }
                ui::draw_star_system_popup(s, **art, {147, 104}, 0, hover);
                write_look(to, std::format("star-{}-{}", empires, gate + 1), s);
            }
        }
    }
}

TEST_CASE("next player: everybody sits down with keys alone in the Remake, Classic knows none (#1412)",
          "[ui][hotseat][mark]") {
    using ui::Key;
    for (const std::size_t humans : {std::size_t{2}, std::size_t{10}, std::size_t{13}}) {
        for (const bool classic : {false, true}) {
            CAPTURE(humans, classic);
            std::vector<ui::SeatRow> rows = seats(humans);
            rows[0].done = true;
            if (humans > 5) {
                rows[4].done = true;
            }
            std::vector<std::uint16_t> chosen;
            ui::ScreenStack stack;
            stack.set_original_keys([classic] { return classic; });
            stack.set_canvas({1280, 540});
            stack.push(std::make_unique<ui::NextPlayerScreen>(seat_art(humans), rows, [&](std::uint16_t who) {
                chosen.push_back(who);
                return ui::Transition::stay();
            }));
            const auto press = [&](Key k) {
                for (int n = 0; k == Key::enter && n < ui::kMarkRestTicks; ++n) {
                    stack.tick();  // the player has looked
                }
                ui::InputEvent e;
                e.key = k;
                stack.handle(e);
            };
            ui::Surface before;
            stack.draw(before);
            press(Key::down);
            std::vector<std::uint16_t> open;
            for (std::size_t r = 0; r < humans; ++r) {
                if (!rows[r].done) {
                    open.push_back(static_cast<std::uint16_t>(r));
                    press(Key::enter);
                    press(Key::down);  // from the last one round to the first
                }
            }
            if (classic) {
                CHECK(chosen.empty());
                ui::Surface after;
                stack.draw(after);
                CHECK(std::ranges::equal(before.pixels().pixels(), after.pixels().pixels()));
                continue;
            }
            CHECK(chosen == open);
            press(Key::enter);
            CHECK(chosen.back() == open.front());
        }
    }
}

TEST_CASE("lost press: windows of several people at one computer (#1507)", "[ui][lost-press]") {
    int acts = 0;
    const lost_press::More more{.acts = [&acts] { return acts; }, .shows = lost_press::nothing};
    auto setup = std::make_shared<ui::MultiplayerSetupArt>();
    for (auto& faces : setup->modes) {
        faces.fill(plain({120, 30}, 3));
    }
    for (auto& faces : setup->buttons) {
        faces.fill(plain({90, 24}, 4));
    }
    lost_press::check<ui::MultiplayerSetupScreen>(
        [&] {
            return std::make_unique<ui::MultiplayerSetupScreen>(setup, ui::MultiplayerMode{},
                                                                [&acts](ui::MultiplayerMode, ui::MultiplayerButton) {
                                                                    ++acts;
                                                                    return ui::Transition::pop();
                                                                });
        },
        more);
    auto load = std::make_shared<ui::MultiplayerLoadArt>();
    load->panel = plain({400, 380}, 2);
    load->cancel = load->cancel_held = plain({90, 24}, 3);
    ui::MultiplayerLoadScreen::Rows rows{};
    lost_press::check<ui::MultiplayerLoadScreen>(
        [&] {
            return std::make_unique<ui::MultiplayerLoadScreen>(
                load, rows, [](std::size_t) { return ui::Transition::pop(); },
                [&acts] {
                    ++acts;
                    return ui::Transition::pop();
                });
        },
        more);
    auto humans = std::make_shared<ui::HotseatSetupArt>();
    humans->panel = plain({400, 300}, 2);
    for (auto& faces : humans->buttons) {
        faces.fill(plain({90, 24}, 4));
    }
    lost_press::check<ui::HotseatSetupScreen>(
        [&] {
            return std::make_unique<ui::HotseatSetupScreen>(humans, 2, 5, [&acts](ui::HotseatButton) {
                ++acts;
                return ui::Transition::pop();
            });
        },
        more);
    lost_press::check<ui::NextPlayerScreen>(
        [&] {
            return std::make_unique<ui::NextPlayerScreen>(seat_art(4), seats(4), [&acts](std::uint16_t) {
                ++acts;
                return ui::Transition::pop();
            });
        },
        more);
    auto flags = std::make_shared<ui::BannerArt>();
    flags->frame = plain({640, 480}, 1);
    flags->banners.assign(8, plain({84, 94}, 9));
    lost_press::check<ui::BannerScreen>(
        [&] {
            return std::make_unique<ui::BannerScreen>(flags, [&acts](std::uint8_t) {
                ++acts;
                return ui::Transition::pop();
            });
        },
        more);
}

TEST_CASE("race report: Up and Down move the allies and enemies in the Remake only (#1560, #1970)", "[ui][classic]") {
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        auto art = std::make_shared<ui::ReportArt>();
        art->relations.assign(15, "a name");
        auto made = std::make_unique<ui::ReportScreen>(sim::ReportView{}, art);
        const auto& state = made->state();
        test::KeyWalk walk(std::move(made), classic);
        walk.press({ui::Key::tab, ui::Key::down});  // the first key shows the mark, in the part of these arrows
        CHECK((state.relation > 0) == !classic);
        walk.press({ui::Key::up});
        CHECK(state.relation == 0);
        walk.press({ui::Key::escape});
        CHECK(walk.stack.finished());
    }
}

// Looked up in the original (2026-12-28): the windows follow the rule of all others (docs/re/input-fields.md).
TEST_CASE("windows of several people: what lies under the pointer counts when the button is let go (#2062)",
          "[ui][hotseat]") {
    std::vector<int> done;
    const auto slide = [](ui::ScreenStack& stack, render::Point from, render::Point to) {
        ui::InputEvent e;
        for (const auto& [type, at] : {std::pair{ui::InputEvent::Type::mouse_move, from},
                                       {ui::InputEvent::Type::mouse_down, from},
                                       {ui::InputEvent::Type::mouse_move, to},
                                       {ui::InputEvent::Type::mouse_up, to}}) {
            e.type = type;
            e.pos = at;
            stack.handle(e);
        }
    };
    constexpr render::Point kBeside{20, 20};
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        done.clear();
        ui::ScreenStack seat;
        seat.set_original_keys([classic] { return classic; });
        std::vector<ui::SeatRow> rows = seats(4);
        rows[2].done = true;
        seat.push(std::make_unique<ui::NextPlayerScreen>(seat_art(4), rows, [&](std::uint16_t who) {
            done.push_back(who);
            return ui::Transition::stay();
        }));
        const auto fields = seat.top()->held_buttons();
        REQUIRE(fields.size() == 6);  // a line and a banner for everybody whose turn is open
        const auto middle = [](const ui::HeldButton& b) {
            return render::Point{b.field.x + b.field.w / 2, b.field.y + b.field.h / 2};
        };
        slide(seat, kBeside, middle(fields[2]));            // from beside onto the second line
        slide(seat, middle(fields[0]), middle(fields[3]));  // from the first one onto the second banner
        slide(seat, middle(fields[0]), kBeside);
        slide(seat, kBeside, {300, middle(fields[2]).y + 36});  // the one who is done
        CHECK(done == std::vector<int>{1, 1});

        done.clear();
        auto load = std::make_shared<ui::MultiplayerLoadArt>();
        load->panel = plain({400, 380}, 2);
        load->cancel = load->cancel_held = plain({90, 24}, 3);
        ui::ScreenStack list;
        list.set_original_keys([classic] { return classic; });
        list.push(std::make_unique<ui::MultiplayerLoadScreen>(
            load, ui::MultiplayerLoadScreen::Rows{},
            [&](std::size_t row) {
                done.push_back(static_cast<int>(row));
                return ui::Transition::stay();
            },
            [&] {
                done.push_back(-1);
                return ui::Transition::stay();
            }));
        const auto lines = list.top()->held_buttons();
        REQUIRE(lines.size() == 1 + ui::kMultiplayerSaveRows);
        slide(list, middle(lines[4]), kBeside);
        slide(list, middle(lines[0]), kBeside);
        CHECK(done.empty());
        slide(list, kBeside, middle(lines[4]));
        slide(list, kBeside, middle(lines[0]));
        CHECK(done == std::vector<int>{3, -1});
    }
    done.clear();
    auto humans = std::make_shared<ui::HotseatSetupArt>();
    humans->panel = plain({400, 300}, 2);
    for (auto& faces : humans->buttons) {
        faces.fill(plain({90, 24}, 4));
    }
    ui::ScreenStack box;
    box.push(std::make_unique<ui::HotseatSetupScreen>(humans, 2, 5, [&](ui::HotseatButton b) {
        done.push_back(static_cast<int>(b));
        return ui::Transition::stay();
    }));
    const auto buttons = box.top()->held_buttons();
    REQUIRE(buttons.size() == 3);
    slide(box, kBeside, {buttons[1].field.x + 5, buttons[1].field.y + 5});
    slide(box, {buttons[0].field.x + 5, buttons[0].field.y + 5}, kBeside);
    CHECK(done == std::vector<int>{1});

    auto setup = std::make_shared<ui::MultiplayerSetupArt>();
    for (auto& faces : setup->modes) {
        faces.fill(plain({120, 26}, 3));
    }
    for (auto& faces : setup->buttons) {
        faces.fill(plain({90, 24}, 4));
    }
    ui::ScreenStack kind;
    auto owned = std::make_unique<ui::MultiplayerSetupScreen>(
        setup, ui::MultiplayerMode::network,
        [](ui::MultiplayerMode, ui::MultiplayerButton) { return ui::Transition::stay(); });
    const ui::MultiplayerSetupScreen& window = *owned;
    kind.push(std::move(owned));
    const render::Rect hotseat = window.held_buttons()[static_cast<std::size_t>(ui::MultiplayerMode::hotseat)].field;
    slide(kind, {hotseat.x + 5, hotseat.y + 5}, kBeside);
    CHECK(window.mode() == ui::MultiplayerMode::network);
    slide(kind, kBeside, {hotseat.x + 5, hotseat.y + 5});
    CHECK(window.mode() == ui::MultiplayerMode::hotseat);
}
