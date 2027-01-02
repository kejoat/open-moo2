// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The room of a network game in words and with its buttons (#2766): every state of a seat, both languages, what a click
// and a key do. And its pictures with the player's data: MOO2_LBX_DIR names the folder, OPENMOO2_PICTURES_DIR a
// git-ignored one that gets them in every size the program has.
#include "../../src/app/src/net_room_window.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "../ui/galaxy_fixture.hpp"
#include "../ui/lost_press.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/net/word_door.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/net_room_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

using Room = app::NetRoom;
using Who = Room::Who;
using Block = Room::Block;
using Action = ui::NetRoomAction;
using Type = ui::InputEvent::Type;

constexpr net::Millis kNow = 10'000'000, kMinute = 60'000;
constexpr const char* kPlace = "192.168.1.20 : 47624";

Room::Seat seat(std::uint8_t empire, Who who, Room::Buttons buttons = {}) {
    Room::Seat out;
    out.person = {.empire = empire,
                  .name = "Person " + std::to_string(empire),
                  .race = "Race " + std::to_string(empire),
                  .race_picture = empire,
                  .banner = empire};
    out.who = who;
    out.buttons = buttons;
    return out;
}

// One seat in each of the four states the pictures show.
Room four_seats() {
    Room room;
    room.seats = {seat(0, Who::mine), seat(1, Who::here, {.remove = Block::none}),
                  seat(2, Who::gone, {.remove = Block::none, .new_code = Block::none, .play_for = Block::none}),
                  seat(3, Who::free, {.new_code = Block::none, .mine = Block::none})};
    room.seats[2].gone_since = kNow - 3 * kMinute;
    room.seats[3].code = "KRTMABCD";
    room.computers = 4;
    room.begin = Block::free;
    return room;
}

ui::InputEvent mouse(Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.button = ui::MouseButton::left;
    e.pos = at;
    return e;
}
render::Point middle(const render::Rect& r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

// The room on a screen without pictures; what is pressed is noted.
struct Shown {
    explicit Shown(Room shown)
        : room(std::move(shown)),
          screen(
              std::make_shared<ui::NetRoomArt>(),
              [this] { return app::net_room_view(room, kPlace, kNow, Language::english); },
              [this](Action action, std::optional<std::uint16_t> empire) {
                  pressed.emplace_back(action, empire);
                  return ui::Transition::stay();
              }) {}
    void click(const render::Rect& on) {
        (void)screen.handle(mouse(Type::mouse_down, middle(on)));
        (void)screen.handle(mouse(Type::mouse_up, middle(on)));
    }
    Room room;
    std::vector<std::pair<Action, std::optional<std::uint16_t>>> pressed{};
    ui::NetRoomScreen screen;
};

}  // namespace

TEST_CASE("network room window: every state has its words in both languages (#2766)", "[app][net]") {
    std::set<std::string> english, german;
    for (const Who who : {Who::free, Who::mine, Who::joining, Who::here, Who::gone, Who::stand_in, Who::back}) {
        Room room;
        room.seats = {seat(1, who)};
        const auto en = app::net_room_view(room, kPlace, kNow, Language::english);
        const auto de = app::net_room_view(room, kPlace, kNow, Language::german);
        REQUIRE(en.seats.size() == 1);
        CHECK_FALSE(en.seats[0].state.empty());
        CHECK_FALSE(de.seats[0].state.empty());
        english.insert(en.seats[0].state);
        german.insert(de.seats[0].state);
        CHECK(en.seats[0].there == (who == Who::here || who == Who::mine));
        CHECK(en.seats[0].name == "Person 1");
        CHECK(en.seats[0].race_name == "Race 1");
        CHECK(en.place.ends_with(kPlace));
    }
    CHECK(english.size() == 7);  // no two states look alike
    CHECK(german.size() == 7);
}

TEST_CASE("network room window: how long somebody is gone, the code and the warning (#2766)", "[app][net]") {
    Room room = four_seats();
    const auto more = [&](std::size_t n, Language language = Language::english) {
        return app::net_room_view(room, kPlace, kNow, language).seats.at(n).more;
    };
    CHECK(more(2) == "for 3 minutes");
    CHECK(more(2, Language::german) == "seit 3 Minuten");
    room.seats[2].gone_since = kNow - kMinute;
    CHECK(more(2) == "for one minute");
    room.seats[2].gone_since = kNow - kMinute + 1;
    CHECK(more(2) == "for less than a minute");
    room.seats[2].gone_since = kNow + 5;  // a clock that was read before the line ended
    CHECK(more(2) == "for less than a minute");
    CHECK(more(3) == "free");
    CHECK(more(1).empty());
    room.seats[1].other_data = true;
    CHECK(more(1) == "has other game data");
}

