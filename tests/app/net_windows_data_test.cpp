// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows of a turn at the computer of a guest (#2493, docs/design/network-step-5.md section 1): two programs with
// their screens, clicks in both, a bad line between them, and the same turn at one computer beside them. Owner's PC
// only: MOO2_LBX_DIR names the data folder, OPENMOO2_HOTSEAT_BATTLE_SAVE a save in which the fleets of the people 0 and
// 1 stand at one star and person 1 will be asked (net_turn_data_test.cpp). OPENMOO2_PICTURES_DIR: a git-ignored folder
// that gets pictures of what the guest sees.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/net_room_flow.hpp"
#include "../../src/app/src/net_windows.hpp"
#include "../net/bad_line.hpp"
#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/net_room.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/round_windows.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/net_room_screen.hpp"
#include "two_tables.hpp"

using namespace two_tables;
using net::Millis;

namespace {

// Where the clicks of these tests go: a person's line in the choice of the next one, TURN, and any place of a window
// that only tells something.
constexpr render::Point kFirstLine{250, 222}, kSecondLine{250, 258}, kTurn{576, 455}, kAnywhere{320, 300};

std::string data_folder() {
    return content::environment_variable("MOO2_LBX_DIR");
}
// The German game data for the computer of a guest.
std::string guest_folder() {
    return content::environment_variable("OPENMOO2_GUEST_LBX_DIR");
}
std::string battle_save() {
    const std::string save = content::environment_variable("OPENMOO2_HOTSEAT_BATTLE_SAVE");
    if (data_folder().empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_BATTLE_SAVE is not set");
    }
    return save;
}

app::Luck counted_luck() {
    static std::uint8_t number = 0;
    app::Luck out{};
    out[0] = out[4] = ++number;
    out[15] = 9;
    return out;
}

// The recorded save goes by the rules of the original, which no network game takes: it gets those of a new game.
std::unique_ptr<test::Game> opened(const fs::path& save, const fs::path& folder) {
    auto game = test::open(save, data_folder(), save::SidecarMode::modern, raw_tables(), folder);
    save::Sidecar beside = game->session.sidecar.value_or(save::Sidecar{});
    beside.mode = save::SidecarMode::modern;
    beside.options = recommended_rules();
    beside.moved_settings = kMovedSettings;
    game->session.sidecar = std::move(beside);
    return game;
}

// What the game is, without its name, its slot and the switches of the battle screen, which belong to a program.
app::ReplayBytes image(const app::Session& session) {
    app::ReplayBytes bytes = app::replay_image(*session.save);
    std::fill_n(bytes.begin() + 0x04, 0x25, std::uint8_t{0});
    bytes[0x43] = 0;
    std::fill_n(bytes.begin() + save::kBattleSwitchOffset, 5, std::uint8_t{0});
    return bytes;
}

// The way of the luck of a game, for a failure: its state whenever it has changed, with what stood on the screen, and
// the lines of the log about the questions of the turn.
struct Way {
    std::string seeds{};
    std::uint32_t last = 0;
    void see(const app::Session& session, const std::string& shown) {
        const std::uint32_t now = state_of(*session.save).rng.seed();
        if (now != last) {
            last = now;
            seeds += std::format(" {:08x} ({}, done", now, shown);
            for (const save::Seat& seat : save::living_seats(*session.save)) {
                seeds += seat.done ? " 1" : " 0";
            }
            seeds += ")";
        }
    }
    static void begin() {
        log::Config config;
        config.read_env = false;
        config.recent_capacity = 6000;
        log::init(config);
    }
    [[nodiscard]] static std::string questions() {
        std::string out;
        for (const std::string& line : log::recent_lines()) {
            if (line.find("question") != std::string::npos || line.find("report") != std::string::npos ||
                line.find("draws") != std::string::npos) {
                out += "\n  " + line.substr(std::min<std::size_t>(25, line.size()));
            }
        }
        return out;
    }
};

// What stands on a screen, with the words of a call to the computer.
std::string on(ui::ScreenStack& screens) {
    std::string out{screens.top()->name()};
    if (const auto* call = dynamic_cast<const ui::HandOverScreen*>(screens.top())) {
        out += " [" + call->ruler() + ": " + call->line() + "]";
    }
    return out;
}

// The first fleet that can be attacked in the window that asks for a target. A guest's copy numbers the ships anew, so
// that nobody reads from the numbers how many the others have built, and the row of fleets goes by the numbers: the
// same fleets can stand there in another order.
render::Point first_enemy_fleet(ui::ScreenStack& screens) {
    constexpr std::int32_t kRow = 330;  // the row of fleets below the planets
    std::optional<render::Point> found;
    for (const render::Rect& place : screens.top()->mark_fields().places) {
        if (!found && place.y > kRow && place.w < 25) {
            found = render::Point{place.x + place.w / 2, place.y + place.h / 2};
        }
    }
    REQUIRE(found.has_value());
    return *found;
}

// The places of a window that can be pressed, as the keyboard's light goes over them.
std::string offers(ui::ScreenStack& screens) {
    std::string out;
    for (const render::Rect& place : screens.top()->mark_fields().places) {
        out += std::format(" {},{} {}x{}", place.x, place.y, place.w, place.h);
    }
    return out;
}

// One program with its screens: what it shows is counted, each window once as long as it stays.
struct Shown {
    std::map<std::string, int> windows{};
    std::string last{};
    void see(const std::string& name) {
        if (name != last) {
            last = name;
            ++windows[name];
        }
    }
    [[nodiscard]] int operator[](const std::string& name) const {
        const auto it = windows.find(name);
        return it == windows.end() ? 0 : it->second;
    }
};

// The program of the host (person 0) and the one of a guest (person 1), round by round.
struct Two {
    // `german`: the guest has the German game data and reads German.
    Two(const fs::path& save, const fs::path& folder, bad_line::Weather weather, bool german = false)
        : guest_data(german ? guest_folder() : data_folder()),
          guest_language(german ? Language::german : Language::english),
          line(std::make_shared<bad_line::Connector>(now, weather, 5)),
          host(opened(save, folder)) {
        host->session.net_luck = [](std::uint32_t given) { return given; };  // compared with a game at one computer
        hosted = std::make_shared<app::HostedGame>(host->session, line, clock(), counted_luck);
        host->session.net_game = hosted;
        const auto place = hosted->open({1});
        REQUIRE(place.has_value());
        address = *place;
        begin_guest({});
        auto next = app::open_next_player(host->session, "two");
        INFO((next ? std::string{} : next.error()));
        REQUIRE(next.has_value());
        host->stack.request(ui::Transition::restart(std::move(*next)));
    }
    ~Two() {
        end_guest();
        host->session.net_game.reset();
    }
    Two(const Two&) = delete;
    Two& operator=(const Two&) = delete;

