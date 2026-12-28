// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which of several saves is the newer one when a clock was wrong (#1853, docs/design/kept-games.md "Which one is
// newer"): every combination of files and times, and the cases that were wrong once. Made-up games only.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using namespace openmoo2::test::saves;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

constexpr auto kRemake = save::SidecarMode::modern;

// A state of the running game on a way of its own, written so long ago; a time below zero lies in the future.
void put(Game& g, const std::string& name, int date, const std::string& way, std::chrono::minutes ago) {
    const auto journal = std::exchange(g.session.journal, {"35000 " + way, "35001 " + way});
    save::SaveFile game = *g.session.save;
    game.header.stardate_x10 = static_cast<std::uint16_t>(date);
    const fs::path file = g.root / name;
    fs::create_directories(g.root);
    if (name.ends_with(".GAM")) {
        REQUIRE(save::write_original_save_file(file, game).has_value());
    } else {
        REQUIRE(app::write_game_save(g.session, game, file).empty());
    }
    g.session.journal = journal;
    g.session.own_files->files.erase(file);
    fs::last_write_time(file, fs::file_time_type::clock::now() - ago);
}

// What Continue does when every question gets a NO: the files it names, the one it opens, and what the NOs cover.
struct Walk {
    std::vector<std::string> asked{};
    fs::path opened{};
    std::string answers{};
};
Walk say_no(const app::Session& session) {
    Walk out;
    out.opened = app::continue_slot(session, app::own_slots(session).slots[app::kAutoSaveSlot - 1]).slot.file;
    const auto no = [&](const fs::path& file) {
        out.asked.push_back(file.filename().string());
        out.answers = app::with_declined(out.answers, app::no_to(file, out.opened));
        REQUIRE(out.asked.size() < 20);  // else it asks for ever
    };
    for (auto next = app::newer_states(session, out.opened, out.answers).newest; next;
         next = app::newer_states(session, out.opened, out.answers).newest) {
        no(next->state.file);
    }
    if (!out.opened.empty()) {
        for (auto next = app::further_state(session, out.opened, out.answers); next;
             next = app::further_state(session, out.opened, out.answers)) {
            no(next->file);
        }
    }
    return out;
}

// Goes on with the save Continue has opened for one turn and leaves the program: slot 10 is written.
void play_on(Game& g, const Walk& walk) {
    REQUIRE(app::load_into_session(g.options, g.session, walk.opened).has_value());
    g.session.options.declined_states = app::with_declined(
        app::with_declined(g.session.options.declined_states, app::seen_by_loading(g.session, walk.opened)),
        walk.answers);
    const int date = g.session.save->header.stardate_x10;
    g.session.journal.push_back(std::to_string(date) + " on");
    auto game = std::make_shared<save::SaveFile>(*g.session.save);
    game->header.stardate_x10 = static_cast<std::uint16_t>(date + 1);
    g.session.save = game;
    REQUIRE(app::write_auto_save(g.session).empty());
}

std::map<std::string, fs::file_time_type> times_in(const fs::path& dir) {
    std::map<std::string, fs::file_time_type> out;
    for (const auto& e : fs::directory_iterator(dir)) {
        out[e.path().filename().string()] = fs::last_write_time(e.path());
    }
    return out;
}

using Names = std::vector<std::string>;