TEST_CASE("network room window: the code stands large in two groups, and wrong ones are told (#2595)", "[app][net]") {
    Room room = four_seats();
    const auto view = [&room](Language language = Language::english) {
        return app::net_room_view(room, kPlace, kNow, language);
    };
    CHECK(view().seats.at(3).state == "KRTM ABCD");
    CHECK(view().battles.starts_with("Each code is for one seat"));
    // Below the number from which the page warns nothing is said: somebody has mistyped it.
    room.seats[3].wrong_codes = net::WordHost::kWarnFrom - 1;
    CHECK(view().seats.at(3).more == "free");
    CHECK(view().battles.starts_with("Each code is for one seat"));
    room.seats[3].wrong_codes = 23;
    CHECK(view().seats.at(3).state == "KRTM ABCD");
    CHECK(view().seats.at(3).more == "23 wrong codes");
    CHECK(view(Language::german).seats.at(3).more == "23 falsche Codes");
    CHECK(view().battles.starts_with("Somebody is guessing codes"));
    // Closed: no code, and the same button offers the seat again.
    room.seats[3].wrong_codes = net::WordHost::kWrongOfWord;
    room.seats[3].closed = true;
    room.seats[3].code.reset();
    CHECK(view().seats.at(3).state == "closed");
    CHECK(view(Language::german).seats.at(3).state == "zu");
    CHECK(view().battles.starts_with("Too many wrong codes"));
    REQUIRE(view().seats.at(3).buttons.size() == 2);
    CHECK(view().seats.at(3).buttons[0].action == Action::new_code);
    CHECK(view().seats.at(3).buttons[0].word == "Offer again");
    // Somebody here plays a seat that nobody has: its code stands there all the same.
    room.seats[3] = seat(3, Who::stand_in, {.new_code = Block::none});
    room.seats[3].code = "KRTMABCD";
    CHECK(view().seats.at(3).state == "is played for");
    CHECK(view().seats.at(3).more == "Code KRTM ABCD");
}

TEST_CASE("network room window: seats that cannot be remembered are named (#2766)", "[app][net]") {
    Room room = four_seats();
    room.seats[3].code.reset();  // everybody is in
    CHECK(app::net_room_view(room, kPlace, kNow, Language::english).battles.find("are calculated") !=
          std::string::npos);
    room.unkept = true;
    CHECK(app::net_room_view(room, kPlace, kNow, Language::english).battles.starts_with("Seats not remembered"));
    CHECK(app::net_room_view(room, kPlace, kNow, Language::german).battles.starts_with("Plätze nicht gemerkt"));
    room.may_return = true;
    CHECK(app::net_room_view(room, kPlace, kNow, Language::english).battles.find("removed") != std::string::npos);
    CHECK(app::net_room_view(room, kPlace, kNow, Language::german).battles.find("Entfernte") != std::string::npos);
}

