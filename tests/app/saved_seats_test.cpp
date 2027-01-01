// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a save says about the people of a network game (saved_seats.hpp, #2766): whose seats are at other computers, and
// the news somebody there has got and not read. Written and read again by a program of its own, as after a crash.
#include "openmoo2/app/saved_seats.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/alone_question.hpp"
#include "../../src/app/src/mod_scripts.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/net_messages.hpp"
#include "openmoo2/app/net_play.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/start_screens.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "script_question.hpp"
#include "seat_keys.hpp"
#include "two_tables.hpp"

using namespace two_tables;

namespace {

std::vector<std::string> stories(const app::Session& session) {
    std::vector<std::string> out;
    for (const ui::NewsStory& story : session.pending_news) {
        out.push_back(story.text);
    }
    return out;
}

fs::path saved(const app::Session& session, const char* name) {
    const fs::path file = test::unique_root("openmoo2-saved-seats") / (std::string{name} + ".omsave");
    fs::create_directories(file.parent_path());
    const std::string error = app::write_quick_save(session, file);
    INFO(error);
    REQUIRE(error.empty());
    return file;
}
std::vector<std::string> lines_in(const fs::path& file) {
    const auto read = save::read_remake_save_file(file);
    REQUIRE(read.has_value());
    return read->net_seats;
}
bool has_news(const std::vector<std::string>& lines) {
    return std::ranges::any_of(lines, [](const std::string& line) { return line.find(" news ") != std::string::npos; });
}

// A program that starts and loads this game to open it for the others at once (--load with --host): no question.
std::unique_ptr<app::Session> started_anew(const fs::path& data, const fs::path& file) {
    auto session = program(data, std::nullopt);
    app::Options options;
    options.data_dir = content::to_utf8(data);
    options.load = content::to_utf8(file);
    options.net_port = 47624;
    const auto screen = app::open_galaxy_map(options, *session);
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen.has_value());
    CHECK((*screen)->name() == "hand-over");
    REQUIRE(session->save);
    return session;
}

std::unique_ptr<app::Session> loaded_for_others(const fs::path& data, const fs::path& file, bool none) {
    return none ? program(data, std::nullopt) : started_anew(data, file);
}

// Person 1 sits at another computer and has just sat down for a turn with news. The person here is done.
struct NewsUnread {
    explicit NewsUnread(const char* folder) : t(data_with_boxes(folder), 2, {1}) {
        t.sit(0);
        t.end_seat(0);
        t.sit(1);
        t.end_seat(1);
        news_to_come(t, 1);
        t.end_turn();
        t.sit(0);
        t.end_seat(0);
        t.sit(1);
        told = stories(t.player(1));
        REQUIRE_FALSE(told.empty());
    }
    TwoTables t;
    std::vector<std::string> told{};
};

}  // namespace