    app::NetClock clock() {
        return [this] { return now; };
    }
    void end_guest() {
        guest_screens.reset();
        joined.reset();
        if (guest) {
            guest->net_game.reset();  // before the session it speaks of
        }
    }
    // The program of the guest starts, or starts anew with his secret.
    void begin_guest(const app::SeatKey& secret) {
        end_guest();
        guest = program(content::from_utf8(guest_data), std::nullopt);
        guest->language = guest_language;
        guest->comforts.turn_warning = false;  // as test::open
        const auto meanwhile = [this] {
            now += 5;
            host_round();
        };
        joined = std::make_shared<app::JoinedGame>(
            *guest, line, address, meanwhile, clock(),
            secret != app::SeatKey{} ? secret : *net::known_from_word(hosted->host()->code(1).value()));
        REQUIRE(joined->fault().empty());
        guest->net_game = joined;
        guest_screens = std::make_unique<ui::ScreenStack>();
        guest_screens->push(app::others_play_screen(*guest, "two"));
    }
    void host_round() {
        host->stack.tick();
        app::windows_of_the_round(host->session, host->stack, host_words);
        at_host.see(host->shown());
        if (host->session.save) {  // closed: the question whether he goes on alone holds the game (S204)
            luck.see(host->session, host->shown());
        }
    }
    // The person at the host clicks away what only tells something, now and then.
    void host_clicks() {
        const std::string shown = host->shown();
        if (++host_waits % 60 == 0 && !host->stack.fading() &&
            (shown == "battle-attacked" || shown == "combat-report" || shown == "hand-over")) {
            host->click(kAnywhere);
        } else if (host_waits % 60 == 0 && !host->stack.fading() && shown == "battle-target") {
            host->key(ui::Key::escape);  // person 0 is asked, too, and attacks nobody
        }
    }
    void round() {
        now += 16;
        host_round();
        host_clicks();
        guest_screens->tick();
        app::windows_of_the_round(*guest, *guest_screens, guest_words);
        at_guest.see(there());
    }
    [[nodiscard]] std::string there() const { return std::string{guest_screens->top()->name()}; }
    void key_there(char c) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::character;
        e.character = c;
        guest_screens->handle(e);
    }
    void click_there(render::Point at) {
        ui::InputEvent e;
        e.pos = at;
        e.button = ui::MouseButton::left;
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            guest_screens->handle(e);
        }
    }
    void until(const char* what, const std::function<bool()>& there_is, int most = 30'000) {
        for (int n = 0; n < most && !there_is(); ++n) {
            round();
        }
        INFO("waited for: " << what << "; host: " << on(host->stack) << ", guest: " << on(*guest_screens)
                            << ", notice: " << guest->data_notice);
        REQUIRE(there_is());
    }
    // A window that is open and takes clicks.
    void until_there(const std::string& name) {
        until(name.c_str(), [&] { return there() == name && !guest_screens->fading(); });
        rest();
    }
    // The clicks of a person come some time after the window.
    void rest() {
        for (int n = 0; n < 40; ++n) {
            round();
        }
    }
    // Person 0 ends the turn at the host, then person 1 at his own computer. Then the turn runs.
    void both_end_their_turn() {
        until("the choice", [&] { return host->shown() == "next-player" && !host->stack.fading(); });
        rest();
        host->click(kFirstLine);
        until("the host's map", [&] { return host->shown() == "galaxy-map" && !host->stack.fading(); });
        rest();
        host->click(kTurn);
        until_there("galaxy-map");
        click_there(kTurn);
    }
    // The windows of the host's person are clicked away until the next turn.
    void until_next_turn(const std::function<void()>& meanwhile = {}) {
        for (int n = 0; n < 30'000 && save::full_stardate(*host->session.save) == before; ++n) {
            round();
            if (meanwhile) {
                meanwhile();
            }
        }
        INFO("host: " << on(host->stack) << ", guest: " << on(*guest_screens));
        REQUIRE(save::full_stardate(*host->session.save) != before);
    }

    std::string guest_data;
    Language guest_language;
    Millis now = 0;
    std::shared_ptr<bad_line::Connector> line;
    std::unique_ptr<test::Game> host;
    std::shared_ptr<app::HostedGame> hosted{};
    std::string address{};
    std::unique_ptr<app::Session> guest{};
    std::shared_ptr<app::JoinedGame> joined{};
    std::unique_ptr<ui::ScreenStack> guest_screens{};
    app::ProgramWords host_words{}, guest_words{};  // for the step of the main loop
    Shown at_host{}, at_guest{};
    Way luck{};
    int host_waits = 0;
    std::int64_t before = save::full_stardate(*host->session.save);
};

