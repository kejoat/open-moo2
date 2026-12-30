// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The list of the campaigns (#620): choosing, the difficulty, a campaign that cannot be played. No game data needed.
#include "openmoo2/ui/campaign_list_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <utility>
#include <vector>

#include "lost_press.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/campaign_stations_screen.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

namespace {

struct Started {
    std::optional<std::pair<std::size_t, std::size_t>> what{};
};

CampaignListScreen make(Started& started, std::size_t count) {
    std::vector<CampaignRow> rows;
    for (std::size_t i = 0; i < count; ++i) {
        rows.push_back({.title = "Campaign " + std::to_string(i),
                        .playable = i != 1,
                        .check = i == 1 ? std::string{} : std::string(64, 'a')});
    }
    return {nullptr, std::move(rows), "nothing", Language::english, [&started](std::size_t c, std::size_t l) {
                started.what = {c, l};
                return Transition::pop();
            }};
}

InputEvent key(Key k, char c = 0) {
    InputEvent e;
    e.type = InputEvent::Type::key_down;
    e.key = k;
    e.character = c;
    return e;
}

InputEvent mouse(InputEvent::Type type, render::Rect at, MouseButton button = MouseButton::left) {
    InputEvent e;
    e.type = type;
    e.button = button;
    e.pos = {at.x + at.w / 2, at.y + at.h / 2};
    return e;
}

}  // namespace

TEST_CASE("campaign list: keys choose the campaign and the difficulty", "[ui][campaign]") {
    Started started;
    CampaignListScreen list = make(started, 3);
    CHECK(list.chosen() == 0U);
    CHECK(list.level() == 1);
    (void)list.handle(key(Key::character, '3'));
    (void)list.handle(key(Key::down));
    CHECK(list.handle(key(Key::enter)).kind == Transition::Kind::stay);  // this one cannot be played
    CHECK_FALSE(started.what);
    (void)list.handle(key(Key::down));
    (void)list.handle(key(Key::down));  // the last one stays chosen
    CHECK(list.handle(key(Key::enter)).kind == Transition::Kind::pop);
    CHECK(started.what == std::pair<std::size_t, std::size_t>{2, 2});
    CHECK(list.handle(key(Key::escape)).kind == Transition::Kind::pop);
}

TEST_CASE("campaign list: the mouse does the same", "[ui][campaign]") {
    Started started;
    CampaignListScreen list = make(started, 12);
    (void)list.handle(mouse(InputEvent::Type::mouse_down, campaign_row_rect(4)));
    CHECK(list.chosen() == 4U);
    (void)list.handle(mouse(InputEvent::Type::mouse_down, campaign_level_rect(0)));
    CHECK(list.level() == 0);
    (void)list.handle(mouse(InputEvent::Type::mouse_down, campaign_button_rect(0)));
    CHECK_FALSE(started.what);  // buttons act when they are let go
    (void)list.handle(mouse(InputEvent::Type::mouse_up, campaign_button_rect(0)));
    CHECK(started.what == std::pair<std::size_t, std::size_t>{4, 0});
    (void)list.handle(mouse(InputEvent::Type::mouse_down, campaign_button_rect(1)));
    CHECK(list.handle(mouse(InputEvent::Type::mouse_up, campaign_button_rect(1))).kind == Transition::Kind::pop);
}

TEST_CASE("campaign list: the first campaign that can be played is chosen", "[ui][campaign]") {
    const auto chosen = [](std::vector<bool> playable) {
        std::vector<CampaignRow> rows;
        for (const bool p : playable) {
            rows.push_back({.title = "C", .playable = p});
        }
        return CampaignListScreen{nullptr, std::move(rows), "", Language::english, {}}.chosen();
    };
    CHECK(chosen({false, true, true}) == 1U);
    CHECK(chosen({false, false}) == 0U);
}

TEST_CASE("campaign list: an empty list starts nothing", "[ui][campaign]") {
    Started started;
    CampaignListScreen list = make(started, 0);
    CHECK_FALSE(list.chosen());
    CHECK(list.handle(key(Key::enter)).kind == Transition::Kind::stay);
    (void)list.handle(mouse(InputEvent::Type::mouse_down, campaign_row_rect(0)));
    CHECK_FALSE(list.chosen());
    CHECK_FALSE(started.what);
}

TEST_CASE("lost press: list of the campaigns (#1507)", "[ui][lost-press]") {
    std::vector<CampaignRow> rows(30, CampaignRow{.title = "Campaign"});
    int acts = 0;
    lost_press::check<CampaignListScreen>(
        [&] {
            return std::make_unique<CampaignListScreen>(nullptr, rows, "nothing", Language::english,
                                                        [&acts](std::size_t, std::size_t) {
                                                            ++acts;
                                                            return Transition::pop();
                                                        });
        },
        {.acts = [&acts] { return acts; }});
}