TEST_CASE("network room window: where the game is open and for whom (#2595)", "[app][net]") {
    Room room = four_seats();
    const auto view = [&room](Language language) { return app::net_room_view(room, kPlace, kNow, language); };
    CHECK(view(Language::english).title == "Game in the home network");
    CHECK(view(Language::english).place.starts_with("Address for the others"));
    CHECK_FALSE(view(Language::english).place_button);
    room.can_change = true;
    REQUIRE(view(Language::english).place_button);
    CHECK(view(Language::english).place_button->action == Action::who);
    CHECK(view(Language::german).place_button->word == "Ändern");
    room.others = true;
    CHECK(view(Language::english).title == "Game over the internet");
    CHECK(view(Language::german).title == "Spiel übers Internet");
    // People of other homes do not get far with the address at home, but with the one of a network between homes.
    CHECK(view(Language::english).place.starts_with("Address in your home network"));
    CHECK(view(Language::german).place.starts_with("Adresse in deinem Heimnetz"));
    CHECK(app::net_room_view(room, "100.64.1.2:47624", kNow, Language::english).place.starts_with("Address for the"));
    room.moved = true;
    CHECK(view(Language::english).battles.find("new address") != std::string::npos);
    CHECK(view(Language::german).battles.find("neue Adresse") != std::string::npos);
    for (bool* const nobody : {&room.failed, &room.lost}) {
        *nobody = true;
        CHECK(view(Language::english).place.ends_with("none now"));
        CHECK(view(Language::german).place.ends_with("gerade keine"));
        CHECK(view(Language::english).battles.starts_with("Nobody can join now"));
        CHECK(view(Language::german).battles.starts_with("Gerade kann niemand beitreten"));
    }
    CHECK(view(Language::english).battles.find("with CHANGE") != std::string::npos);
    room.lost = room.failed = room.moved = false;
    room.shut = true;
    CHECK(view(Language::english).battles.starts_with("Another game"));
    CHECK(view(Language::german).battles.starts_with("Ein anderes Spiel"));
    room.alone = true;
    CHECK(view(Language::english).battles.find("in no network") != std::string::npos);
    CHECK(view(Language::german).battles.find("in keinem Netz") != std::string::npos);

    // The title at the computer of a guest goes by the address he has called.
    app::GuestRoom guest;
    for (const auto& [place, title] : {std::pair{"192.168.1.20:47624", "Game in the home network"},
                                       std::pair{"203.0.113.7:47624", "Game over the internet"}}) {
        guest.place = place;
        CHECK(app::guest_room_view(guest, Language::english).title == title);
    }
}

TEST_CASE("network room window: the last refusal that says something, by our sentences alone (#2766)", "[app][net]") {
    Room room = four_seats();
    CHECK(app::net_room_view(room, kPlace, kNow, Language::english).refused.empty());
    const app::ListDifference program = app::program_difference("1.0 build a", "0.9 build b");
    room.refused = {{.why = net::Ended::cut}, {.why = net::Ended::other_version, .differences = {program}}};
    const std::string said = app::net_room_view(room, kPlace, kNow, Language::english).refused;
    CHECK(said == "Somebody could not join. " + app::difference_text(program, Language::english));
    CHECK(said.find("1.0 build a") != std::string::npos);  // both versions are named
    CHECK(said.find("0.9 build b") != std::string::npos);
    room.refused.insert(room.refused.begin(), {.why = net::Ended::no_seat});
    CHECK(app::net_room_view(room, kPlace, kNow, Language::german).refused ==
          "Jemand kam nicht herein. Es ist kein Platz frei.");
}

TEST_CASE("network room window: a refusal names what the host has, and of the guest only a plain version (#2766)",
          "[app][net]") {
    const std::string made_up = "a-name.made-up";
    app::GameList host, guest;
    host.version = guest.version = "0.168.0";
    host.build = guest.build = "3f2a91c04d";
    host.ruleset = "classic-1.31";
    host.rules_hash = std::string(64, 'a');
    host.mods = {{.id = "own.mod", .version = "1.2", .sha256 = std::string(64, 'b')},
                 {.id = "second", .version = "3", .sha256 = std::string(64, 'c')}};
    host.campaign = app::ListedPart{.id = "story", .version = "2", .sha256 = std::string(64, 'd')};
    guest.version = made_up;
    guest.build = made_up;
    guest.ruleset = made_up;
    guest.rules_hash = std::string(64, 'e');
    guest.mods = {{.id = "own.mod", .version = made_up, .sha256 = std::string(64, 'f')},
                  {.id = made_up, .version = made_up, .sha256 = std::string(64, 'f')}};
    guest.campaign = app::ListedPart{.id = made_up, .version = made_up, .sha256 = std::string(64, 'f')};
    const auto told = [&](Language language) {
        std::vector<std::string> out;
        for (const app::ListDifference& d : app::compare_lists(host, guest)) {
            out.push_back(app::refusal_text({.why = net::Ended::other_parts, .differences = {d}}, language));
        }
        return out;
    };
    std::string all;
    for (const Language language : {Language::english, Language::german}) {
        for (const std::string& text : told(language)) {
            INFO(text);
            CHECK_FALSE(text.empty());
            CHECK(text.find(made_up) == std::string::npos);
            CHECK(text.find("eeeeeeee") == std::string::npos);
            all += text + "\n";
        }
    }
    for (const char* own : {"0.168.0", "classic-1.31", "own.mod", "1.2", "second", "story"}) {
        CAPTURE(own);
        CHECK(all.find(own) != std::string::npos);
    }
    // A campaign only the guest has.
    host.campaign.reset();
    for (const std::string& text : told(Language::english)) {
        CHECK(text.find(made_up) == std::string::npos);
    }
    // Two programs of ours: both are named, as before.
    const app::ListDifference ours = app::program_difference("0.168.0 build 3f2a91c04d", "0.166.2 build 77b0e4a1c9");
    CHECK(app::refusal_text({.why = net::Ended::other_version, .differences = {ours}}, Language::english)
              .find("0.166.2 build 77b0e4a1c9") != std::string::npos);
}