TEST_CASE("saved seats: news that somebody elsewhere has got and not read come again after a crash (#2766)",
          "[app][net][save]") {
    NewsUnread g("openmoo2-saved-news");
    const fs::path file = saved(*g.t.host, "CRASH");
    const auto lines = lines_in(file);
    CHECK(std::ranges::count(lines, "1 elsewhere") == 1);
    CHECK(has_news(lines));
    const auto host = started_anew(g.t.data, file);
    CHECK(host->seats_elsewhere == std::set<std::uint16_t>{1});
    SECTION("at another computer") {
        app::HostTable table(*host);
        table.give_away(1);
        const auto guest = program(g.t.data, std::nullopt);
        guest->door = std::make_shared<app::Door>(
            [&table](const app::Request& r) { return std::optional{table.answer(1, r)}; }, sim::PlayerId{1});
        REQUIRE(app::sit_down_far(*guest).empty());
        CHECK(stories(*guest) == g.told);
        // A second crash changes nothing, and once the turn is over they are gone.
        CHECK(has_news(lines_in(saved(*host, "AGAIN"))));
        // The game has it that they are through with the windows of this turn.
        auto read = std::make_shared<save::SaveFile>(*host->save);
        sim::TurnState state = state_of(*read);
        state.reports_done = static_cast<sim::EmpireMask>(state.reports_done | 2U);
        REQUIRE_FALSE(save::apply_turn_state(*read, state, "read").has_value());
        const auto unread = std::exchange(host->save, std::move(read));
        CHECK_FALSE(has_news(lines_in(saved(*host, "READ"))));
        host->save = unread;
        // They end their turn.
        CHECK(has_news(app::saved_seat_lines(*host)));
        (void)app::finish_seat(*guest);
        CHECK(host->far_news.empty());
        const auto after = lines_in(saved(*host, "DONE"));
        CHECK_FALSE(has_news(after));
        CHECK(std::ranges::count(after, "1 elsewhere") == 1);
    }
    SECTION("somebody here goes on for them") {
        // The second lock: whoever forgets the question gets no map of somebody at another computer.
        CHECK_FALSE(app::take_seat(*host, 1, "saved seats").has_value());
        CHECK(host->pending_news.empty());
        host->seats_elsewhere.clear();  // "Go on alone"
        REQUIRE(app::take_seat(*host, 1, "saved seats").has_value());
        CHECK(stories(*host) == g.told);
        CHECK(host->far_news.empty());
    }
}

TEST_CASE("saved seats: whoever sits down here in the middle of that turn hears the news, once (#2766)",
          "[app][net][save]") {
    NewsUnread g("openmoo2-saved-news-here");
    app::Session& session = *g.t.host;
    // The way of the program: the host has the seat of somebody whose line is gone, and plays for them (S186).
    const auto host = std::make_shared<app::NetHost>(
        g.t.table, app::GameList{}, app::NetWait{}, [] { return net::Millis{0}; }, app::Luck{1});
    host->give_away(1, test::seat_key(5));
    session.guests = host;
    REQUIRE(host->play_here(1));
    CHECK(session.seats_elsewhere.contains(1));
    // What else he had got and not read: a box about a lost planet and the ships that have left.
    auto unread = std::make_shared<app::SeatNews>(*session.far_news.at(1));
    unread->reports = {std::string{app::kLostPlanetMark} + "0|3|Somewhere_Somebody"};
    REQUIRE(app::is_lost_planet_box(unread->reports.front()));
    unread->new_ships.leaving = {{.ship = 3, .star = 2, .order = 1}};
    unread->new_ships.command_points = 77;
    session.far_news[1] = unread;
    REQUIRE(app::take_seat(session, 1, "saved seats").has_value());
    CHECK(stories(session) == g.told);
    REQUIRE(session.pending_reports.size() == 1);
    CHECK_FALSE(app::is_lost_planet_box(session.pending_reports.front()));  // a sentence of this program
    REQUIRE(session.new_ships_unread.leaving.size() == 1);
    CHECK(session.new_ships_unread.command_points == 77);
    app::leave_computer(session);
    session.pending_news.clear();
    session.pending_reports.clear();
    REQUIRE(app::take_seat(session, 1, "saved seats").has_value());
    CHECK(session.pending_news.empty());
    CHECK(session.pending_reports.empty());
    session.guests.reset();
}