// Every `step`-th row of the table: each of the six saves is absent or has a right, an equal or a future time.
void walk_the_table(std::size_t step) {
    enum class Time { absent, right, equal, ahead };
    struct Save {
        std::string name;
        int date;
        std::chrono::minutes ago;
        std::string content{};
    };
    std::array<Save, 6> saves{{{"SAVE10.GAM", 35030, 50min},
                               {"SAVE10.omsave", 35060, 40min},
                               {"CLOSED.omsave", 35050, 30min},
                               {"RESCUED.omsave", 35040, 20min},
                               {"KEPT1.omsave", 35020, 60min},
                               {"SAVE3.omsave", 35010, 10min}}};
    Game g = running_game("openmoo2-clock-table", kRemake);
    const fs::path ready = g.root.parent_path() / "ready";
    fs::remove_all(ready);
    for (Save& save : saves) {
        put(g, save.name, save.date, std::string(1, static_cast<char>('a' + save.date / 10 % 10)), 0min);
        save.content = bytes_of(g.root / save.name);
    }
    fs::rename(g.root, ready);
    const auto now = fs::file_time_type::clock::now();
    std::size_t rows = 1;
    for (std::size_t k = 0; k < saves.size(); ++k) {
        rows *= 4;
    }
    for (std::size_t row = 1; row < rows; row += step) {
        std::array<Time, 6> kind{};
        std::map<std::string, std::size_t> there;
        std::string words;
        fs::remove_all(g.root);
        fs::create_directories(g.root);
        std::size_t rest = row;
        const auto time_of = [&](std::size_t k) {
            return kind[k] == Time::equal ? now - 45min
                                          : (kind[k] == Time::ahead ? now + 24h - saves[k].ago : now - saves[k].ago);
        };
        for (std::size_t k = 0; k < saves.size(); ++k, rest /= 4) {
            kind[k] = static_cast<Time>(rest % 4);
            if (kind[k] == Time::absent) {
                continue;
            }
            words += saves[k].name +
                     (kind[k] == Time::ahead ? " ahead, " : (kind[k] == Time::equal ? " equal, " : " right, "));
            there[saves[k].name] = k;
            fs::copy_file(ready / saves[k].name, g.root / saves[k].name);
            fs::last_write_time(g.root / saves[k].name, time_of(k));
        }
        INFO(words);
        // The rule once more, in the words of the test.
        const auto surely_older = [&](std::size_t a, std::size_t b) {
            return (kind[a] == Time::ahead) == (kind[b] == Time::ahead) &&
                   (time_of(a) < time_of(b) || (time_of(a) == time_of(b) && saves[a].date < saves[b].date));
        };
        g.session.options.declined_states.clear();
        const auto before = times_in(g.root);
        const Walk walk = say_no(g.session);
        REQUIRE(times_in(g.root) == before);
        Names once = walk.asked;
        std::ranges::sort(once);
        REQUIRE(std::ranges::adjacent_find(once) == once.end());
        const bool has_own =
            there.contains("SAVE10.GAM") || there.contains("SAVE10.omsave") || there.contains("CLOSED.omsave");
        REQUIRE(walk.opened.empty() == !has_own);
        if (!has_own) {
            // Only what the program saves by itself is offered; the box has no other game for a NO.
            REQUIRE(walk.asked.empty() == !there.contains("RESCUED.omsave"));
            continue;
        }
        const std::size_t opened = there.at(walk.opened.filename().string());
        for (const auto& [name, k] : there) {
            INFO(name);
            const bool named = std::ranges::any_of(walk.asked, [&, k = k](const std::string& a) {
                return k == there.at(a) || surely_older(k, there.at(a));
            });
            REQUIRE((k == opened || surely_older(k, opened) || named));
        }
        // The same questions again as long as he has not played on; then none.
        REQUIRE(say_no(g.session).asked == walk.asked);
        play_on(g, walk);
        const auto after = times_in(g.root);
        for (const auto& [name, time] : before) {
            INFO(name);
            REQUIRE(after.contains(name));
            REQUIRE((name == "SAVE10.omsave" || after.at(name) == time));
        }
        // What stood in slot 10 and is not what he has played on is kept, with its time.
        if (there.contains("SAVE10.omsave") && walk.opened.filename() != "SAVE10.omsave") {
            const std::size_t ten = there.at("SAVE10.omsave");
            REQUIRE(std::ranges::any_of(after, [&](const auto& file) {
                return file.first.starts_with("KEPT") && file.second == before.at("SAVE10.omsave") &&
                       bytes_of(g.root / file.first) == saves[ten].content;
            }));
        }
        const Walk again = say_no(g.session);
        REQUIRE(again.opened.filename() == "SAVE10.omsave");
        REQUIRE(again.asked == Names{});
    }
}

}  // namespace