TEST_CASE("network room window: each state offers its buttons, dark while a turn runs (#2766)", "[app][net]") {
    Shown s(four_seats());
    using Seat = std::optional<std::uint16_t>;
    const std::set<std::pair<Action, Seat>> expected{
        {Action::remove, 1}, {Action::remove, 2}, {Action::new_code, 2}, {Action::new_code, 3}, {Action::mine, 3}};
    for (const Action action : {Action::remove, Action::new_code, Action::mine}) {
        for (std::uint16_t empire = 0; empire < 4; ++empire) {
            CAPTURE(static_cast<int>(action), empire);
            const auto place = s.screen.place_of(action, empire);
            REQUIRE(place.has_value() == expected.contains({action, empire}));
            if (place) {
                s.click(*place);
                REQUIRE(s.pressed.size() == 1);
                CHECK(s.pressed.back() == std::pair{action, Seat{empire}});
                s.pressed.clear();
            }
        }
    }
    // BEGIN is dark while a seat is free, the two others never.
    s.click(*s.screen.place_of(Action::begin));
    CHECK(s.pressed.empty());
    s.click(*s.screen.place_of(Action::settings));
    s.click(*s.screen.place_of(Action::close));
    CHECK(s.pressed.size() == 2);
    s.pressed.clear();
    CHECK(s.screen.mark_fields().places.size() == 7);  // the keyboard goes to what can be pressed
    s.room.begin = Block::none;
    (void)s.screen.tick();
    s.click(*s.screen.place_of(Action::begin));
    CHECK(s.pressed.size() == 1);

    s.pressed.clear();
    constexpr Block kRuns = Block::turn_running;
    for (Room::Seat& each : s.room.seats) {
        each.buttons = {kRuns, kRuns, kRuns, kRuns};
    }
    s.room.begin = kRuns;
    (void)s.screen.tick();
    s.click(*s.screen.place_of(Action::remove, 1));
    s.click(*s.screen.place_of(Action::begin));
    CHECK(s.pressed.empty());
    CHECK(s.screen.mark_fields().places.size() == 2);
}

TEST_CASE("network room window: a click counts only for the button it began on (#2766)", "[app][net]") {
    Shown s(four_seats());
    const render::Rect remove = *s.screen.place_of(Action::remove, 1);
    const render::Rect other = *s.screen.place_of(Action::remove, 2);
    (void)s.screen.handle(mouse(Type::mouse_down, middle(remove)));
    (void)s.screen.handle(mouse(Type::mouse_up, middle(other)));
    CHECK(s.pressed.empty());
    // The person goes while the button is held: at its place stands another one now.
    (void)s.screen.handle(mouse(Type::mouse_down, middle(other)));
    s.room.seats[2] = seat(2, Who::here, {.remove = Block::none});
    (void)s.screen.tick();
    (void)s.screen.handle(mouse(Type::mouse_up, middle(other)));
    CHECK(s.pressed.empty());
    // The window loses the press.
    (void)s.screen.handle(mouse(Type::mouse_down, middle(remove)));
    s.screen.press_lost();
    (void)s.screen.handle(mouse(Type::mouse_up, middle(remove)));
    CHECK(s.pressed.empty());
    ui::InputEvent escape;
    escape.type = Type::key_down;
    escape.key = ui::Key::escape;
    (void)s.screen.handle(escape);
    CHECK(s.pressed == std::vector<std::pair<Action, std::optional<std::uint16_t>>>{{Action::close, std::nullopt}});
}