// A picture as a file for looking at it.
void keep(const ui::Surface& surface, const std::string& name) {
    const std::string folder = content::environment_variable("OPENMOO2_PICTURES_DIR");
    if (folder.empty()) {
        return;
    }
    const formats::Palette palette = surface.rgb_palette();
    std::vector<std::uint8_t> rgb;
    for (const std::uint8_t i : surface.pixels().pixels()) {
        rgb.insert(rgb.end(), {palette.colors[i].r, palette.colors[i].g, palette.colors[i].b});
    }
    const auto png = formats::encode_png_rgb(static_cast<std::uint32_t>(surface.pixels().width()),
                                             static_cast<std::uint32_t>(surface.pixels().height()), rgb);
    std::ofstream(content::from_utf8(folder) / (name + ".png"), std::ios::binary)
        .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
}
// What the guest sees now, with the sign of a broken line.
void look(Two& p, const std::string& name) {
    ui::Surface surface;
    p.guest_screens->draw(surface);
    app::draw_net_sign(surface, *p.guest, p.guest_screens->top());
    keep(surface, name);
}
void look(ui::ScreenStack& screens, const std::string& name) {
    ui::Surface surface;
    screens.draw(surface);
    keep(surface, name);
}

// The same turn at one computer: person 0 ends it, then person 1, who attacks person 0.
app::ReplayBytes at_one_computer(const fs::path& save, const fs::path& folder, std::string* way = nullptr) {
    Way::begin();
    Way luck;
    const auto game = opened(save, folder);
    const auto before = save::full_stardate(*game->session.save);
    std::string seen;
    const auto wait_for = [&](const std::string& name) {
        const auto there = [&] {  // the question of person 1
            return game->shown() == name && !game->stack.fading() &&
                   (name != "battle-target" || app::human_at_computer(game->session) == std::uint16_t{1});
        };
        for (int n = 1; n < 3000 && !there(); ++n) {
            game->stack.tick();
            luck.see(game->session, game->shown());
            if (const std::string now = on(game->stack); !seen.ends_with(now)) {
                seen += " > " + now;
            }
            if (n % 60 == 0 && game->shown() == "hand-over") {
                game->click(kAnywhere);
            } else if (n % 60 == 0 && game->shown() == "battle-target" &&
                       app::human_at_computer(game->session) == std::uint16_t{0}) {
                game->key(ui::Key::escape);  // person 0 is asked first and attacks nobody
            }
        }
        INFO("waited for " << name << ", seen:" << seen);
        REQUIRE(game->shown() == name);
        game->run(40);
    };
    wait_for("next-player");
    for (const render::Point line : {kFirstLine, kSecondLine}) {
        game->click(line);
        wait_for("galaxy-map");
        game->click(kTurn);
        if (line.y == kFirstLine.y) {
            wait_for("next-player");
        }
    }
    wait_for("battle-target");
    INFO("seen:" << seen);
    if (way != nullptr) {
        *way = offers(game->stack);
    }
    game->click(first_enemy_fleet(game->stack));
    for (int n = 0; n < 3000 && save::full_stardate(*game->session.save) == before; ++n) {
        game->stack.tick();
        if (n % 60 == 59) {
            game->click(kAnywhere);
        }
    }
    REQUIRE(save::full_stardate(*game->session.save) != before);
    luck.see(game->session, "after the turn");
    if (way != nullptr) {
        *way = "offers" + *way + ";" + luck.seeds + Way::questions();
    }
    return image(game->session);
}

}  // namespace