TEST_CASE("wrong clock: Continue names everything that may be newer, once, and nothing is lost or gets another time",
          "[app][saves][kept][wrong-clock]") {
    walk_the_table(41);  // no divisor of a row's columns, so each save comes with each time
}

// All 4,095 rows, about a quarter of an hour: after a change of the rule.
TEST_CASE("wrong clock: the same with every row of the table", "[.][wrong-clock-all]") {
    walk_the_table(1);
}

TEST_CASE("wrong clock, case A: a SAVE10.GAM from the future hides neither the closed game nor what is played next",
          "[app][saves][kept][wrong-clock]") {
    Game g = running_game("openmoo2-clock-a", kRemake);
    put(g, "CLOSED.omsave", 35010, "a", 60min);
    put(g, "SAVE10.GAM", 35050, "b", -24h);
    const Walk walk = say_no(g.session);
    Names named = walk.asked;
    named.push_back(walk.opened.filename().string());
    std::ranges::sort(named);
    CHECK(named == Names{"CLOSED.omsave", "SAVE10.GAM"});
    play_on(g, walk);
    const Walk again = say_no(g.session);
    CHECK(again.opened.filename() == "SAVE10.omsave");
    CHECK(again.asked == Names{});
}

TEST_CASE("wrong clock, case B: two ways saved in the future, and a NO that holds", "[app][saves][kept][wrong-clock]") {
    Game g = running_game("openmoo2-clock-b", kRemake);
    put(g, "SAVE10.omsave", 35020, "c", 60min);
    put(g, "SAVE3.omsave", 35050, "a", -20h);
    put(g, "SAVE4.omsave", 35040, "b", -24h);
    SECTION("both from the future") {
        CHECK(say_no(g.session).asked == Names{"SAVE4.omsave"});  // the NO to the later one covers the other one
    }
    SECTION("and one with a right time") {
        put(g, "RESCUED.omsave", 35030, "d", 30min);
        CHECK(say_no(g.session).asked == Names{"RESCUED.omsave", "SAVE4.omsave"});
    }
    for (int turn = 0; turn < 3; ++turn) {
        play_on(g, say_no(g.session));
        CHECK(say_no(g.session).asked == Names{});
    }
    // What is written from now on is a new question.
    put(g, "AUTOSAVE.omsave", 35045, "e", 0min);
    CHECK(say_no(g.session).asked == Names{"AUTOSAVE.omsave"});
}

TEST_CASE("wrong clock: a NO still knows its save when the wrong time has come, and hides nothing written meanwhile",
          "[app][saves][kept][wrong-clock]") {
    Game g = running_game("openmoo2-clock-come", kRemake);
    put(g, "SAVE10.omsave", 35020, "c", 60min);
    put(g, "SAVE3.omsave", 35050, "a", 10min);  // two hours ago this was the future
    put(g, "SAVE4.omsave", 35040, "b", 20min);
    g.session.options.declined_states = say_no(g.session).answers;
    CHECK(say_no(g.session).asked == Names{});
    put(g, "RESCUED.omsave", 35030, "d", 15min);  // between the two
    CHECK(say_no(g.session).asked == Names{"RESCUED.omsave"});
}

TEST_CASE("wrong clock, case C: the list shows the file's own date in both modes",
          "[app][saves][wrong-clock][classic]") {
    for (const auto mode : {save::SidecarMode::classic, kRemake}) {
        INFO("classic: " << (mode == save::SidecarMode::classic));
        Game g = running_game("openmoo2-clock-c", mode);
        put(g, "SAVE1.GAM", 35010, "a", -24h * 400);
        const auto shown = app::own_slots(g.session).slots[0].time;
        const auto own = app::read_save_slot(g.root / "SAVE1.GAM", 1).time;
        REQUIRE(shown);
        REQUIRE(own);
        const auto today = std::chrono::year_month_day{
            std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now() + 24h * 400)};
        CHECK(std::abs(shown->year * 12 + shown->month - static_cast<int>(today.year()) * 12 -
                       static_cast<int>(static_cast<unsigned>(today.month()))) <= 1);  // time zones
        CHECK(app::list_saves(g.session).front().slots[0].time->year == shown->year);
        CHECK(own->year == shown->year);
    }
}