TEST_CASE("campaign list: the check number is read in groups of four", "[ui][campaign]") {
    CHECK(grouped_check_number("0123456789abcdef", 12) == "0123 4567 89ab");
    CHECK(grouped_check_number("0123456789") == "0123 4567 89");
    CHECK(grouped_check_number("").empty());
}

TEST_CASE("campaign list: D and a click on the short check number open the whole one", "[ui][campaign]") {
    Started started;
    CampaignListScreen list = make(started, 3);
    std::vector<std::size_t> asked;
    list.offer_check([&asked](std::size_t campaign) {
        asked.push_back(campaign);
        return Transition::stay();
    });
    const render::Rect number = campaign_check_rect();
    (void)list.handle(key(Key::character, 'd'));
    (void)list.handle(mouse(InputEvent::Type::mouse_down, number));
    CHECK(list.handle(mouse(InputEvent::Type::mouse_down, number, MouseButton::right)).kind == Transition::Kind::stay);
    CHECK(asked == std::vector<std::size_t>{0, 0, 0});
    CHECK(list.click_sound({number.x + 1, number.y + 1}) == ClickSound::field);
    // A campaign that could not be read has no number: nothing to open, and the right click goes back as everywhere.
    (void)list.handle(key(Key::down));
    (void)list.handle(key(Key::character, 'd'));
    (void)list.handle(mouse(InputEvent::Type::mouse_down, number));
    CHECK(asked.size() == 3);
    CHECK(list.click_sound({number.x + 1, number.y + 1}) == ClickSound::none);
    CHECK(list.handle(mouse(InputEvent::Type::mouse_down, number, MouseButton::right)).kind == Transition::Kind::pop);
}

TEST_CASE("campaign list: a long description ends in dots and opens whole (needs MOO2_LBX_DIR)",
          "[ui][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    Assets assets(files);
    const auto art = load_metal_art(assets);
    REQUIRE(art);
    std::string words;
    while (words.size() < 3900) {
        words += "another word ";
    }
    for (const Language language : {Language::english, Language::german}) {
        std::vector<CampaignRow> rows{{.title = "Long", .summary = words}, {.title = "Short", .summary = "Short."}};
        CampaignListScreen list{*art, std::move(rows), "nothing", language, {}};
        std::string read;
        list.offer_read([&read](const std::string&, const std::string& text) {
            read = text;
            return Transition::stay();
        });
        Surface surface;
        surface.set_palette((*art)->palette);
        list.draw(surface);
        CHECK(list.cut());
        (void)list.handle(key(Key::character, 'r'));
        CHECK(read == words);
        read.clear();
        (void)list.handle(mouse(InputEvent::Type::mouse_down, campaign_summary_rect()));
        CHECK(read == words);
        read.clear();
        (void)list.handle(key(Key::down));
        list.draw(surface);
        CHECK_FALSE(list.cut());
        (void)list.handle(key(Key::character, 'r'));
        (void)list.handle(mouse(InputEvent::Type::mouse_down, campaign_summary_rect()));
        CHECK(read.empty());
    }
}

TEST_CASE("campaign list: what was begun has two buttons, only where there is something (#2103)", "[ui][campaign]") {
    std::vector<CampaignRow> rows{{.title = "new"},
                                  {.title = "begun", .stands = "Map 2: Storm", .stations = true},
                                  {.title = "over", .stations = true},
                                  {.title = "gone", .playable = false, .stands = "Choice", .stations = true}};
    CampaignListScreen list{nullptr, std::move(rows), "", Language::english, {}};
    std::vector<std::pair<char, std::size_t>> asked;
    const auto note = [&asked](char what) {
        return [&asked, what](std::size_t campaign) {
            asked.emplace_back(what, campaign);
            return Transition::stay();
        };
    };
    const auto click = [&list](std::size_t button) {
        (void)list.handle(mouse(InputEvent::Type::mouse_down, campaign_button_rect(button)));
        (void)list.handle(mouse(InputEvent::Type::mouse_up, campaign_button_rect(button)));
    };
    const render::Rect go_on = campaign_button_rect(4);
    CHECK(list.click_sound({go_on.x + 5, go_on.y + 5}) != ClickSound::button);  // not offered: no button there
    (void)list.handle(key(Key::character, 'w'));
    list.offer_runs({.go_on = note('w'), .stations = note('s')});
    for (std::size_t row = 0; row < 4; ++row) {
        click(4);
        click(5);
        (void)list.handle(key(Key::character, 'w'));
        (void)list.handle(key(Key::character, 's'));
        (void)list.handle(key(Key::down));
    }
    using Asked = std::vector<std::pair<char, std::size_t>>;
    CHECK(asked ==
          Asked{{'w', 1}, {'s', 1}, {'w', 1}, {'s', 1}, {'s', 2}, {'s', 2}, {'w', 3}, {'s', 3}, {'w', 3}, {'s', 3}});
}

