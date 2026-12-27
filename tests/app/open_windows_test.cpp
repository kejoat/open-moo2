// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows after a turn in a save (#554): their lines, and which game a save holds while a window is open. Made-up
// data; the windows themselves: open_windows_data_test.cpp.
#include "openmoo2/app/open_windows.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/save/sidecar.hpp"

using namespace openmoo2;

TEST_CASE("open windows: what waits comes back from its lines", "[app][reports][open-windows]") {
    CHECK(app::format_waiting_windows({}).empty());
    app::WaitingWindows w;
    w.empire = 12;
    w.invaders = sim::InvaderNotice{.room = true, .line = 2};
    w.news = {{.kind = 7, .intro = "One | two", .text = "100 % of\nit \x81\xFC"},
              {.kind = 0, .intro = {}, .text = "x"}};
    w.reports = {"A report", ""};
    w.summary = true;
    const std::vector<std::string> lines = app::format_waiting_windows({&w, 1});
    for (const std::string& line : lines) {
        for (const char c : line) {
            CHECK((c >= 0x20 && c < 0x7F));
        }
    }
    const std::vector<app::WaitingWindows> blocks = app::parse_waiting_windows(lines);
    REQUIRE(blocks.size() == 1);
    const app::WaitingWindows& back = blocks[0];
    CHECK(back.empire == 12);
    REQUIRE(back.invaders);
    CHECK((back.invaders->room && back.invaders->line == 2));
    CHECK(back.news == w.news);
    CHECK(back.reports == w.reports);
    CHECK(back.summary);
}

TEST_CASE("open windows: a save names the humans still to be told that they fell (#599)",
          "[app][reports][open-windows][hotseat]") {
    app::Session session;
    session.game_mode = save::SidecarMode::modern;
    session.save = std::make_shared<const save::SaveFile>();
    session.seats = std::make_shared<app::SeatMemory>();
    CHECK(app::waiting_window_lines(session).empty());
    session.seats->fallen = {3, 1};
    const std::vector<std::string> lines = app::waiting_window_lines(session);
    REQUIRE(app::parse_waiting_windows(lines).size() == 1);
    CHECK(app::parse_waiting_windows(lines)[0].fallen == std::vector<std::uint16_t>{3, 1});
    CHECK(app::parse_waiting_windows(lines)[0].summary == false);
    // Beside what another empire has waiting since the load.
    session.loaded_windows = {app::WaitingWindows{.empire = 2, .reports = {"a"}}};
    const std::vector<app::WaitingWindows> both = app::parse_waiting_windows(app::waiting_window_lines(session));
    REQUIRE(both.size() == 2);
    CHECK(both[0].empire == 2);
    CHECK(both[0].reports == std::vector<std::string>{"a"});
    CHECK(both[1].empire == session.viewer);
    CHECK(both[1].fallen == std::vector<std::uint16_t>{3, 1});
    CHECK(app::parse_waiting_windows(std::vector<std::string>{"fallen 99", "fallen x", "fallen"}).empty());
    session.game_mode = save::SidecarMode::classic;
    CHECK(app::waiting_window_lines(session).empty());
}

TEST_CASE("open windows: a save keeps every report and every notice of the program (#1543)",
          "[app][reports][open-windows][hotseat]") {
    for (const std::size_t many : {99U, 100U, 101U, 256U}) {
        app::WaitingWindows w;
        for (std::size_t n = 0; n < many; ++n) {
            w.reports.push_back("Report " + std::to_string(n) + " 100 % | \x81");
        }
        const auto back = app::parse_waiting_windows(app::format_waiting_windows({&w, 1}));
        REQUIRE(back.size() == 1);
        CHECK(back[0].reports == w.reports);
    }
    app::Session session;
    session.game_mode = save::SidecarMode::modern;
    session.save = std::make_shared<const save::SaveFile>();
    session.seats = std::make_shared<app::SeatMemory>();
    session.seats->notices = {"one | %", "two"};
    const auto back = app::parse_waiting_windows(app::waiting_window_lines(session));
    REQUIRE(back.size() == 1);
    CHECK(back[0].notices == session.seats->notices);
    CHECK(back[0].reports.empty());
}