TEST_CASE("lost press: the room of a network game (#1507, #2766)", "[ui][lost-press][net]") {
    int acts = 0;
    const auto make = [&acts] {
        return std::make_unique<ui::NetRoomScreen>(
            std::make_shared<ui::NetRoomArt>(),
            [] { return app::net_room_view(four_seats(), kPlace, kNow, Language::english); },
            [&acts](Action, std::optional<std::uint16_t>) {
                ++acts;
                return ui::Transition::pop();
            });
    };
    const auto screen = make();
    lost_press::check<ui::NetRoomScreen>(
        make, {.points = {middle(*screen->place_of(Action::remove, 1)), middle(*screen->place_of(Action::close))},
               .acts = [&acts] { return acts; },
               .shows = lost_press::nothing});
}

TEST_CASE("network room window: more seats than have room are scrolled by the wheel (#2766)", "[app][net]") {
    Room room = four_seats();
    room.seats.clear();
    for (std::uint8_t e = 0; e < 13; ++e) {
        room.seats.push_back(seat(e, Who::here, {.remove = Block::none}));
    }
    Shown s(std::move(room));
    const std::size_t seen = s.screen.seats_in_sight();
    REQUIRE(seen >= 8);  // a new game has no more people
    REQUIRE(seen < 13);
    CHECK(s.screen.place_of(Action::remove, 0));
    CHECK_FALSE(s.screen.place_of(Action::remove, 12));
    ui::InputEvent wheel;
    wheel.type = Type::mouse_wheel;
    wheel.wheel = -100;
    (void)s.screen.handle(wheel);
    CHECK(s.screen.first_seat() == 13 - seen);
    CHECK_FALSE(s.screen.place_of(Action::remove, 0));
    CHECK(s.screen.place_of(Action::remove, 12));
    s.room.seats.resize(3);  // another game was loaded
    (void)s.screen.tick();
    CHECK(s.screen.first_seat() == 0);
}

TEST_CASE("network room window: the refusal keeps every word that has room (#2766)", "[app][net]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-room-words"));
    REQUIRE(files.error().empty());
    ui::Assets assets(files);
    const auto fonts = assets.fonts();
    REQUIRE(fonts.has_value());
    CHECK(ui::net_room_lines(**fonts, "").empty());
    // One word more each time: whole as long as two lines are enough, then dots at the end and never in the middle.
    bool cut = false;
    std::string text;
    for (int n = 0; n < 200; ++n) {
        text += (text.empty() ? "" : " ") + std::string(static_cast<std::size_t>(1 + n % 7), 'A');
        const auto lines = ui::net_room_lines(**fonts, text);
        REQUIRE(lines.size() <= 2);
        for (const std::string& line : lines) {
            CHECK(render::text_width(**fonts, {.font = 2}, line) <= 520);  // as it is drawn, so nothing is cut there
        }
        const std::string shown = lines.size() == 1 ? lines[0] : lines[0] + " " + lines[1];
        if (shown == text) {
            CHECK_FALSE(cut);
            continue;
        }
        cut = true;
        CHECK(shown.ends_with("..."));
        CHECK(text.starts_with(shown.substr(0, shown.size() - 3)));
    }
    CHECK(cut);
}

namespace {

// The window's picture, every dot `times` as large.
void keep(ui::ScreenStack& stack, const std::string& name, std::int32_t times) {
    const std::string folder = content::environment_variable("OPENMOO2_PICTURES_DIR");
    if (folder.empty()) {
        return;
    }
    ui::Surface surface;
    stack.draw(surface);
    const formats::Palette palette = surface.rgb_palette();
    const std::int32_t w = surface.pixels().width(), h = surface.pixels().height();
    std::vector<std::uint8_t> rgb;
    for (std::int32_t y = 0; y < h * times; ++y) {
        for (std::int32_t x = 0; x < w * times; ++x) {
            const formats::Rgb c = palette.colors[surface.pixels().at({x / times, y / times})];
            rgb.insert(rgb.end(), {c.r, c.g, c.b});
        }
    }
    const auto png =
        formats::encode_png_rgb(static_cast<std::uint32_t>(w * times), static_cast<std::uint32_t>(h * times), rgb);
    std::ofstream(content::from_utf8(folder) / (name + ".png"), std::ios::binary)
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
}

}  // namespace