TEST_CASE("saved seats: lines of another turn, another form or of nobody do not count (#2766)", "[app][net][save]") {
    NewsUnread g("openmoo2-saved-lines");
    app::Session& host = *g.t.host;
    const auto good = app::saved_seat_lines(host);
    const auto news = std::ranges::find_if(good, [](const auto& line) { return line.starts_with("1 news "); });
    REQUIRE(news != good.end());
    const std::string date = std::to_string(save::full_stardate(*host.save));
    const std::string head = "1 news " + date + " " + std::to_string(app::kNetForm) + " ";
    REQUIRE(news->starts_with(head));
    const std::string bytes = news->substr(head.size());
    const auto read = [&host](std::vector<std::string> lines) {
        app::restore_saved_seats(host, lines);
        return host.far_news.size();
    };
    const auto original = app::write_news(*host.far_news.at(1));
    REQUIRE(original.has_value());
    CHECK(read({*news}) == 1);
    CHECK(*app::write_news(*host.far_news.at(1)) == *original);
    CHECK(read({"1 news 1 " + std::to_string(app::kNetForm) + " " + bytes}) == 0);
    CHECK(read({"1 news " + date + " 9999 " + bytes}) == 0);
    CHECK(read({head + bytes.substr(1)}) == 0);
    CHECK(read({head + "zz" + bytes.substr(2)}) == 0);
    CHECK(read({*news, head + "0"}) == 0);  // one broken part, so none of them
    CHECK(read({"3 news " + date + " " + std::to_string(app::kNetForm) + " " + bytes}) == 0);  // a computer player
    CHECK(read({"1 elsewhere", "3 elsewhere", "200 elsewhere", "-1 elsewhere", "1 elsewhere now", "", "1"}) == 0);
    CHECK(host.seats_elsewhere == std::set<std::uint16_t>{1});
    CHECK(read({}) == 0);
    CHECK(host.seats_elsewhere.empty());
}

TEST_CASE("saved seats: a game at one computer has nothing of it, and a guest is not told (#2766)",
          "[app][net][save]") {
    NewsUnread g("openmoo2-saved-none");
    CHECK(lines_in(saved(*g.t.one, "ONE")).empty());
    const save::Sidecar beside = app::make_sidecar(*g.t.host);
    REQUIRE_FALSE(beside.net_seats.empty());
    CHECK(save::copy_sidecar_for(beside, *g.t.host->save, 1).net_seats.empty());
    CHECK(app::saved_seat_lines(g.t.player(1)).empty());
    g.t.host->game_mode = save::SidecarMode::classic;
    CHECK(app::saved_seat_lines(*g.t.host).empty());
}

// S204: whoever opens a game of several computers without the others is told that he will see their empires, before
// anything of the game is shown: neither the list of the players, nor the only person's map, nor a waiting turn.
namespace {

class Menu final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "main-menu"; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& /*surface*/) override {}
};

void clicks(ui::ScreenStack& screens, const render::Rect& on) {
    ui::InputEvent e;
    e.button = ui::MouseButton::left;
    e.pos = {on.x + on.w / 2, on.y + on.h / 2};
    for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
        e.type = type;
        screens.handle(e);
    }
}

}  // namespace

