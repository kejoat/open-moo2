// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A new network game from the menu to the first turns, with the player's data (#2877): START at one computer, JOIN at
// the other, everybody chooses race, name and banner by clicks, and BEGIN makes the galaxy. MOO2_LBX_DIR names the data
// folder of the host, OPENMOO2_GUEST_LBX_DIR that of the guest (German, unset = the same). OPENMOO2_PICTURES_DIR: a
// git-ignored folder that gets the pictures of the page and of both rooms in every size the program has.
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/net_join_flow.hpp"
#include "../../src/app/src/net_room_flow.hpp"
#include "../net/bad_line.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/round_windows.hpp"
#include "openmoo2/app/seat_store.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/net_join_screen.hpp"
#include "openmoo2/ui/net_room_screen.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "seat_keys.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
using net::Millis;
using Action = ui::NetRoomAction;

namespace {

constexpr const char* kHere = "127.0.0.1:47624";

app::Luck counted() {
    static std::uint8_t number = 0;
    app::Luck out{};
    out[3] = ++number;
    out[9] = 1;
    return out;
}

// The made-up line under the address that somebody types.
class ByAddress final : public net::Connector {
public:
    explicit ByAddress(std::shared_ptr<net::Connector> line) : line_(std::move(line)) {}
    Expected<std::string, std::string> listen() override { return line_->listen(); }
    void stop_listening() override { line_->stop_listening(); }
    std::unique_ptr<net::Connection> accept() override { return line_->accept(); }
    std::unique_ptr<net::Connection> connect(const std::string& place) override {
        return place == kHere ? line_->connect("the next room") : nullptr;
    }

private:
    std::shared_ptr<net::Connector> line_;
};

// A program in its main menu, with the player's data.
struct Computer {
    Computer(const std::string& data, Language language, const fs::path& folder, Millis& now,
             std::shared_ptr<net::Connector> line, std::function<void()> others)
        : clock(now) {
        fs::create_directories(folder);
        options.headless = true;
        options.data_dir = data;
        options.seed = 2877;
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        session.language = language;
        session.language_chosen = true;
        session.save_dir = folder;
        session.seats_file = folder / "network-seats.txt";
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        app::apply_settings(session, effective_comfort_settings({}, false));
        session.language = language;
        session.new_game_options = &options;
        session.main_menu = [this] {
            auto menu = app::open_main_menu(options, session);
            REQUIRE(menu.has_value());
            return ui::Transition::restart(std::move(*menu));
        };
        session.new_net_game = [this, line] {
            return std::make_shared<app::HostedGame>(session, line, [this] { return clock; }, counted);
        };
        session.join_net_game = [this, line, others](const std::string& place, const app::SeatKey& secret) {
            return std::make_shared<app::JoinedGame>(session, line, place, others, [this] { return clock; }, secret);
        };
        stack->set_fade_speed(0);
        auto menu = app::open_main_menu(options, session);
        INFO((menu ? std::string{} : menu.error()));
        REQUIRE(menu.has_value());
        stack->push(std::move(*menu));
        auto setup = app::open_multiplayer_setup(options, session);
        REQUIRE(setup.has_value());
        stack->push(std::move(*setup));
    }
    ~Computer() {
        stack.reset();  // the screens go before what they show
        session.net_game.reset();
    }
    Computer(const Computer&) = delete;
    Computer& operator=(const Computer&) = delete;
    void round() {
        stack->tick();
        app::windows_of_the_round(session, *stack, words);
    }
    [[nodiscard]] std::string shown() { return std::string{stack->top()->name()}; }
    void click(render::Point at) {
        ui::InputEvent e;
        e.pos = at;
        e.button = ui::MouseButton::left;
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            stack->handle(e);
        }
    }
    void click(const render::Rect& at) { click(render::Point{at.x + at.w / 2, at.y + at.h / 2}); }
    void enter() {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::enter;
        stack->next_key_counts();
        stack->handle(e);
    }
    // NETWORK and one of the buttons of the multi-player window, by the places of the keyboard's light.
    void chooses_network(ui::MultiplayerButton button) {
        auto* const window = dynamic_cast<ui::MultiplayerSetupScreen*>(stack->top());
        REQUIRE(window != nullptr);
        for (std::size_t n = 0; n < ui::kMultiplayerModes && window->mode() != ui::MultiplayerMode::network; ++n) {
            click(window->mark_fields().places.at(n));
        }
        REQUIRE(window->mode() == ui::MultiplayerMode::network);
        std::size_t place = ui::kMultiplayerModes;
        for (std::size_t b = 0; b < static_cast<std::size_t>(button); ++b) {
            place += ui::multiplayer_button_enabled(window->mode(), static_cast<ui::MultiplayerButton>(b)) ? 1U : 0U;
        }
        click(window->mark_fields().places.at(place));
    }
    // The hint before the first game over a network (S53): its one button goes on.
    void reads_hint(const std::string& picture) {
        REQUIRE(shown() == "choice-box");
        keep(picture);
        for (int n = 0; n < 60; ++n) {  // an answer that comes at once counts for nothing
            stack->tick();
        }
        const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(stack->top());
        REQUIRE(box != nullptr);
        const auto place = box->option_rect(0);
        REQUIRE(place.has_value());
        click(*place);
    }
    void clicks_race(std::uint8_t race) {
        const render::Point at = ui::race_button_origin(race);
        click(render::Point{at.x + 20, at.y + 20});
    }
    void clicks_banner(std::size_t banner) {
        click(render::Point{ui::kBannerAt[banner].x + 20, ui::kBannerAt[banner].y + 20});
    }
    void press(Action action, std::optional<std::uint16_t> seat = {}) {
        const auto* const room = dynamic_cast<const ui::NetRoomScreen*>(stack->top());
        REQUIRE(room != nullptr);
        const auto place = room->place_of(action, seat);
        REQUIRE(place.has_value());
        click(*place);
    }
    // The window's picture in every size: its canvas, and how large a dot of it is.
    void keep(const std::string& name, bool all_sizes = true) {
        const std::string folder = content::environment_variable("OPENMOO2_PICTURES_DIR");
        if (folder.empty()) {
            return;
        }
        struct Window {
            const char* name;
            render::Size canvas;
            std::int32_t times;
        };
        for (const Window& window : {Window{"640x480", {640, 480}, 1}, Window{"1280x540", {1280, 540}, 1},
                                     Window{"1920x1080", {960, 540}, 2}, Window{"5120x2160", {1280, 540}, 4}}) {
            if (!all_sizes && window.canvas.w != 1280) {
                continue;
            }
            stack->set_canvas(window.canvas);
            ui::Surface surface;
            stack->draw(surface);
            const formats::Palette palette = surface.rgb_palette();
            const std::int32_t w = surface.pixels().width(), h = surface.pixels().height();
            std::vector<std::uint8_t> rgb;
            for (std::int32_t y = 0; y < h * window.times; ++y) {
                for (std::int32_t x = 0; x < w * window.times; ++x) {
                    const formats::Rgb c = palette.colors[surface.pixels().at({x / window.times, y / window.times})];
                    rgb.insert(rgb.end(), {c.r, c.g, c.b});
                }
            }
            const auto png = formats::encode_png_rgb(static_cast<std::uint32_t>(w * window.times),
                                                     static_cast<std::uint32_t>(h * window.times), rgb);
            std::ofstream(content::from_utf8(folder) / std::format("{}-{}.png", name, window.name), std::ios::binary)
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
        }
        stack->set_canvas({640, 480});
    }