TEST_CASE("network windows: a guest's battle opens in his program as at one computer (#2493, needs MOO2_LBX_DIR)",
          "[app][net][hotseat][data]") {
    const fs::path save = content::from_utf8(battle_save());
    const fs::path folder = test::unique_root("openmoo2-net-guest-windows");
    fs::create_directories(folder);
    std::string way;
    const app::ReplayBytes one = at_one_computer(save, folder, &way);
    // The line gets lost once while the window waits for him. And a German guest of an English game.
    for (const auto& [cut, german] : {std::pair{false, false}, std::pair{true, false}, std::pair{false, true}}) {
        if (german && guest_folder().empty()) {
            continue;
        }
        CAPTURE(cut, german);
        Way::begin();
        Two p(save, folder, {.lost = 200, .twice = 200, .least = 1, .most = 20}, german);
        p.both_end_their_turn();
        p.until_there("battle-target");
        CHECK(p.guest->net_game == p.joined);
        look(p, german ? "target-de" : "target");
        const std::string offered = offers(*p.guest_screens);
        CHECK(std::ranges::count(offered, 'x') ==
              std::ranges::count(way.substr(0, way.find(';')), 'x'));  // as many places as there
        if (cut) {
            p.line->weather().cut = 10'000;
            p.until("the cut", [&] { return !p.joined->guest().here(); });
            p.line->weather().cut = 0;
            p.until("the line", [&] { return p.joined->guest().here(); });
            p.rest();
            CHECK(p.there() == "battle-target");
        }
        p.click_there(first_enemy_fleet(*p.guest_screens));
        // His other windows of the turn, one after the other, then his next map.
        int clicks = 0;
        const auto reads = [&] {
            if (++clicks % 60 == 0 && (p.there() == "battle-attacked" || p.there() == "combat-report")) {
                p.click_there(kAnywhere);
            }
        };
        p.until_next_turn(reads);
        const app::ReplayBytes two = image(p.host->session);
        INFO("one computer:" << way << "\ntwo programs: offers" << offered << ";" << p.luck.seeds << Way::questions());
        CHECK(first_differences(one, two) == "");  // one computer / two programs
        for (int n = 0; n < 600; ++n) {
            p.round();
            reads();
        }
        CHECK(p.at_guest["battle-target"] == 1);
        CHECK(p.at_guest["battle-attacked"] == 1);
        CHECK(p.at_guest["combat-report"] == 1);
        CHECK(p.at_host["battle-target"] == 1);  // his own; whom person 1 attacks is asked at the other computer
        CHECK(p.at_host["battle-attacked"] == 1);
        CHECK(p.guest->data_notice.empty());
        CHECK(p.guest->lost_told.empty());  // no window was left out
    }
    fs::remove_all(folder);
}

