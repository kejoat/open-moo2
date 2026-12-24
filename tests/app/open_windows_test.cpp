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