    Millis& clock;
    app::Options options{};
    app::Session session{};
    app::ProgramWords words{};
    std::unique_ptr<ui::ScreenStack> stack = std::make_unique<ui::ScreenStack>();
};

}  // namespace

TEST_CASE("network join: a new game from the menu to the first turns of both (#2877, needs MOO2_LBX_DIR)",
          "[app][net][hotseat][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const std::string other = content::environment_variable("OPENMOO2_GUEST_LBX_DIR");
    const fs::path folder = test::unique_root("openmoo2-net-join-data");
    fs::remove_all(folder);
    Millis now = 0;
    const auto line = std::make_shared<bad_line::Connector>(now, bad_line::Weather{.least = 1, .most = 5}, 5);
    const auto by_address = std::make_shared<ByAddress>(line);
    std::unique_ptr<Computer> host;
    const auto while_he_waits = [&] {
        now += 5;
        host->round();
    };
    host = std::make_unique<Computer>(data, Language::english, folder / "host", now, by_address, [] {});
    auto guest =
        std::make_unique<Computer>(other.empty() ? data : other, other.empty() ? Language::english : Language::german,
                                   folder / "guest", now, by_address, while_he_waits);
    const auto rounds = [&](int count) {
        for (int n = 0; n < count; ++n) {
            now += 16;
            host->round();
            guest->round();
        }
    };
    const auto until = [&](const char* what, const std::function<bool()>& there) {
        for (int n = 0; n < 20'000 && !there(); ++n) {
            rounds(1);
        }
        INFO("waited for " << what << ": the host shows " << host->shown() << ", the guest " << guest->shown()
                           << ", notices: " << host->session.data_notice << " | " << guest->session.data_notice);
        REQUIRE(there());
    };
    // START: the settings, the rules, and the race of the person here.
    host->chooses_network(ui::MultiplayerButton::start);
    host->reads_hint("hint-en");
    REQUIRE(host->shown() == "new-game-options");
    host->click(render::Point{480, 403});
    rounds(60);
    host->enter();
    REQUIRE(host->shown() == "race-select");
    host->clicks_race(4);
    REQUIRE(host->shown() == "ruler-name");
    host->enter();
    REQUIRE(host->shown() == "banner-select");
    host->clicks_banner(2);
    INFO("notice: " << host->session.data_notice);
    REQUIRE(host->shown() == "net-room");
    CHECK_FALSE(host->session.in_game);
    host->keep("new-room-host-alone");

    // JOIN: the page, first without any place.
    guest->chooses_network(ui::MultiplayerButton::join);
    guest->reads_hint(other.empty() ? "hint-guest-en" : "hint-de");
    REQUIRE(guest->shown() == "net-join");
    rounds(2);
    const std::string end = other.empty() ? "en" : "de";
    guest->keep("join-first-" + end);
    auto* page = dynamic_cast<ui::NetJoinScreen*>(guest->stack->top());
    page->type("127.0.0.1:9");
    page->type_code("abcd efgh");
    guest->click(ui::NetJoinScreen::join_rect());
    until("nobody answers", [&] { return !page->view().busy && !page->view().message.empty(); });
    page->type(kHere);
    auto& hosted = dynamic_cast<app::HostedGame&>(*host->session.net_game);
    const std::string code = hosted.waiting_room().seats.at(1).code.value();
    page->type_code(code.substr(0, 4) + " " + code.substr(4, 3) + (code.back() == 'A' ? "B" : "A"));
    guest->click(ui::NetJoinScreen::join_rect());
    rounds(2);  // the page calls
    until("a wrong code", [&] { return !page->view().busy; });
    CHECK_FALSE(page->view().message.empty());
    guest->keep("join-wrong-" + end);
    page->type_code(code);
    guest->click(ui::NetJoinScreen::join_rect());
    until("the room of the guest", [&] { return guest->shown() == "net-room"; });
    rounds(20);
    guest->keep("guest-room-no-race-" + end);

    // His own race: what the host has is dark, the name has letters of his language.
    guest->press(Action::choose, 1);
    REQUIRE(guest->shown() == "race-select");
    guest->clicks_race(4);
    CHECK(guest->shown() == "race-select");  // the host's
    guest->clicks_race(7);
    REQUIRE(guest->shown() == "ruler-name");
    guest->enter();
    REQUIRE(guest->shown() == "banner-select");
    guest->clicks_banner(2);
    CHECK(guest->shown() == "banner-select");  // the host's
    guest->keep("guest-banner-" + end, false);
    guest->clicks_banner(5);
    REQUIRE(guest->shown() == "net-room");
    rounds(40);
    REQUIRE(hosted.next_game()->choice(1) != nullptr);
    CHECK(hosted.next_game()->choice(1)->race == 7);
    CHECK(hosted.next_game()->choice(1)->banner == 5);
    const std::string name = hosted.next_game()->choice(1)->ruler_name;
    CHECK_FALSE(name.empty());
    CHECK(hosted.waiting_room().begin == app::NetRoom::Block::none);
    guest->keep("guest-room-" + end);
    host->keep("new-room-host");

    // BEGIN makes the galaxy with both.
    host->press(Action::begin);
    REQUIRE(host->shown() == "next-player");
    rounds(20);
    const save::SaveFile& game = *host->session.save;
    constexpr std::size_t kRaceByte = 0x25, kBannerByte = 0x26;
    CHECK(game.players[0].raw[kRaceByte] == 4);
    CHECK(game.players[0].raw[kBannerByte] == 2);
    CHECK(game.players[1].raw[kRaceByte] == 7);
    CHECK(game.players[1].raw[kBannerByte] == 5);
    CHECK(game.players[1].leader == name);
    CHECK(save::living_seats(game).size() == 2);
    CHECK(host->session.seats_elsewhere == std::set<std::uint16_t>{1});
    CHECK(guest->shown() == "hand-over");
    for (int n = 0; n < 200 && host->shown() != "galaxy-map"; ++n) {
        rounds(60);
        if (const auto places = host->stack->top()->mark_fields().places;
            host->shown() == "next-player" && !places.empty()) {
            host->click(places.front());
        }
    }
    REQUIRE(host->shown() == "galaxy-map");
    CHECK(host->session.viewer == 0);
    host->stack->request(app::end_seat(host->session, "network game"));
    until("the guest's map", [&] { return guest->shown() == "galaxy-map"; });
    CHECK(guest->session.viewer == 1);
    CHECK(guest->session.save->players[1].raw[kRaceByte] == 7);
    const auto date = save::full_stardate(*host->session.save);
    guest->stack->request(app::end_seat(guest->session, "network game"));
    until("the first turn", [&] { return save::full_stardate(*host->session.save) != date; });

    rounds(400);  // the date is written at most every five seconds
    // His program starts anew: the page shows the place with the person there and the date, and one click is enough.
    guest.reset();
    guest =
        std::make_unique<Computer>(other.empty() ? data : other, other.empty() ? Language::english : Language::german,
                                   folder / "guest", now, by_address, while_he_waits);
    guest->session.network_hint_read = true;  // out of the settings file
    guest->chooses_network(ui::MultiplayerButton::join);
    rounds(20);
    page = dynamic_cast<ui::NetJoinScreen*>(guest->stack->top());
    REQUIRE(page != nullptr);
    REQUIRE(page->view().places.size() == 1);
    CHECK(page->view().places[0].address == kHere);
    INFO(page->view().places[0].more);
    CHECK(page->view().places[0].more.find("3500") != std::string::npos);
    guest->keep("join-again-" + end);
    guest->click(ui::NetJoinScreen::place_rect(0));
    until("he is back", [&] { return guest->shown() != "net-join"; });
    CHECK(hosted.waiting_room().seats.at(1).who == app::NetRoom::Who::here);

    guest.reset();
    host.reset();
    fs::remove_all(folder);
}