// The last row of the table "Who has to click" (network-step-5.md section 2).
TEST_CASE("network windows: between two windows of a turn no box of the program comes (#2493, needs MOO2_LBX_DIR)",
          "[app][net][hotseat][data]") {
    const fs::path save = content::from_utf8(battle_save());
    const fs::path folder = test::unique_root("openmoo2-net-guest-between");
    fs::create_directories(folder);
    Two p(save, folder, {.least = 1, .most = 10});
    p.both_end_their_turn();
    p.until_there("battle-target");
    p.click_there(first_enemy_fleet(*p.guest_screens));
    p.guest_words.lost_folder = "A word of the program.";
    bool between = false, waited = false;
    p.until("his next window", [&] {
        const auto names = p.guest_screens->names();
        waited = waited || names.back() == "turn-windows";
        between =
            between || (names.size() > 1 && names[names.size() - 2] == "turn-windows" && names.back() == "notice-box");
        return std::ranges::find(names, "battle-attacked") != names.end();
    });
    CHECK(waited);
    CHECK_FALSE(between);
    fs::remove_all(folder);
}

TEST_CASE("network windows: one that nobody waits for any more closes and says so (#2493, needs MOO2_LBX_DIR)",
          "[app][net][hotseat][data]") {
    const fs::path save = content::from_utf8(battle_save());
    const fs::path folder = test::unique_root("openmoo2-net-guest-late");
    fs::create_directories(folder);
    Two p(save, folder, {.least = 1, .most = 10});
    p.both_end_their_turn();
    p.until_there("battle-target");
    // He is away from his computer.
    p.until_next_turn();
    p.until("the window closes", [&] { return p.there() != "battle-target"; }, 200);
    CHECK_FALSE(p.guest->data_notice.empty());
    CHECK(p.joined->guest().here());
    fs::remove_all(folder);
}

TEST_CASE("network windows: an answer that got lost with the line is told (#2720, needs MOO2_LBX_DIR)",
          "[app][net][hotseat][data]") {
    const fs::path save = content::from_utf8(battle_save());
    const fs::path folder = test::unique_root("openmoo2-net-guest-lost-answer");
    fs::create_directories(folder);
    Two p(save, folder, {.least = 1, .most = 10});
    p.both_end_their_turn();
    p.until_there("battle-target");
    p.line->stop_listening();
    p.line->weather().cut = 10'000;
    p.until("the cut", [&] { return !p.joined->guest().here(); });
    p.click_there(first_enemy_fleet(*p.guest_screens));
    p.until("the window closes", [&] { return p.there() != "battle-target"; }, 200);
    CHECK(p.guest->data_notice.empty());  // nobody knows yet
    p.until_next_turn();                  // without him
    p.line->weather().cut = 0;
    REQUIRE(p.line->listen().has_value());
    p.joined->try_again();  // the box after a minute asks for it
    std::string told;
    p.until(
        "the word",
        [&] {
            const auto* const box = dynamic_cast<const ui::NoticeBoxScreen*>(p.guest_screens->top());
            told = box != nullptr ? box->text() : p.guest->data_notice;
            return !told.empty();
        },
        3000);
    CHECK(told == "The game went on without your answer.");
    fs::remove_all(folder);
}

TEST_CASE("network windows: a notice closes when another game is open at the host (#2722, needs MOO2_LBX_DIR)",
          "[app][net][hotseat][data]") {
    const fs::path save = content::from_utf8(battle_save());
    const fs::path folder = test::unique_root("openmoo2-net-guest-old-notice");
    fs::create_directories(folder);
    Two p(save, folder, {.least = 1, .most = 10});
    // Another state of this very game: he keeps his seat in it.
    const fs::path before = folder / "before.omsave";
    REQUIRE(app::write_quick_save(p.host->session, before).empty());
    p.both_end_their_turn();
    p.until_there("battle-target");
    p.click_there(first_enemy_fleet(*p.guest_screens));
    p.until_there("battle-attacked");  // it only tells something, and he does not click it away
    p.until_next_turn();
    CHECK(p.there() == "battle-attacked");
    app::Options options;
    options.data_dir = data_folder();
    auto game = app::load_game(options, p.host->session, before);
    INFO((game ? std::string{} : game.error()));
    REQUIRE(game.has_value());
    p.host->stack.request(std::move(*game).transition());
    p.until("it closes", [&] { return p.there() != "battle-attacked"; }, 500);
    CHECK(p.there() == "hand-over");
    fs::remove_all(folder);
}