TEST_CASE("saved seats: nothing of a loaded network game is seen before the question is answered (S204, #2766)",
          "[app][net][save]") {
    enum class Saved { several, only, turn, here, classic };
    const auto how = GENERATE(Saved::several, Saved::only, Saved::turn, Saved::here, Saved::classic);
    const auto language = GENERATE(Language::english, Language::german);
    CAPTURE(how, language);
    const fs::path data = data_with_boxes("openmoo2-saved-alone");
    const auto host = program(data, how == Saved::only ? with_one_person(game_of(2)) : game_of(2));
    host->viewer = how == Saved::only ? 1 : 0;
    if (how != Saved::here) {
        host->seats_elsewhere = {1};
    }
    if (how == Saved::turn) {
        host->turn = std::make_shared<app::TurnRecord>();
        host->turn->options = app::turn_switches(*host);
        host->turn->kept = true;
    }
    const fs::path file = saved(*host, "ALONE");
    // What the same game has when it is loaded for the others: the answer gives all of it back.
    const bool recorded =
        loaded_for_others(data, file, how == Saved::here || how == Saved::classic)->replay.recording();
    const auto session = program(data, std::nullopt);
    session->language = language;
    if (how == Saved::classic) {
        session->program_mode = save::SidecarMode::classic;
    }
    int menus = 0;
    session->main_menu = [&menus] {
        ++menus;
        return ui::Transition::restart(std::make_unique<Menu>());
    };
    app::Options options;
    options.data_dir = content::to_utf8(data);
    options.load = content::to_utf8(file);
    ui::ScreenStack screens;
    screens.set_fade_speed(0);
    auto first = app::open_galaxy_map(options, *session);
    INFO((first ? std::string{} : first.error()));
    REQUIRE(first.has_value());
    screens.push(std::move(*first));
    std::set<std::string> seen;
    const auto passes = [&](int ticks) {
        for (int n = 0; n < ticks && !screens.empty(); ++n) {
            seen.insert(std::string{screens.top()->name()});
            screens.tick();
        }
    };
    passes(200);
    if (how == Saved::here || how == Saved::classic) {
        CHECK_FALSE(seen.contains("choice-box"));
        return;
    }
    CHECK(seen == std::set<std::string>{"hand-over", "choice-box"});
    // The program has no game until then: no menu, key, replay or save finds one, and a start option is refused.
    CHECK_FALSE(session->save);
    CHECK_FALSE(session->in_game);
    CHECK_FALSE(session->turn);
    CHECK_FALSE(session->replay.recording());
    CHECK_FALSE(app::human_at_computer(*session).has_value());
    options.turns = 1;
    for (const bool headless : {false, true}) {
        options.headless = headless;
        CHECK(app::start_needs_player(options, *session).starts_with("--turns does not work with this save"));
    }
    const auto box = [&] { return dynamic_cast<const ui::ChoiceBoxScreen*>(screens.top()); };
    REQUIRE(box() != nullptr);
    CHECK(box()->words().text.find(host->save->players[1].leader) != std::string::npos);
    CHECK(box()->words().text.find(host->save->players[0].leader) == std::string::npos);
    // Neither Escape nor a click beside it is an answer.
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::escape;
    screens.handle(e);
    passes(60);
    REQUIRE(box() != nullptr);
    const bool alone = GENERATE(true, false);
    CAPTURE(alone);
    const auto place = box()->option_rect(alone ? 0 : 1);
    REQUIRE(place.has_value());
    clicks(screens, *place);
    CHECK(menus == (alone ? 0 : 1));
    CHECK(session->seats_elsewhere.empty());
    CHECK((session->save != nullptr) == alone);
    if (alone) {
        seen.clear();
        passes(3);
        CHECK_FALSE(seen.contains("choice-box"));  // asked once
        CHECK(app::saved_seat_lines(*session).empty());
        CHECK(seen.contains("turn-battles") == (how == Saved::turn));
        CHECK(session->in_game);
        CHECK(session->replay.recording() == recorded);
    } else {
        CHECK(screens.top()->name() == "main-menu");
    }
    // What was answered changes nothing in the file.
    CHECK(std::ranges::count(lines_in(file), "1 elsewhere") == 1);
}

// The question about the scripts of mods (#2801) is asked before the first screen of a loaded game. Here the game comes
// back only with the answer about the others, and no turn ends before that question is answered, too.
TEST_CASE("saved seats: whoever goes on alone is asked about the scripts of the game's mods, too (#2766, #2801)",
          "[app][net][save][mods][script]") {
    const fs::path data = data_with_question("openmoo2-saved-alone-scripts");
    const auto host = program(data, game_of(2));
    host->viewer = 0;
    host->seats_elsewhere = {1};
    host->mod_scripts = unknown_scripts();
    const fs::path file = saved(*host, "SCRIPTS");

    const auto session = program(data, std::nullopt);
    app::Options options;
    options.data_dir = content::to_utf8(data);
    options.load = content::to_utf8(file);
    ui::ScreenStack screens;
    screens.set_fade_speed(0);
    auto first = app::open_galaxy_map(options, *session);
    INFO((first ? std::string{} : first.error()));
    REQUIRE(first.has_value());
    screens.push(std::move(*first));
    const auto passes = [&screens](int ticks) {
        for (int n = 0; n < ticks && !screens.empty(); ++n) {
            screens.tick();
        }
    };
    passes(200);
    const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(screens.top());
    REQUIRE(box != nullptr);
    clicks(screens, *box->option_rect(0));
    passes(60);
    REQUIRE(session->save);
    REQUIRE(app::mod_question_waits(*session));
    CHECK(screens.top()->name() == "confirm-box");  // the question, not yet whoever is next
}