// The boxes about the address and about other homes, at both computers and in both languages: each has room on one
// page.
TEST_CASE("network join: who may join, and a game in another home (#2595, needs MOO2_LBX_DIR)", "[app][net][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path folder = test::unique_root("openmoo2-net-join-homes");
    for (const Language language : {Language::english, Language::german}) {
        const std::string end = language == Language::german ? "de" : "en";
        CAPTURE(end);
        fs::remove_all(folder);
        Millis now = 0;
        const auto line = std::make_shared<bad_line::Connector>(now, bad_line::Weather{}, 5);
        Computer host(data, language, folder / "host", now, line, [] {});
        // Three cards and a network between homes: as many answers as the box ever has.
        host.session.new_net_game = [&host, &now, line] {
            auto game = std::make_shared<app::HostedGame>(host.session, line, [&now] { return now; }, counted);
            game->find_addresses(
                {.addresses =
                     [](net::Reach most) {
                         return net::own_addresses({{.address = 0xC0A8B214, .gateway = true},
                                                    {.address = 0xC0A8BD01},
                                                    {.address = 0xAC1FFFFE},
                                                    {.address = 0x647FFFFE}},
                                                   most);
                     },
                 .open_at = [](std::uint32_t address, net::Reach /*most*/) -> Expected<std::string, std::string> {
                     return net::text_of_ipv4(address) + ":47624";
                 }});
            return game;
        };
        const auto box = [](Computer& one) {
            const auto* const shown = dynamic_cast<const ui::ChoiceBoxScreen*>(one.stack->top());
            REQUIRE(shown != nullptr);
            CHECK(shown->pages().size() == 1);
            return shown;
        };
        const auto answer = [&box](Computer& one, std::size_t option) {
            for (int n = 0; n < 60; ++n) {  // an answer that comes at once counts for nothing
                one.stack->tick();
            }
            const auto place = box(one)->option_rect(option);
            REQUIRE(place.has_value());
            one.click(*place);
        };
        const auto rounds = [&now](Computer& one, int count) {
            for (int n = 0; n < count; ++n) {
                now += 16;
                one.round();
            }
        };
        host.chooses_network(ui::MultiplayerButton::start);
        host.reads_hint("hint-homes-" + end);
        host.click(render::Point{480, 403});
        rounds(host, 60);
        host.enter();
        host.clicks_race(4);
        host.enter();
        host.clicks_banner(2);
        REQUIRE(host.shown() == "net-room");
        rounds(host, 3);
        host.press(Action::who);
        CHECK(box(host)->options().size() == 3);
        host.keep("who-home-" + end);
        answer(host, 2);
        (void)box(host);
        host.keep("who-question-" + end);
        answer(host, 0);
        rounds(host, 3);
        REQUIRE(host.shown() == "net-room");
        host.keep("who-room-others-" + end);
        host.press(Action::who);
        CHECK(box(host)->options().size() == 4);
        host.keep("who-others-" + end);

        Computer guest(data, language, folder / "guest", now, line, [] {});
        guest.session.join_reach = net::Reach::others;
        guest.chooses_network(ui::MultiplayerButton::join);
        guest.reads_hint("hint-homes-guest-" + end);
        auto* const page = dynamic_cast<ui::NetJoinScreen*>(guest.stack->top());
        REQUIRE(page != nullptr);
        page->type("203.0.113.7");
        page->type_code("ABCDEFGH");
        guest.click(ui::NetJoinScreen::join_rect());
        (void)box(guest);
        CHECK_FALSE(guest.session.net_game);
        guest.keep("join-other-home-" + end);
    }
    fs::remove_all(folder);
}