TEST_CASE(
    "network windows: a program that starts in the middle of a turn opens the question (#2493, needs MOO2_LBX_DIR)",
    "[app][net][hotseat][data]") {
    const fs::path save = content::from_utf8(battle_save());
    const fs::path folder = test::unique_root("openmoo2-net-guest-new");
    fs::create_directories(folder);
    const app::ReplayBytes one = at_one_computer(save, folder);
    Two p(save, folder, {.least = 1, .most = 10});
    p.both_end_their_turn();
    p.until_there("battle-target");
    p.begin_guest(p.joined->guest().secret());
    CHECK_FALSE(p.guest->save);
    p.until_there("battle-target");
    p.click_there(first_enemy_fleet(*p.guest_screens));
    p.until_next_turn();
    CHECK(first_differences(one, image(p.host->session)) == "");
    // Then he sits down as in any other turn, with what his own game holds.
    int clicks = 0;
    p.until("the host's person ends the turn", [&] {
        if (++clicks % 60 == 0) {
            p.click_there(kAnywhere);
            const std::string shown = p.host->shown();
            if (shown == "next-player" || shown == "galaxy-map") {
                p.host->click(shown == "next-player" ? kFirstLine : kTurn);
            } else if (shown == "picks-again") {
                p.host->click({540, 460});  // he takes nothing
            } else if (shown == "leader-offer") {
                p.host->key(ui::Key::character, 'r');  // he does not hire him
                p.host->key(ui::Key::enter);
            } else if (clicks % 120 == 0) {
                p.host->key(ui::Key::escape);
            } else {
                p.host->click(kAnywhere);
            }
        }
        return p.there() == "galaxy-map";
    });
    CHECK(p.guest->viewer == 1);
    CHECK(p.guest->sidecar.has_value());
    fs::remove_all(folder);
}

TEST_CASE("network windows: without a connection a box asks how it goes on (#2493, needs MOO2_LBX_DIR)",
          "[app][net][hotseat][data]") {
    const fs::path save = content::from_utf8(battle_save());
    const fs::path folder = test::unique_root("openmoo2-net-guest-box");
    fs::create_directories(folder);
    Two p(save, folder, {.least = 1, .most = 10});
    p.until("the choice", [&] { return p.host->shown() == "next-player" && !p.host->stack.fading(); });
    p.rest();
    p.host->click(kFirstLine);
    p.until("the host's map", [&] { return p.host->shown() == "galaxy-map" && !p.host->stack.fading(); });
    p.rest();
    for (const Language language : {Language::german, Language::english}) {
        p.guest->language = language;
        p.rest();
        look(p, language == Language::german ? "console-de" : "console");
    }
    p.host->click(kTurn);
    p.until_there("galaxy-map");
    const auto cut = [&] {
        p.line->weather().cut = 10'000;
        p.until("the cut", [&] { return !p.joined->guest().here(); });
        const Millis since = p.now;
        CHECK(p.there() == "galaxy-map");  // his screen stays as it is, with a sign over it
        CHECK(p.joined->sign().starts_with("No connection, trying again ("));
        look(p, "sign");
        p.until("the box", [&] { return p.there() == "choice-box"; });
        CHECK(p.now - since >= app::JoinedGame::kTriesFor - 5000);
        CHECK(p.joined->sign() == "No connection");
        p.rest();
        look(p, "no-connection");
    };
    cut();
    // Another minute.
    p.key_there('1');
    p.rest();
    CHECK(p.there() == "galaxy-map");
    CHECK(p.joined->sign().starts_with("No connection, trying again ("));
    p.line->weather().cut = 0;
    p.until("the line", [&] { return p.joined->guest().here(); });
    p.rest();
    CHECK(p.joined->sign().empty());
    CHECK(p.there() == "galaxy-map");
    CHECK(app::issue_command(*p.guest, {.player = 1, .order = sim::SetTaxRate{.percent = 20}}).ok());
    // The main menu: the game is gone here, and his seat waits for him there.
    int menus = 0;
    p.guest->main_menu = [&] {
        ++menus;
        return ui::Transition::restart(app::others_play_screen(*p.guest, "menu"));
    };
    cut();
    p.key_there('2');
    p.rest();
    CHECK(menus == 1);
    CHECK_FALSE(p.guest->save);
    CHECK_FALSE(p.guest->in_game);
    CHECK_FALSE(p.guest->net_game);
    CHECK_FALSE(p.hosted->host()->guests().at(1).here);
    CHECK(p.host->session.far_people.contains(1));
    fs::remove_all(folder);
}

