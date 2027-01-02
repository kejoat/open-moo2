// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The turn of a network game with the real windows of the host (#2455, docs/design/network-step-5.md). Owner's PC only:
// MOO2_LBX_DIR names the data folder, OPENMOO2_HOTSEAT_BATTLE_SAVE a save in which the fleets of the people 0 and 1
// stand at one star and person 1 will be asked, OPENMOO2_COUNCIL_TURN_CASES a list whose first word in a line is a save
// before a council (council_turn_data_test.cpp).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/turn_run.hpp"
#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "net_computers.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/round_windows.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/races_screen.hpp"

using namespace net_computers;
using Kind = app::BattleQuestion::Kind;

namespace {

// The program of the host with its windows, person 1 (or `far`) at another computer.
struct Host {
    Host(const fs::path& save, const std::string& data, const fs::path& folder, sim::PlayerId far, Net::Thinks thinks)
        : game(test::open(save, data, save::SidecarMode::modern, raw_tables(), folder, DataLanguage::automatic, true)),
          table(game->session) {
        // The recorded saves go by the original's rules, which no network game may have: only the windows count here.
        net.open(table, game->session, {}, recommended_rules());
        net.host->give_away(far);
        game->session.guests = net.host;
        guest = program(content::from_utf8(data), std::nullopt);
        app::GameList own = net.list;
        own.options.clear();
        net.guests[far] = net.make_guest(far, own, std::move(thinks));
        REQUIRE(net.guests[far]->join());
        guest->door = std::make_shared<app::Door>(net.guests[far]->line(), far);
        if (game->shown() == "hand-over") {  // a saved network game shows nothing before the others can come
            app::show_net_game(game->session, game->stack, "network game");
        }
    }
    // One moment of the program: its windows, then the lines.
    std::string frame() {
        game->stack.tick();
        net.step();
        return game->shown();
    }
    // The turn goes on until `ends` says so. Every window here is counted and clicked away.
    void run(const std::function<bool(const std::string&)>& ends) {
        std::string last;
        for (int n = 0; n < 20'000; ++n) {
            const std::string shown = frame();
            if (ends(shown)) {
                return;
            }
            if (shown == "turn-battles") {
                last.clear();
                continue;
            }
            if (last != shown) {
                last = shown;
                ++windows[shown];
            }
            if (n % 60 == 59) {
                const auto word = net.guests.begin()->second->turn();
                if (word->asked) {
                    waited_for[shown] = *word->asked;
                }
                game->click({320, 300});
            }
        }
        INFO("shown: " << game->shown() << ", notice: " << game->session.data_notice);
        CHECK(ends(game->shown()));
    }

    Net net{{.least = 1, .most = 10}};
    std::unique_ptr<test::Game> game;
    app::HostTable table;
    std::unique_ptr<app::Session> guest{};
    std::map<std::string, int> windows{};
    std::map<std::string, int> waited_for{};
};

std::string data_folder() {
    return content::environment_variable("MOO2_LBX_DIR");
}

}  // namespace