// Where there is no way to other computers, as on macOS, a player gets the notice: no page, no hint, no room, no line.
TEST_CASE("network join: NETWORK says that it is no part of this version yet (#2595, needs MOO2_LBX_DIR)",
          "[app][net][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path folder = test::unique_root("openmoo2-net-join-none");
    Millis now = 0;
    const auto line = std::make_shared<bad_line::Connector>(now, bad_line::Weather{}, 5);
    for (const Language language : {Language::english, Language::german}) {
        for (const auto button :
             {ui::MultiplayerButton::start, ui::MultiplayerButton::load, ui::MultiplayerButton::join}) {
            CAPTURE(static_cast<int>(language), static_cast<int>(button));
            fs::remove_all(folder);
            Computer one(data, language, folder, now, line, [] {});
            one.session.new_net_game = nullptr;
            one.session.join_net_game = nullptr;
            one.chooses_network(button);
            const auto* const box = dynamic_cast<const ui::NoticeBoxScreen*>(one.stack->top());
            REQUIRE(box != nullptr);
            CHECK(box->text().find(language == Language::german ? "gibt es in dieser Version noch nicht"
                                                                : "not part of this version yet") != std::string::npos);
            CHECK_FALSE(one.session.network_hint_read);
            CHECK_FALSE(one.session.net_game);
        }
    }
    CHECK(line->connect("the next room") == nullptr);  // nothing listens
    fs::remove_all(folder);
}