TEST_CASE("saved seats: a game that cannot be shown after the answer ends in the main menu (S204, #2766)",
          "[app][net][save]") {
    const auto session = program(data_with_boxes("openmoo2-saved-no-map"), game_of(2));
    session->seats_elsewhere = {1};
    int menus = 0, tries = 0;
    session->main_menu = [&menus] {
        ++menus;
        return ui::Transition::restart(std::make_unique<Menu>());
    };
    auto console = app::alone_console(*session, [&] {
        ++tries;
        CHECK(session->save);  // it has the game again
        session->data_notice = "a picture is missing";
        return ui::Transition::stay();  // cannot_open()
    });
    REQUIRE(console.has_value());
    ui::ScreenStack screens;
    screens.set_fade_speed(0);
    screens.push(std::move(*console));
    for (int n = 0; n < 200; ++n) {
        screens.tick();
    }
    const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(screens.top());
    REQUIRE(box != nullptr);
    clicks(screens, *box->option_rect(0));
    CHECK(tries == 1);
    CHECK(menus == 1);
    CHECK(screens.top()->name() == "main-menu");
    CHECK_FALSE(session->save);
    CHECK(session->data_notice == "a picture is missing");  // he reads why
}

// Row 8 of network-steps.md: the election somebody has accepted stands in no save. It needs no place there: the check
// at the end of the same turn ends the game, whoever has won, and the original forgets it at a load, too.
TEST_CASE("saved seats: an accepted election always ends the game in its own turn (#2766)", "[app][net][council]") {
    const auto rules = raw_tables()->council;
    const std::vector<int> people{0, 12, 40, 35, 9};
    for (const int mode : {0, 1}) {  // one person, several
        for (int winner = -1; winner < static_cast<int>(people.size()); ++winner) {
            CAPTURE(mode, winner);
            sim::CouncilState meeting = council_in(game_of(2), rules, people);
            meeting.mode = mode;
            meeting.suppress_end = 0;
            meeting.winner = winner;
            CHECK(sim::Council(meeting, rules).end_check() == (winner >= 0));
        }
    }
}

TEST_CASE("saved seats: unread news keep the letters of their names with data of another language (#2966)",
          "[app][net][save]") {
    NewsUnread g("openmoo2-saved-news-letters");
    app::Session& host = *g.t.host;
    auto unread = std::make_shared<app::SeatNews>(*host.far_news.at(1));
    REQUIRE_FALSE(unread->news.items.empty());
    unread->news.items[0].names.star = "M#ll";  // in the signs of German data
    unread->news.items[0].names.subject_race = "M#ll";
    unread->news.items[0].ranking = {"M#ll"};
    unread->reports = {std::string{app::kLostPlanetMark} + "0|3|M#ll_Somebody"};
    REQUIRE(app::is_lost_planet_box(unread->reports.front()));
    host.far_news[1] = unread;
    host.names_in = DataLanguage::german;
    const fs::path file = saved(host, "GERMAN");
    host.names_in.reset();
    REQUIRE(save::read_remake_save_file(file)->names_language == DataLanguage::german);
    // Opened with English data, and saved there before anybody has read them.
    auto english = started_anew(g.t.data, file);
    REQUIRE(app::names_language(*english) == DataLanguage::english);
    for (int k = 0; k < 2; ++k) {
        INFO("loaded again " << k << " times");
        REQUIRE(english->far_news.contains(1));
        const app::SeatNews& news = *english->far_news.at(1);
        REQUIRE_FALSE(news.news.items.empty());
        CHECK(news.news.items[0].names.star == "M\xFCll");
        CHECK(news.news.items[0].names.subject_race == "M\xFCll");
        CHECK(news.news.items[0].ranking == std::vector<std::string>{"M\xFCll"});
        CHECK(news.reports == std::vector<std::string>{std::string{app::kLostPlanetMark} + "0|3|M\xFCll_Somebody"});
        english = started_anew(g.t.data, saved(*english, "ENGLISH"));
    }
}