TEST_CASE("wrong clock, case D: of several states from the future the one written last is offered and stays",
          "[app][saves][kept][wrong-clock]") {
    Game g = running_game("openmoo2-clock-d", kRemake);
    // Written in the order of their numbers, the furthest one first.
    for (int k = 1; k <= 5; ++k) {
        put(g, "KEPT" + std::to_string(k) + ".omsave", 35090 - 10 * k, std::string(1, static_cast<char>('a' + k)),
            -24h + 10min * (5 - k));
    }
    put(g, "SAVE10.omsave", 35010, "x", -25h);
    const auto further = app::further_state(g.session, g.root / "SAVE10.omsave");
    REQUIRE(further);
    CHECK(further->file.filename() == "KEPT5.omsave");
    CHECK(say_no(g.session).asked == Names{"KEPT5.omsave"});
    // A sixth way, with a right time and worth less than the others beside the last one of the wrong clock: both of
    // them may be the one written last, so one of the older four goes.
    put(g, "SAVE10.omsave", 35009, "y", 5min);
    const std::string last = bytes_of(g.root / "KEPT5.omsave"), right = bytes_of(g.root / "SAVE10.omsave");
    auto game = std::make_shared<save::SaveFile>(*g.session.save);
    g.session.save = game;
    g.session.journal = {"35000 z", "35001 z"};
    g.session.own_files = std::make_shared<app::OwnFiles>();
    REQUIRE(app::write_auto_save(g.session).empty());
    std::size_t found = 0, kept = 0;
    for (const fs::path& file : app::kept_files(g.root)) {
        found += bytes_of(file) == last || bytes_of(file) == right ? std::size_t{1} : std::size_t{0};
        kept += app::is_kept_game(file) ? std::size_t{1} : std::size_t{0};
    }
    CHECK(found == 2);
    CHECK(kept == app::kStatesOfGame);
}

TEST_CASE("wrong clock: a clock that is far behind makes no save of today an older one", "[app][saves][wrong-clock]") {
    Game g = running_game("openmoo2-clock-behind", kRemake);
    put(g, "CLOSED.omsave", 35010, "a", 60min);
    put(g, "SAVE10.omsave", 35050, "b", std::chrono::hours{24 * 365 * 20});  // an empty battery
    const Walk walk = say_no(g.session);
    CHECK(walk.opened.filename() == "SAVE10.omsave");
    CHECK(walk.asked == Names{"CLOSED.omsave"});
    // While the clock is still behind, everything but the newest save seems to be from the future.
    const auto then = fs::last_write_time(g.root / "SAVE10.omsave") + 1min;
    CHECK(app::written_at(g.root / "CLOSED.omsave", then).clock == app::WrittenAt::Clock::ahead);
    // An old save of the original is simply old.
    put(g, "SAVE2.GAM", 35010, "a", std::chrono::hours{24 * 365 * 20});
    CHECK(app::written_at(g.root / "SAVE2.GAM").clock == app::WrittenAt::Clock::right);
}

TEST_CASE("wrong clock: a slot with both formats shows the one of the mode when nobody knows which is newer",
          "[app][saves][wrong-clock][classic]") {
    for (const auto mode : {save::SidecarMode::classic, kRemake}) {
        const bool classic = mode == save::SidecarMode::classic;
        INFO("classic: " << classic);
        Game g = running_game("openmoo2-clock-slot", mode);
        const auto shown = [&] { return app::own_slots(g.session).slots[2].file.filename().string(); };
        put(g, "SAVE3.GAM", 35010, "a", classic ? 10min : -24h);
        put(g, "SAVE3.omsave", 35020, "b", classic ? -24h : 10min);
        CHECK(shown() == (classic ? "SAVE3.GAM" : "SAVE3.omsave"));
        put(g, "SAVE3.GAM", 35010, "a", 5min);
        put(g, "SAVE3.omsave", 35020, "b", 10min);
        CHECK(shown() == "SAVE3.GAM");
    }
}