// The page with everything that can stand on it, in both languages: five places, and the longest sentences.
TEST_CASE("network join: every sentence of the page has room (#2877, needs MOO2_LBX_DIR)", "[app][net][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path folder = test::unique_root("openmoo2-net-join-page");
    Millis now = 0;
    const auto line = std::make_shared<bad_line::Connector>(now, bad_line::Weather{}, 5);
    for (const Language language : {Language::english, Language::german}) {
        fs::remove_all(folder);
        Computer one(data, language, folder, now, std::make_shared<ByAddress>(line), [] {});
        app::SeatStore store(one.session.seats_file);
        const std::vector<std::string> people{"Anna", "Dorothea-Marie", "Ben", "Cleopatra", "Emil"};
        for (std::size_t n = 0; n < people.size(); ++n) {
            REQUIRE(store.keep_seat_at({.place = std::format("192.168.1.{}:47624", 20 + n),
                                        .secret = test::seat_key(static_cast<std::uint8_t>(n + 1)),
                                        .host = people[n],
                                        .stardate = static_cast<std::uint32_t>(n == 2 ? 0 : 35010 + 37 * n)}));
        }
        one.session.network_hint_read = true;
        one.chooses_network(ui::MultiplayerButton::join);
        now += 16;
        one.round();
        const auto& page = dynamic_cast<const ui::NetJoinScreen&>(*one.stack->top());
        REQUIRE(page.view().places.size() == 5);
        CHECK(page.view().places[0].more.starts_with("Emil"));
        const auto fonts = one.session.assets->fonts();
        REQUIRE(fonts.has_value());
        constexpr std::int32_t kBeforeField = 68, kBeforeCode = 54;  // the room of the words before the fields
        CHECK(render::text_width(**fonts, {.font = 3}, render::utf8_to_font_text(page.view().address)) <= kBeforeField);
        CHECK(render::text_width(**fonts, {.font = 3}, render::utf8_to_font_text(page.view().code)) <= kBeforeCode);
        one.click(ui::NetJoinScreen::join_rect());  // the newest place is another computer
        one.round();
        CHECK_FALSE(page.view().message.empty());
        one.keep(std::format("join-full-{}", language == Language::german ? "de" : "en"));
    }
    fs::remove_all(folder);
}