TEST_CASE(
    "network turn with windows: a battle of both people opens at both computers, each window once "
    "(#2455, needs MOO2_LBX_DIR)",
    "[app][net][hotseat][data]") {
    const std::string save = content::environment_variable("OPENMOO2_HOTSEAT_BATTLE_SAVE");
    if (data_folder().empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_BATTLE_SAVE is not set");
    }
    const fs::path folder = test::unique_root("openmoo2-net-windows");
    fs::create_directories(folder);
    const fs::path file = folder / "WAITS.omsave";
    std::map<Kind, int> seen;
    const Net::Thinks attacks = [&seen](const app::TurnQuestion& q) -> std::optional<std::pair<int, int>> {
        ++seen[q.question->kind];
        if (q.question->kind != Kind::target) {
            return app::kNoBattleAnswer;
        }
        const auto copy = app::copy_from_bytes(q.copy);
        REQUIRE(copy.has_value());
        const sim::TurnState there = state_of(copy->game);
        return first_enemy(there, there.num_players, q.question->star, 1);
    };
    const auto next_player = [](const std::string& shown) { return shown == "next-player"; };
    app::ReplayBytes through, loaded;
    {
        Host h(content::from_utf8(save), data_folder(), folder, 1, attacks);
        REQUIRE(h.game->shown() == "next-player");
        // Person 1 is through at the other computer, person 0 ends the turn here. By the row person 0 is first, and no
        // program of a guest sits down before his turn: so he goes to the table past the line.
        const auto over_the_line = std::exchange(
            h.guest->door,
            std::make_shared<app::Door>([&h](const app::Request& r) { return std::optional{h.table.answer(1, r)}; },
                                        sim::PlayerId{1}));
        REQUIRE(app::sit_down_far(*h.guest).empty());
        CHECK_FALSE(app::finish_seat(*h.guest));
        h.guest->door = over_the_line;
        app::leave_computer(h.game->session);
        h.net.steps(100);
        h.game->click({250, 222});
        h.run([](const std::string& shown) { return shown == "galaxy-map"; });
        h.windows.clear();
        h.game->run(60);
        h.game->click({576, 455});
        // Saved while the turn waits for him.
        h.run([&h](const std::string&) { return h.net.host->asked().has_value(); });
        CHECK(h.game->shown() == "turn-battles");
        const std::string error = app::write_quick_save(h.game->session, file);
        INFO(error);
        REQUIRE(error.empty());
        h.run(next_player);
        CHECK(h.windows["battle-attacked"] == 1);
        CHECK(h.windows["combat-report"] == 1);
        CHECK(h.waited_for["combat-report"] == 0);  // the others see why they wait
        h.net.steps(5000);
        CHECK(seen == std::map<Kind, int>{{Kind::target, 1}, {Kind::attacked, 1}, {Kind::report, 1}});
        through = app::replay_image(*h.game->session.save);
    }
    seen.clear();
    {
        // Another run of the program goes on with that file: the same question, the same game.
        Host h(file, data_folder(), folder, 1, attacks);
        CHECK_FALSE(h.game->session.person_numbers.empty());
        REQUIRE(h.game->shown() == "turn-battles");
        h.run(next_player);
        CHECK(seen[Kind::target] == 1);
        h.net.steps(5000);
        CHECK(seen == std::map<Kind, int>{{Kind::target, 1}, {Kind::attacked, 1}, {Kind::report, 1}});
        loaded = app::replay_image(*h.game->session.save);
    }
    {
        // And one that loads it before anybody can join, then gives the seat to somebody elsewhere (--load with
        // --host): the turn goes on with its record, once. The guest does not come, so his time for the question runs
        // out.
        const auto game = test::open(file, data_folder(), save::SidecarMode::modern, raw_tables(), folder,
                                     DataLanguage::automatic, true);
        app::Session& host = game->session;
        REQUIRE(game->shown() == "hand-over");  // nothing of the turn is seen before the game is open
        Millis now = 0;
        const auto line = std::make_shared<bad_line::Connector>(now, bad_line::Weather{}, 1);
        const auto hosted = std::make_shared<app::HostedGame>(host, line, [&now] { return now; });
        REQUIRE(hosted->open({1}).has_value());
        host.net_game = hosted;
        app::show_net_game(host, game->stack, "network game");
        const auto date = [&host] { return save::full_stardate(*host.save); };
        const auto before = date();
        app::ProgramWords words;
        const auto round = [&](int n) {
            now += 16;
            game->stack.tick();
            app::windows_of_the_round(host, game->stack, words);
            const std::string shown = game->shown();
            if (n % 60 == 0 && (shown == "battle-attacked" || shown == "combat-report" || shown == "hand-over")) {
                game->click({320, 300});
            } else if (n % 60 == 0 && shown == "battle-target") {
                game->key(ui::Key::escape);  // person 0 attacks nobody
            }
        };
        for (int n = 1; n < 60'000 && date() == before; ++n) {
            round(n);
        }
        INFO("the host shows " << game->shown());
        CHECK(date() == before + 1);
        for (int n = 1; n < 600; ++n) {
            round(n);
        }
        CHECK(date() == before + 1);
        CHECK(app::console_notice(host).find("another version") == std::string::npos);
        host.net_game.reset();
    }
    // The name and the slot are those of the file.
    for (app::ReplayBytes* bytes : {&through, &loaded}) {
        std::fill_n(bytes->begin() + 0x04, 0x25, std::uint8_t{0});
        (*bytes)[0x43] = 0;
        std::fill_n(bytes->begin() + save::kBattleSwitchOffset, 5, std::uint8_t{0});
    }
    CHECK(through == loaded);
    fs::remove_all(folder);
}

TEST_CASE("network turn with windows: the council of the last person meets at his computer (#2455, needs MOO2_LBX_DIR)",
          "[app][net][council][data]") {
    const std::string cases = content::environment_variable("OPENMOO2_COUNCIL_TURN_CASES");
    if (data_folder().empty() || cases.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_COUNCIL_TURN_CASES is not set");
    }
    constexpr std::size_t kLastVote = 0xE71;
    const fs::path folder = test::unique_root("openmoo2-net-council-windows");
    fs::create_directories(folder);
    std::ifstream in(content::from_utf8(cases));
    REQUIRE(in);
    int meetings = 0;
    for (std::string line; std::getline(in, line) && meetings == 0;) {
        std::string save;
        if (!(std::istringstream(line) >> save) || save[0] == '#') {
            continue;
        }
        INFO(save);
        const fs::path file = content::from_utf8(cases).parent_path() / content::from_utf8(save);
        const auto person = static_cast<sim::PlayerId>(
            save::living_seats(
                *test::open(file, data_folder(), save::SidecarMode::modern, raw_tables(), folder)->session.save)
                .front()
                .empire);
        int voted_for = -1;
        Host h(file, data_folder(), folder, person, [&](const app::TurnQuestion& q) {
            if (q.question->kind == Kind::council) {
                ++meetings;
                CHECK(q.question->human == static_cast<int>(person));
                // As in sim::CouncilPlan: 0 is the first candidate, 1 the second, 2 abstains.
                voted_for = q.question->council.candidate[1];
                return std::optional{std::pair{1, 0}};
            }
            return std::optional{app::kNoBattleAnswer};
        });
        const std::uint32_t before = static_cast<std::uint32_t>(save::full_stardate(*h.game->session.save));
        h.game->run(5);
        h.game->click({578, 453});
        h.run([&](const std::string&) {
            return static_cast<std::uint32_t>(save::full_stardate(*h.game->session.save)) != before;
        });
        CHECK(h.windows["council"] == 0);  // not here
        if (meetings > 0) {
            CHECK(meetings == 1);
            CHECK(int{h.game->session.save->players[person].raw[kLastVote]} == voted_for);
        }
    }
    CHECK(meetings == 1);
    fs::remove_all(folder);
}