TEST_CASE("network windows: the GAME menu of a guest saves nothing and says so (#2493, needs MOO2_LBX_DIR)",
          "[app][net][hotseat][data]") {
    const fs::path save = content::from_utf8(battle_save());
    const fs::path folder = test::unique_root("openmoo2-net-guest-menu");
    fs::create_directories(folder);
    Two p(save, folder, {.least = 1, .most = 10});
    p.until("the choice", [&] { return p.host->shown() == "next-player" && !p.host->stack.fading(); });
    p.rest();
    p.host->click(kFirstLine);
    p.until("the host's map", [&] { return p.host->shown() == "galaxy-map" && !p.host->stack.fading(); });
    p.rest();
    p.host->click(kTurn);
    p.until_there("galaxy-map");
    p.guest->save_dir = folder / "saves";
    app::Options options;
    options.data_dir = data_folder();
    options.save_dir = content::to_utf8(p.guest->save_dir);
    const auto menu = [&] {
        auto opened_menu = app::open_game_menu(options, *p.guest, {});
        INFO((opened_menu ? std::string{} : opened_menu.error()));
        REQUIRE(opened_menu.has_value());
        p.guest_screens->push(std::move(*opened_menu));
        p.until_there("game-menu");
    };
    menu();
    p.key_there('s');
    p.until_there("notice-box");
    const auto* box = dynamic_cast<const ui::NoticeBoxScreen*>(p.guest_screens->top());
    REQUIRE(box != nullptr);
    CHECK(box->text() == "This game is saved by the other computer, the one that runs it.");
    look(p, "no-save");
    p.click_there(kAnywhere);
    p.until_there("game-menu");
    CHECK_FALSE(fs::exists(p.guest->save_dir));
    // A new game: he is asked, and from then on he is no part of the network game.
    p.key_there('n');
    p.until_there("confirm-box");
    p.key_there('y');
    p.rest();
    CHECK_FALSE(p.guest->net_game);
    CHECK_FALSE(p.guest->door);
    CHECK_FALSE(p.guest->in_game);
    CHECK_FALSE(p.hosted->host()->guests().at(1).here);
    CHECK_FALSE(fs::exists(p.guest->save_dir));  // nothing of the copy was kept
    fs::remove_all(folder);
}

// The box of REMOVE over the room, in both languages, and what the room shows after each of its answers.
TEST_CASE("network windows: REMOVE asks what becomes of the empire, and does it (S206, #2766, needs MOO2_LBX_DIR)",
          "[app][net][hotseat][data]") {
    const fs::path save = content::from_utf8(battle_save());
    const auto [language, end] = GENERATE(std::pair{Language::english, "en"}, std::pair{Language::german, "de"});
    const std::size_t answer = GENERATE(0U, 1U, 2U);
    CAPTURE(end, answer);
    const fs::path folder = test::unique_root("openmoo2-net-remove");
    fs::create_directories(folder / "saves");
    Two p(save, folder, {.least = 1, .most = 10});
    app::Session& session = p.host->session;
    session.language = language;
    session.save_dir = folder / "saves";
    // The person here is through and the guest plays: the room lies over the console.
    p.until("the choice", [&] { return p.host->shown() == "next-player" && !p.host->stack.fading(); });
    p.rest();
    p.host->click(kFirstLine);
    p.until("the host's map", [&] { return p.host->shown() == "galaxy-map" && !p.host->stack.fading(); });
    p.rest();
    p.host->click(kTurn);
    p.until_there("galaxy-map");
    REQUIRE(p.host->shown() == "hand-over");
    auto room = app::net_room_screen(session, "two");
    INFO((room ? std::string{} : room.error()));
    REQUIRE(room.has_value());
    const auto* const shown = dynamic_cast<const ui::NetRoomScreen*>(room->get());
    const auto button = shown->place_of(ui::NetRoomAction::remove, 1);
    REQUIRE(button.has_value());
    p.host->stack.set_canvas({960, 540});
    p.host->stack.push(std::move(*room));
    const auto clicks = [&](const render::Rect& on) {
        p.rest();
        ui::InputEvent e;
        e.pos = p.host->stack.top()->in_picture(render::Point{on.x + on.w / 2, on.y + on.h / 2});
        e.button = ui::MouseButton::left;
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            p.host->stack.handle(e);
        }
    };
    clicks(*button);
    const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(p.host->stack.top());
    REQUIRE(box != nullptr);
    CHECK(box->options().size() == 3);
    CHECK(box->pages().size() == 1);  // all of it is seen at once
    CHECK(box->words().text.find("KEPT1") != std::string::npos);
    const auto place = box->option_rect(answer);
    REQUIRE(place.has_value());
    if (answer == 0) {
        look(p.host->stack, std::format("remove-{}-box", end));
    }
    clicks(*place);
    for (int n = 0; n < 20; ++n) {
        p.round();
    }
    CHECK(fs::exists(folder / "saves" / "KEPT1.omsave"));
    CHECK_FALSE(p.joined->guest().here());
    const app::NetRoom now = p.hosted->waiting_room();
    const bool listed = std::ranges::any_of(now.seats, [](const auto& seat) { return seat.person.empire == 1; });
    CHECK(listed == (answer == 0));
    const auto& his = session.save->players[1].raw;
    CHECK((his[save::kSeatEliminatedOffset] != 0) == (answer == 2));
    CHECK((his[save::kSeatControlOffset] == save::kHumanControl) == (answer != 1));
    p.host->stack.push([&] {
        auto after = app::net_room_screen(session, "two");
        REQUIRE(after.has_value());
        return std::move(*after);
    }());
    constexpr std::array<const char*, 3> kAfter{"seat-waits", "computer-plays", "empire-gone"};
    look(p.host->stack, std::format("remove-{}-{}", end, kAfter.at(answer)));
    fs::remove_all(folder);
}