// The names are made up here, as long as a player may write them.
TEST_CASE("network room window: the metal box with the player's data (#2766, needs MOO2_LBX_DIR)", "[app][net][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    REQUIRE(files.error().empty());
    ui::Assets assets(files);
    Room room = four_seats();
    room.can_change = true;
    const std::vector<std::pair<std::string, std::string>> people{
        {"Anna", "First race"}, {"Ben", "Second race"}, {"Cleopatra", "Third race"}, {"Dorothea-Marie", "Fourth race"}};
    for (std::size_t n = 0; n < people.size(); ++n) {
        room.seats[n].person.name = people[n].first;
        room.seats[n].person.race = people[n].second;
    }
    room.refused = {{.why = net::Ended::other_version,
                     .differences = {app::program_difference("0.168.0 build 3f2a91c04d", "0.166.2 build 77b0e4a1c9")}}};
    Room full = room;
    for (std::uint8_t e = 4; e < 8; ++e) {
        full.seats.push_back(
            seat(e, e % 2 == 0 ? Who::here : Who::free,
                 e % 2 == 0 ? Room::Buttons{.remove = Block::none} : Room::Buttons{.mine = Block::none}));
    }
    // A new game: whoever comes has no race yet, and a free seat has three buttons beside its code. And what the room
    // says when somebody guesses, and when a seat is closed.
    Room fresh = room;
    fresh.to_be = fresh.can_add = true;
    fresh.seats[0].buttons = {.choose = Block::none};
    for (const std::size_t n : {std::size_t{2}, std::size_t{3}}) {
        fresh.seats[n] = seat(static_cast<std::uint8_t>(n), Who::free,
                              {.remove = Block::none, .new_code = Block::none, .mine = Block::none});
        fresh.seats[n].person.chosen = false;
        fresh.seats[n].code = n == 2 ? "WWWWWWWW" : "KRTMABCD";  // the widest one there can be
    }
    Room guessed = fresh;
    guessed.seats[3].wrong_codes = 1723;
    guessed.others = true;
    Room closed = room;
    closed.seats[3].code.reset();
    closed.seats[3].closed = true;
    closed.seats[3].wrong_codes = net::WordHost::kWrongOfWord;
    for (const Language language : {Language::english, Language::german}) {
        const std::string end = language == Language::german ? "de" : "en";
        const auto open = [&](const Room& shown) {
            const auto view = app::net_room_view(shown, kPlace, kNow, language);
            auto art = ui::load_net_room_art(assets, view.seats);
            INFO((art ? std::string{} : art.error()));
            REQUIRE(art.has_value());
            // Both versions stand there with every word.
            const auto lines = ui::net_room_lines(*(*art)->base.fonts, view.refused);
            REQUIRE(lines.size() == 2);
            CHECK(lines[0] + " " + lines[1] == render::utf8_to_font_text(view.refused));
            Room told = shown;
            told.unkept = true;
            told.may_return = shown.seats.size() > 4;  // either sentence has room in one line
            CHECK(ui::net_room_lines(*(*art)->base.fonts, app::net_room_view(told, kPlace, kNow, language).battles)
                      .size() == 1);
            CHECK(ui::net_room_lines(*(*art)->base.fonts, view.battles).size() == 1);
            for (const auto& [alone, lost, failed, moved] :
                 {std::tuple{false, false, false, false}, std::tuple{false, false, false, true},
                  std::tuple{false, false, true, true}, std::tuple{false, true, true, true},
                  std::tuple{true, true, true, true}}) {
                told.shut = true;
                told.alone = alone;
                told.lost = lost;
                told.failed = failed;
                told.moved = moved;
                CHECK(ui::net_room_lines(*(*art)->base.fonts, app::net_room_view(told, kPlace, kNow, language).battles)
                          .size() == 1);
            }
            const auto fonts = (*art)->base.fonts;
            auto screen = std::make_unique<ui::NetRoomScreen>(
                std::move(*art), [view] { return view; },
                [](Action, std::optional<std::uint16_t>) { return ui::Transition::stay(); });
            // The longest address ends before CHANGE, with room between them (#3016).
            for (const char* const place : {"192.168.178.120:47624", "172.28.208.200:47624", "192.168.200.200:47624"}) {
                for (const bool others : {false, true}) {
                    told.others = others;
                    told.alone = told.lost = told.failed = false;
                    const auto long_view = app::net_room_view(told, place, kNow, language);
                    const std::int32_t wide =
                        render::text_width(*fonts, {.font = 3}, render::utf8_to_font_text(long_view.place));
                    const auto button = screen->place_of(Action::who);
                    REQUIRE(button.has_value());
                    CAPTURE(long_view.place, wide);
                    CHECK(wide <= ui::NetRoomScreen::kPlaceRoom);
                    CHECK(ui::NetRoomScreen::place_middle(true) + wide / 2 + 6 <= button->x);
                    CHECK(ui::NetRoomScreen::place_middle(true) - wide / 2 >= 60);
                }
            }
            for (const auto& seat : view.seats) {  // a code in the large letters ends before the first button
                if (const auto first = screen->place_of(Action::remove, seat.empire);
                    first && seat.buttons.size() > 2) {
                    CHECK(ui::NetRoomScreen::kCodeLeft + render::text_width(*fonts, {.font = 4}, seat.state) <=
                          first->x);
                }
            }
            return screen;
        };
        // The window, the picture it gets, and how large a dot of it is.
        struct Window {
            const char* name;
            render::Size canvas;
            std::int32_t times;
        };
        for (const Window& window : {Window{"640x480", {640, 480}, 1}, Window{"1280x540", {1280, 540}, 1},
                                     Window{"1920x1080", {960, 540}, 2}, Window{"5120x2160", {1280, 540}, 4}}) {
            ui::ScreenStack stack;
            stack.set_fade_speed(0);
            stack.set_canvas(window.canvas);
            stack.push(open(room));
            CHECK(stack.picture_size() == window.canvas);
            keep(stack, std::format("room-{}-{}", end, window.name), window.times);
            stack.push(open(fresh));
            keep(stack, std::format("room-new-{}-{}", end, window.name), window.times);
        }
        for (const auto& [shown, name] : {std::pair{&guessed, "guessed"}, std::pair{&closed, "closed"}}) {
            ui::ScreenStack stack;
            stack.set_fade_speed(0);
            stack.set_canvas({1280, 540});
            stack.push(open(*shown));
            keep(stack, std::format("room-{}-{}", end, name), 1);
        }
        ui::ScreenStack stack;
        stack.set_fade_speed(0);
        stack.push(open(full));
        keep(stack, std::format("room-{}-eight", end), 1);

        // The console with the buttons of this computer, two of them dark. Every word stands on its button.
        auto art = ui::load_multiplayer_art(assets);
        REQUIRE(art.has_value());
        auto face = ui::load_net_button_art(assets, art->palette);
        REQUIRE(face.has_value());
        auto drawn = std::make_shared<ui::ButtonArt>(**face);
        std::size_t words = 0;
        drawn->drawn = [&words](std::string_view /*label*/, render::Rect button, std::int32_t width) {
            ++words;
            CHECK(width <= button.w - 8);
        };
        auto console = std::make_unique<ui::HandOverScreen>(std::move(*art), std::string{}, std::uint8_t{0}, "");
        const bool german = language == Language::german;
        console->tell([german] {
            ui::OthersView view{.title = german ? "Sternzeit 3503.4" : "Stardate 3503.4",
                                .line = german ? "Ben spielt" : "Ben is playing"};
            view.rows = {{.banner = 0, .name = "Anna", .state = german ? "fertig" : "done"},
                         {.banner = 1, .name = "Ben", .state = german ? "spielt" : "is playing", .strong = true},
                         {.banner = 2, .name = "Cleopatra", .state = german ? "nicht da" : "gone"},
                         {.banner = 3, .name = "Dorothea-Marie", .state = german ? "wartet" : "waits"}};
            return view;
        });
        console->offer(
            drawn,
            [language] {
                std::vector<ui::ConsoleButton> buttons;
                for (const std::string& word : app::console_words(language)) {
                    buttons.push_back({.word = word, .enabled = buttons.size() < 3});
                }
                return buttons;
            },
            [](std::size_t) { return ui::Transition::stay(); });
        ui::ScreenStack playing;
        playing.set_fade_speed(0);
        playing.set_canvas({960, 540});
        playing.push(std::move(console));
        keep(playing, std::format("console-{}-1920x1080", end), 2);
        ui::Surface surface;
        playing.draw(surface);
        CHECK(words >= ui::kConsoleButtons);
    }
}