TEST_CASE("open windows: damaged lines are left out, long texts still fit a line", "[app][reports][open-windows]") {
    const std::vector<std::string> bad{"news",       "news x a|b", "news 1 %4|b", "news 999 a|b", "invaders 2 0",
                                       "empire 200", "what",       "report %zz",  "report good"};
    const std::vector<app::WaitingWindows> blocks = app::parse_waiting_windows(bad);
    REQUIRE(blocks.size() == 1);
    const app::WaitingWindows& w = blocks[0];
    CHECK(w.news.empty());
    CHECK_FALSE(w.invaders);
    CHECK(w.empire == 0);
    CHECK(w.reports == std::vector<std::string>{"good"});
    app::WaitingWindows long_one;
    long_one.news = {{.kind = 1, .intro = std::string(5000, '\x01'), .text = std::string(5000, 'a')}};
    for (const std::string& line : app::format_waiting_windows({&long_one, 1})) {
        CHECK(line.size() <= 4096);
    }
}

TEST_CASE("open windows: a save goes back behind an open window until it is closed or an order is given",
          "[app][reports][open-windows]") {
    app::Session session;
    session.game_mode = save::SidecarMode::modern;
    const auto before = std::make_shared<const save::SaveFile>();
    const auto read = std::make_shared<const save::SaveFile>();
    session.save = before;
    session.pending_news = {{.kind = 1, .intro = "a", .text = "b"}};
    app::OpenWindow state = app::before_window(session);
    session.pending_news.clear();
    session.save = read;
    app::window_opened(session, std::move(state));
    CHECK(app::game_to_save(session) == before);
    CHECK(app::waiting_window_lines(session).size() == 2);
    // Classic keeps to the original: nothing of it.
    session.game_mode = save::SidecarMode::classic;
    CHECK(app::game_to_save(session) == read);
    CHECK(app::waiting_window_lines(session).empty());
    session.game_mode = save::SidecarMode::modern;
    // An order was given over the window: the save holds it.
    session.save = std::make_shared<const save::SaveFile>();
    CHECK(app::game_to_save(session) == session.save);
    CHECK(app::waiting_window_lines(session).empty());
    session.save = read;
    session.open_window.reset();
    CHECK(app::game_to_save(session) == read);
}

TEST_CASE("open windows: what a loaded save says waits for its own empire", "[app][reports][open-windows]") {
    app::Session session;
    session.game_mode = save::SidecarMode::modern;
    session.loaded_windows = {app::WaitingWindows{.empire = 2, .reports = {"for two"}}};
    session.viewer = 1;
    app::restore_waiting_windows(session);
    CHECK(session.pending_reports.empty());
    CHECK(app::waiting_window_lines(session).size() == 2);  // a save made now still has it
    session.viewer = 2;
    app::restore_waiting_windows(session);
    CHECK(session.pending_reports == std::vector<std::string>{"for two"});
    CHECK(session.loaded_windows.empty());
}

namespace {
// A game in which the viewer, empire 1, has a colony on planet 4 and nobody has one on planet 5.
std::shared_ptr<const save::SaveFile> game_with_colony() {
    auto game = std::make_shared<save::SaveFile>();
    game->planets.resize(6);
    for (save::Planet& p : game->planets) {
        p.colony = 0xFFFF;
    }
    game->colonies.resize(3);
    game->colonies[2].owner = 1;
    game->colonies[2].planet = 4;
    game->planets[4].colony = 2;
    return game;
}
}  // namespace