TEST_CASE("network windows: a guest hears at once that the game was closed (#2493, needs MOO2_LBX_DIR)",
          "[app][net][hotseat][data]") {
    const fs::path save = content::from_utf8(battle_save());
    const fs::path folder = test::unique_root("openmoo2-net-guest-closed");
    fs::create_directories(folder);
    Two p(save, folder, {.least = 1, .most = 10});
    p.until("the line", [&] { return p.joined->guest().here(); });
    p.rest();
    p.hosted->close();
    const Millis since = p.now;
    p.until("the box", [&] { return p.there() == "choice-box"; });
    CHECK(p.now - since < 3000);
    CHECK(p.joined->guest().closed());
    fs::remove_all(folder);
}

TEST_CASE(
    "network windows: a guest hears that the game is over, and can wait for the next one (#2493, needs MOO2_LBX_DIR)",
    "[app][net][hotseat][data]") {
    const fs::path save = content::from_utf8(battle_save());
    const fs::path folder = test::unique_root("openmoo2-net-guest-over");
    fs::create_directories(folder);
    Two p(save, folder, {.least = 1, .most = 10});
    p.until("the choice", [&] { return p.host->shown() == "next-player" && !p.host->stack.fading(); });
    p.rest();
    p.host->click(kFirstLine);
    p.until("the host's map", [&] { return p.host->shown() == "galaxy-map" && !p.host->stack.fading(); });
    p.rest();
    p.host->click(kTurn);
    p.until_there("galaxy-map");
    p.host->session.in_game = false;  // the main menu at the host, in the middle of his turn
    p.until("the box", [&] { return p.there() == "choice-box"; });
    p.rest();
    CHECK(p.there() == "choice-box");
    look(p, "game-over");
    p.key_there('1');
    p.rest();
    CHECK(p.there() == "hand-over");
    look(p, "console-over");
    const auto* console = dynamic_cast<const ui::HandOverScreen*>(p.guest_screens->top());
    REQUIRE(console != nullptr);
    CHECK(console->others().line == "The game is over");
    // A game runs there again (a load puts nobody at the computer, as here): his map opens.
    p.host->session.in_game = true;
    app::leave_computer(p.host->session);
    p.until_there("galaxy-map");
    // And once more: he hears it again, and goes to the main menu.
    int menus = 0;
    p.guest->main_menu = [&] {
        ++menus;
        return ui::Transition::restart(app::others_play_screen(*p.guest, "menu"));
    };
    p.host->session.in_game = false;
    p.until("the box again", [&] { return p.there() == "choice-box"; });
    p.rest();
    p.key_there('2');
    p.rest();
    CHECK(menus == 1);
    CHECK_FALSE(p.guest->net_game);
    fs::remove_all(folder);
}