TEST_CASE("network turn with windows: nobody answers for a person at another computer (#2489, needs MOO2_LBX_DIR)",
          "[app][net][hotseat][data]") {
    const std::string save = content::environment_variable("OPENMOO2_HOTSEAT_BATTLE_SAVE");
    if (data_folder().empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_BATTLE_SAVE is not set");
    }
    const fs::path folder = test::unique_root("openmoo2-net-talk");
    fs::create_directories(folder);
    Host h(content::from_utf8(save), data_folder(), folder, 1,
           [](const app::TurnQuestion&) { return std::optional{app::kNoBattleAnswer}; });
    // The audience with `other` as somebody at this program clicks it.
    const auto audience = [](app::Session& session, std::uint16_t other) {
        auto screen = app::open_diplomacy_screen(session);
        INFO((screen ? std::string{} : screen.error()));
        REQUIRE(screen.has_value());
        auto& races = dynamic_cast<ui::RacesScreen&>(**screen);
        const auto& rows = races.view().rows;
        const auto row = std::ranges::find_if(rows, [&](const auto& r) { return r.empire == other; });
        REQUIRE(row != rows.end());
        ui::InputEvent press;
        press.type = ui::InputEvent::Type::mouse_down;
        press.button = ui::MouseButton::left;
        const auto middle = [](render::Rect r) { return render::Point{r.x + r.w / 2, r.y + r.h / 2}; };
        press.pos = middle(ui::kRacesButtons[0]);
        (void)races.handle(press);
        REQUIRE(races.state().mode == ui::RacesMode::audience);
        press.pos = middle(ui::races_portrait_rect(static_cast<std::size_t>(row - rows.begin())));
        ui::Transition next = races.handle(press);
        REQUIRE(next.next != nullptr);
        const auto* box = dynamic_cast<const ui::NoticeBoxScreen*>(next.next.get());
        return box != nullptr ? box->text() : std::string{next.next->name()};
    };
    const auto not_yet = [](const app::Session& session) {  // with German data the program speaks German
        return std::string{session.language == Language::german
                               ? "Mit jemandem an einem anderen Computer kannst du noch nicht sprechen."
                               : "You cannot talk to a person at another computer yet."};
    };
    REQUIRE(app::take_seat(h.game->session, 0, "talk").has_value());
    CHECK(audience(h.game->session, 1) == not_yet(h.game->session));
    (void)app::finish_seat(h.game->session);
    app::leave_computer(h.game->session);
    // And the other way round.
    h.net.steps(100);  // "turn" says that it is his
    REQUIRE(app::sit_down_far(*h.guest).empty());
    CHECK(audience(*h.guest, 0) == not_yet(*h.guest));
    fs::remove_all(folder);
}

TEST_CASE(
    "network turn with windows: a new game at the host opens no map of somebody elsewhere (#2489, needs MOO2_LBX_DIR)",
    "[app][net][hotseat][data]") {
    const std::string save = content::environment_variable("OPENMOO2_HOTSEAT_BATTLE_SAVE");
    if (data_folder().empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_BATTLE_SAVE is not set");
    }
    const fs::path folder = test::unique_root("openmoo2-net-new-game");
    fs::create_directories(folder);
    const auto game =
        test::open(content::from_utf8(save), data_folder(), save::SidecarMode::modern, raw_tables(), folder);
    app::Session& host = game->session;
    Millis now = 0;
    const auto line = std::make_shared<bad_line::Connector>(now, bad_line::Weather{}, 1);
    const auto hosted = std::make_shared<app::HostedGame>(host, line, [&now] { return ++now; });
    REQUIRE(hosted->open({0, 1}).has_value());
    host.net_game = hosted;
    app::Options options;
    options.data_dir = data_folder();
    options.seed = 7;
    sim::NewGameSettings settings;
    settings.players = 3;
    const auto screen = app::start_new_game(options, host, settings, app::NewGameChoices{0, "RULER", 0, {}, {}});
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen.has_value());
    CHECK((*screen)->name() == "hand-over");
    CHECK(app::person_elsewhere(host));  // the only person of the new game has his seat at the other computer
    CHECK_FALSE(app::human_at_computer(host).has_value());
    host.net_game.reset();
    fs::remove_all(folder);
}