TEST_CASE("open windows: a landing that is on the screen is still to come in a save (#1145)",
          "[app][reports][open-windows]") {
    app::Session session;
    session.game_mode = save::SidecarMode::modern;
    session.viewer = 1;
    session.save = game_with_colony();
    // As the scene does it: the landing waits no more, the open window knows of it.
    app::OpenWindow open = app::before_window(session);
    open.waiting.landing = std::uint16_t{4};
    app::window_opened(session, std::move(open));
    CHECK(app::game_to_save(session) == session.save);  // the colony stands in the save
    const std::vector<std::string> lines = app::waiting_window_lines(session);
    CHECK(lines == std::vector<std::string>{"empire 1", "landing 4"});
    // The name was given, an order: the question does not come again. The same when the prompt was closed.
    session.save = game_with_colony();
    CHECK(app::waiting_window_lines(session).empty());
    session.open_window.reset();
    CHECK(app::waiting_window_lines(session).empty());
    // One that has not opened yet waits as well; Classic writes nothing of it.
    session.pending_landing = std::uint16_t{4};
    CHECK(app::waiting_window_lines(session) == lines);
    session.game_mode = save::SidecarMode::classic;
    CHECK(app::waiting_window_lines(session).empty());
}

TEST_CASE("open windows: a loaded landing goes on for the human who founded the colony (#1145)",
          "[app][reports][open-windows][hotseat]") {
    const auto load = [](std::uint16_t viewer, std::vector<std::string> lines) {
        app::Session session;
        session.game_mode = save::SidecarMode::modern;
        session.save = game_with_colony();
        session.viewer = viewer;
        session.loaded_windows = app::parse_waiting_windows(lines);
        app::restore_waiting_windows(session);
        return std::pair{session.pending_landing, session.loaded_windows.size()};
    };
    using Waits = std::optional<std::uint16_t>;
    CHECK(load(1, {"empire 1", "landing 4"}) == std::pair{Waits{4}, std::size_t{0}});
    CHECK(load(0, {"empire 1", "landing 4"}) == std::pair{Waits{}, std::size_t{1}});  // it waits for its own human
    // No colony there, a planet the game has not, no number.
    CHECK_FALSE(load(1, {"empire 1", "landing 5"}).first);
    CHECK_FALSE(load(1, {"empire 1", "landing 60"}).first);
    CHECK_FALSE(load(1, {"empire 1", "landing 65535"}).first);
    CHECK_FALSE(load(1, {"empire 1", "landing x"}).first);
    CHECK_FALSE(load(1, {"empire 1", "report a save of before"}).first);
}

TEST_CASE("open windows: two people at one computer, the news of both wait in a save (#1008)",
          "[app][reports][open-windows][hotseat]") {
    // The game was closed while the first human's news were open and loaded again; the second one sits down first, and
    // the game is closed while his news are open.
    app::Session session;
    session.game_mode = save::SidecarMode::modern;
    session.save = std::make_shared<const save::SaveFile>();
    session.loaded_windows = {app::WaitingWindows{.empire = 0, .news = {{.kind = 1, .intro = "a", .text = "first"}}}};
    session.viewer = 1;
    app::restore_waiting_windows(session);
    CHECK(session.pending_news.empty());
    session.pending_news = {{.kind = 1, .intro = "a", .text = "second"}};
    app::OpenWindow state = app::before_window(session);
    session.pending_news.clear();
    session.save = std::make_shared<const save::SaveFile>();
    app::window_opened(session, std::move(state));

    session.loaded_windows = app::parse_waiting_windows(app::waiting_window_lines(session));
    session.open_window.reset();
    REQUIRE(session.loaded_windows.size() == 2);
    // Loaded again, each gets his own, in any order.
    for (const std::uint16_t human : {std::uint16_t{1}, std::uint16_t{0}}) {
        session.viewer = human;
        session.pending_news.clear();
        app::restore_waiting_windows(session);
        REQUIRE(session.pending_news.size() == 1);
        CHECK(session.pending_news[0].text == (human == 0 ? "first" : "second"));
    }
    CHECK(session.loaded_windows.empty());
    // Two blocks of one empire are one.
    const std::vector<std::string> twice{"empire 3", "report a", "empire 4", "report b", "empire 3", "report c"};
    const auto merged = app::parse_waiting_windows(twice);
    REQUIRE(merged.size() == 2);
    CHECK(merged[0].reports == std::vector<std::string>{"a", "c"});
    CHECK(merged[1].reports == std::vector<std::string>{"b"});
}