TEST_CASE("campaign stations: keys and mouse take a line", "[ui][campaign]") {
    std::vector<std::size_t> taken;
    const auto make_window = [&taken] {
        std::vector<StationRow> rows(20, StationRow{.title = "Map 1"});
        rows.front().go_on = true;
        return CampaignStationsScreen{nullptr, "Title", std::move(rows), Language::english, [&taken](std::size_t row) {
                                          taken.push_back(row);
                                          return Transition::stay();
                                      }};
    };
    CampaignStationsScreen window = make_window();
    (void)window.handle(key(Key::up));  // the first one stays chosen
    (void)window.handle(key(Key::enter));
    (void)window.handle(key(Key::down));
    (void)window.handle(key(Key::enter));
    (void)window.handle(mouse(InputEvent::Type::mouse_down, station_row_rect(5)));
    (void)window.handle(mouse(InputEvent::Type::mouse_down, station_button_rect(0)));
    (void)window.handle(mouse(InputEvent::Type::mouse_up, station_button_rect(0)));
    CHECK(taken == std::vector<std::size_t>{0, 1, 5});
    for (int n = 0; n < 40; ++n) {
        (void)window.handle(key(Key::down));
    }
    CHECK(window.chosen() == 19);
    CHECK(window.handle(key(Key::escape)).kind == Transition::Kind::pop);
    CHECK(window.handle(mouse(InputEvent::Type::mouse_down, station_row_rect(2), MouseButton::right)).kind ==
          Transition::Kind::pop);
    (void)window.handle(mouse(InputEvent::Type::mouse_down, station_button_rect(1)));
    CHECK(window.handle(mouse(InputEvent::Type::mouse_up, station_button_rect(1))).kind == Transition::Kind::pop);
}

TEST_CASE("lost press: stations of a campaign (#1507)", "[ui][lost-press]") {
    const std::vector<StationRow> rows(30, StationRow{.title = "Map"});
    int acts = 0;
    lost_press::check<CampaignStationsScreen>(
        [&] {
            return std::make_unique<CampaignStationsScreen>(nullptr, "Title", rows, Language::english,
                                                            [&acts](std::size_t) {
                                                                ++acts;
                                                                return Transition::pop();
                                                            });
        },
        {.acts = [&acts] { return acts; }});
}

TEST_CASE("campaign list: the light and Enter are at the button of Tab or at the line, never at both (#2459)",
          "[ui][campaign]") {
    Started started;
    CampaignListScreen list = make(started, 4);
    (void)list.handle(key(Key::down));
    (void)list.handle(key(Key::down));
    const auto line = [&list] { return list.mark_fields().chosen; };
    const auto on_row = line();
    REQUIRE(on_row);
    const render::Rect back = campaign_button_rect(1);
    const auto to_back = [&] {
        for (int n = 0; n < 6 && line() != back; ++n) {
            (void)list.handle(key(Key::tab));
        }
        REQUIRE(line() == back);
    };
    to_back();
    CHECK(list.handle(key(Key::enter)).kind == Transition::Kind::pop);
    CHECK_FALSE(started.what);

    // Whatever leaves the button gives the light back to the line, and Enter starts that campaign.
    const auto starts = [&](std::size_t campaign) {
        CHECK(line() != back);
        started.what.reset();
        (void)list.handle(key(Key::enter));
        CHECK(started.what == std::pair<std::size_t, std::size_t>{campaign, 1});
    };
    (void)list.handle(key(Key::down));
    starts(3);
    to_back();
    (void)list.handle(mouse(InputEvent::Type::mouse_down, campaign_row_rect(2)));
    CHECK(line() == on_row);
    starts(2);
    to_back();
    (void)list.handle(mouse(InputEvent::Type::mouse_move, campaign_level_rect(1)));
    starts(2);
    // Also an arrow that has no further line to go to (#2604).
    (void)list.handle(key(Key::down));
    to_back();
    (void)list.handle(key(Key::down));
    starts(3);
    for (int n = 0; n < 3; ++n) {
        (void)list.handle(key(Key::up));
    }
    to_back();
    (void)list.handle(key(Key::up));
    starts(0);
    for (int n = 0; n < 2; ++n) {
        (void)list.handle(key(Key::down));
    }
    // A hand that rests while the picture gets another size is no movement.
    to_back();
    InputEvent rests = mouse(InputEvent::Type::mouse_move, campaign_level_rect(1));
    rests.rests = true;
    (void)list.handle(rests);
    CHECK(line() == back);
}
