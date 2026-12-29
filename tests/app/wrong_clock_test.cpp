// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which of several saves is the newer one when a clock was wrong (#1853, docs/design/kept-games.md "Which one is
// newer"): every combination of files and times, and the cases that were wrong once. Made-up games only.
#include <algorithm>
#include <array>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../held_file.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using namespace openmoo2::test::saves;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

constexpr auto kRemake = save::SidecarMode::modern;

// A state on a way of its own, written so long ago; a time below zero lies in the future. `other`: of another game.
void put(Game& g, const std::string& name, int date, const std::string& way, std::chrono::minutes ago,
         bool other = false) {
    const auto journal = std::exchange(g.session.journal, {"35000 " + way, "35001 " + way});
    save::SaveFile game = *g.session.save;
    game.header.stardate_x10 = static_cast<std::uint16_t>(date);
    game.stars[0].x = static_cast<std::uint16_t>(game.stars[0].x + (other ? 1 : 0));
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

// One Continue: what it names, and what is opened (empty = nothing). `answers`: Y and N in turn, begun anew at its end.
struct Walk {
    std::vector<std::string> asked{};
    std::vector<std::string> chosen{};  // what a question compared with, what got a YES, and what is opened
    std::string damaged{};              // the damaged files among them
    fs::path opened{};
    std::string answers{};
};
Walk walk_through(const app::Session& session, const std::string& answers) {
    using Ask = app::ContinueStep::Ask;
    Walk out;
    app::ContinueStep step = app::first_step(session);
    const auto note = [&out](const app::SaveSlot& slot) {
        const std::string name = slot.file.filename().string();
        if (slot.state == app::SlotState::ready && std::ranges::find(out.chosen, name) == out.chosen.end()) {
            out.chosen.push_back(name);
        }
    };
    for (std::size_t n = 0; step.ask != Ask::nothing; ++n) {
        REQUIRE(n < 20);  // else it asks for ever
        // Without a YES the question about a damaged save ends Continue.
        const bool yes =
            step.ask == Ask::damaged ? answers.find('Y') != std::string::npos : answers.at(n % answers.size()) == 'Y';
        const fs::path named = step.ask == Ask::newer     ? step.newer->state.file
                               : step.ask == Ask::further ? step.further->file
                                                          : step.opens.file;
        if (step.ask == Ask::damaged || step.ask == Ask::held) {
            out.damaged += step.other.file.filename().string() + " ";
        }
        if (step.ask == Ask::held || (step.ask == Ask::damaged && !yes)) {
            return out;
        }
        if (step.ask != Ask::damaged) {
            note(step.opens);  // the question names both; that about a damaged save only the one it offers (#2076)
        }
        const std::string name = named.filename().string();
        const bool his = std::ranges::find(out.chosen, name) != out.chosen.end();  // named beside the damaged one
        if (step.ask != Ask::damaged || !his) {
            out.asked.push_back(name);
        }
        if (yes) {
            out.chosen.push_back(name);
        }
        step = app::next_step(session, step, yes);
    }
    note(step.opens);
    out.opened = step.opens.state == app::SlotState::ready ? step.opens.file : fs::path{};
    out.answers = step.answers;
    return out;
}
Walk say_no(const app::Session& session) {
    return walk_through(session, "N");
}

// Goes on with the save Continue has opened for one turn and leaves the program: slot 10 is written.
void play_on(Game& g, const Walk& walk) {
    REQUIRE(app::load_into_session(g.options, g.session, walk.opened).has_value());
    g.session.options.declined_states =
        app::with_declined(g.session.options.declined_states,
                           app::add_answers(app::seen_by_loading(g.session, walk.opened), walk.answers));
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

constexpr std::size_t kTableRows = 5 * 5 * 5 * 5 * 5 * 5;
constexpr std::size_t kWays = 12;
const std::array<std::string, 4> kAnswers{"N", "Y", "YN", "NY"};

// Rows of the table: each of six saves is absent or has a right, an equal or a future time or one of an empty battery;
// `two_games`: RESCUED and SAVE3 are of another game. In the last four ways one of the first four saves is damaged. For
// every way to answer: each state that may be newer than the one opened was named, each at most once, and nothing is
// dropped. `part` of `parts`: only every `parts`th of these rows, so that several test cases share them.
void walk_the_table(std::size_t first, std::size_t step, std::size_t ways, std::size_t end = kTableRows,
                    std::size_t part = 0, std::size_t parts = 1) {
    enum class Time { absent, right, equal, ahead, behind };
    struct Save {
        std::string name;
        int date;
        std::chrono::minutes ago;
        bool automatic;
        bool other;
        std::string content{};
    };
    std::array<Save, 6> saves{{{"SAVE10.GAM", 35030, 50min, true, false},
                               {"SAVE10.omsave", 35060, 40min, true, false},
                               {"CLOSED.omsave", 35050, 30min, true, false},
                               {"RESCUED.omsave", 35040, 20min, true, true},
                               {"KEPT1.omsave", 35020, 60min, false, false},
                               {"SAVE3.omsave", 35010, 10min, false, true}}};
    Game g = running_game("openmoo2-clock-table-" + std::to_string(first) + "-" + std::to_string(part), kRemake);
    const std::array<fs::path, 2> ready{g.root.parent_path() / "ready-one", g.root.parent_path() / "ready-two"};
    for (const bool two_games : {false, true}) {
        fs::remove_all(ready.at(two_games ? 1 : 0));
        for (const Save& save : saves) {
            put(g, save.name, save.date, std::string(1, static_cast<char>('a' + save.date / 10 % 10)), 0min,
                two_games && save.other);
        }
        fs::rename(g.root, ready.at(two_games ? 1 : 0));
    }
    const auto now = fs::file_time_type::clock::now();
    for (std::size_t turn = 0, row = first; row < end; row += step, ++turn) {
        if (turn % parts != part) {
            continue;  // `turn` counts on: a row has the same way in whatever part it is walked
        }
        for (std::size_t way = 0; way < ways; ++way) {
            const std::size_t chosen_way = ways == kWays ? way : turn % kWays;
            const std::optional<std::size_t> bad = chosen_way < 8 ? std::nullopt : std::optional{chosen_way - 8};
            const std::size_t mix =
                ways == kWays ? row : turn / kWays;  // a sample has all of them for each damaged one
            const std::string& answers = kAnswers.at(!bad ? chosen_way % 4 : mix % 2 == 0 ? 1 : 3);
            const bool two_games = !bad ? chosen_way >= 4 : mix % 3 == 0;
            const fs::path& from = ready.at(two_games ? 1 : 0);
            std::array<Time, 6> kind{};
            std::map<std::string, std::size_t> there;
            std::string words =
                "row " + std::to_string(row) + ", answers " + answers + (two_games ? ", two games: " : ": ");
            fs::remove_all(g.root);
            fs::create_directories(g.root);
            const auto time_of = [&](std::size_t k) {
                switch (kind.at(k)) {
                    case Time::equal:
                        return now - 45min;
                    case Time::ahead:
                        return now + 24h - saves.at(k).ago;
                    case Time::behind:
                        return now - 24h * 7300 - saves.at(k).ago;
                    default:
                        return now - saves.at(k).ago;
                }
            };
            std::size_t rest = row;
            for (std::size_t k = 0; k < saves.size(); ++k, rest /= 5) {
                kind.at(k) = static_cast<Time>(rest % 5);
                if (kind.at(k) == Time::absent) {
                    continue;
                }
                constexpr std::array<const char*, 5> kNames{"", " right, ", " equal, ", " ahead, ", " behind, "};
                words += saves.at(k).name + kNames.at(rest % 5);
                there[saves.at(k).name] = k;
                fs::copy_file(from / saves.at(k).name, g.root / saves.at(k).name);
                if (k == bad) {
                    words += "which is damaged, ";
                    std::ofstream(g.root / saves.at(k).name, std::ios::binary) << "half a save";
                }
                fs::last_write_time(g.root / saves.at(k).name, time_of(k));
            }
            INFO(words);
            // The rule once more, in the words of the test. A .GAM without a companion file may be truly old.
            const auto clock = [&](std::size_t k) {
                return kind.at(k) == Time::ahead ? 1 : (kind.at(k) == Time::behind && k != 0 ? 2 : 0);
            };
            const auto game = [&](std::size_t k) { return two_games && saves.at(k).other; };
            const auto surely_older = [&](std::size_t a, std::size_t b) {
                return clock(a) == clock(b) && clock(a) != 2 &&
                       (time_of(a) < time_of(b) ||
                        (time_of(a) == time_of(b) && game(a) == game(b) && saves.at(a).date < saves.at(b).date));
            };
            g.session.options.declined_states.clear();
            const auto before = times_in(g.root);
            const Walk walk = walk_through(g.session, answers);
            REQUIRE(times_in(g.root) == before);
            REQUIRE((walk.damaged.empty() || (bad && walk.damaged == saves.at(*bad).name + " ")));
            Names once = walk.asked;
            std::ranges::sort(once);
            REQUIRE(std::ranges::adjacent_find(once) == once.end());
            const auto chosen = [&](const std::string& name) {
                return std::ranges::find(walk.chosen, name) != walk.chosen.end();
            };
            // Named itself, or surely older than one that was: than a NO of its game, or than what he was to open.
            const auto settled = [&](std::size_t k) {
                const auto by = [&](const std::string& name) {
                    const std::size_t n = there.at(name);
                    // Whose game a damaged one is nobody knows.
                    return k == n || (surely_older(k, n) && ((game(k) == game(n) && k != bad) || chosen(name)));
                };
                return (k == bad && !walk.damaged.empty()) || std::ranges::any_of(walk.asked, by) ||
                       std::ranges::any_of(walk.chosen, by);
            };
            const std::optional<std::size_t> opened =
                walk.opened.empty() ? std::nullopt : std::optional{there.at(walk.opened.filename().string())};
            for (const auto& [name, k] : there) {
                INFO(name);
                // Where a damaged one is all that is left, nothing can be opened and Continue ends.
                const bool concerns =
                    k == bad ? opened.has_value() : saves.at(k).automatic || (opened && game(k) == game(*opened));
                REQUIRE((!concerns || (opened && surely_older(k, *opened)) || settled(k)));
            }
            if (!opened) {  // no slot of its own, and a NO to everything
                REQUIRE(walk.chosen.empty());
                continue;
            }
            play_on(g, walk);
            const auto after = times_in(g.root);
            for (const auto& [name, time] : before) {
                INFO(name);
                REQUIRE(after.contains(name));
                REQUIRE((name == "SAVE10.omsave" || after.at(name) == time));
            }
            // What stood in slot 10 and is not what he has played on is kept, with its time.
            if (there.contains("SAVE10.omsave") && walk.opened.filename() != "SAVE10.omsave") {
                const std::string ten = bad == 1 ? "half a save" : bytes_of(from / "SAVE10.omsave");
                REQUIRE(std::ranges::any_of(after, [&](const auto& file) {
                    return file.first.starts_with(bad == 1 ? "SAVE10.omsave.backup" : "KEPT") &&
                           file.second == before.at("SAVE10.omsave") && bytes_of(g.root / file.first) == ten;
                }));
            }
            // Nothing is named a second time. What was surely older is asked about only when it is further.
            const Walk again = say_no(g.session);
            REQUIRE(again.damaged.empty());
            REQUIRE(again.opened.filename() == "SAVE10.omsave");
            for (const std::string& file : again.asked) {
                INFO("again: " << file);
                // The kept copy of what stood in slot 10 is that same state.
                const bool copy = !there.contains(file) && after.at(file) == before.at("SAVE10.omsave");
                const std::string name = copy ? "SAVE10.omsave" : file;
                REQUIRE(there.contains(name));
                const std::size_t k = there.at(name);
                REQUIRE(std::ranges::find(walk.asked, name) == walk.asked.end());
                REQUIRE_FALSE(chosen(name));
                REQUIRE(game(k) == game(*opened));
                REQUIRE(saves.at(k).date > saves.at(*opened).date);
                REQUIRE(answers != "N");
            }
        }
    }
}

}  // namespace

// One sample of the table in ten cases (#2337): together they walk the rows that one case walked.
TEMPLATE_TEST_CASE_SIG(
    "wrong clock: whatever may be newer is named once, with every way to answer, and nothing is dropped",
    "[app][saves][kept][wrong-clock]", ((int Part), Part), 0, 1, 2, 3, 4, 5, 6, 7, 8, 9) {
    // 67 is no divisor of a row's columns, so each save comes with each time.
    walk_the_table(1, 67, 1, kTableRows, Part, 10);
}

// All 15,624 rows with twelve ways, about three hours on eight cores: after a change of the rule. In blocks of
// 125 rows, so that several processes share them and a stopped run goes on (`-c "block 3"`).
TEST_CASE("wrong clock: the same with every row of the table and every way", "[.][wrong-clock-all]") {
    constexpr std::size_t kBlock = 125;
    for (std::size_t block = 0; block < kTableRows / kBlock; ++block) {
        DYNAMIC_SECTION("block " << block) {
            walk_the_table(std::max<std::size_t>(block * kBlock, 1), 1, kWays, (block + 1) * kBlock);
        }
    }
}

TEST_CASE("wrong clock: after a YES the save played last is still named", "[app][saves][kept][wrong-clock]") {
    for (const bool other : {false, true}) {
        for (const bool slot : {true, false}) {
            INFO("another game: " << other << ", with a slot 10: " << slot);
            Game g = running_game("openmoo2-clock-yes", kRemake);
            if (slot) {
                put(g, "SAVE10.omsave", 35048, "a", -24h);
            }
            put(g, slot ? "QUICKSAVE.omsave" : "AUTOSAVE.omsave", 35049, "b", -25h);
            put(g, "RESCUED.omsave", 35050, "c", 10min, other);
            const Walk walk = walk_through(g.session, "Y");
            CHECK(std::ranges::find(walk.asked, "RESCUED.omsave") != walk.asked.end());
            CHECK(walk.asked.size() == 2);
            play_on(g, walk);
            for (const std::string& name : say_no(g.session).asked) {
                CHECK(std::ranges::find(walk.asked, name) == walk.asked.end());
            }
        }
    }
}

TEST_CASE("wrong clock: the words say \"may be\" where nobody knows", "[app][saves][wrong-clock]") {
    Game g = running_game("openmoo2-clock-words", kRemake);
    const auto question = [&](Language language) {
        g.session.language = language;
        const app::ContinueStep step = app::first_step(g.session);
        REQUIRE(step.newer);
        return app::newer_state_question(g.session, *step.newer, step.opens.file);
    };
    const auto has = [](const std::string& text, const std::string& part) {
        return text.find(part) != std::string::npos;
    };
    put(g, "SAVE10.omsave", 35048, "a", -24h);
    put(g, "SAVE3.omsave", 35040, "b", std::chrono::hours{24 * 40});
    std::string text = question(Language::english);
    INFO(text);
    CHECK(text.starts_with("SAVE3.omsave may be a newer save of this game: stardate 3504.0, played on "));
    CHECK(
        text.ends_with("In SAVE10.omsave: stardate 3504.8, saved while the clock was wrong. Go on with SAVE3.omsave?"));
    CHECK(question(Language::german).starts_with("SAVE3.omsave ist vielleicht ein neuerer Spielstand dieser Partie: "));
    fs::remove(g.root / "SAVE3.omsave");
    put(g, "CLOSED.omsave", 35040, "b", 60min, true);
    text = question(Language::english);
    CHECK(text.starts_with("You may have played this game last: "));
    CHECK(has(text, " NO loads another game: "));
    CHECK(question(Language::german).starts_with("Vielleicht hast du zuletzt diese Partie gespielt: "));
    fs::remove(g.root / "CLOSED.omsave");
    put(g, "RESCUED.omsave", 35040, "b", 60min);
    CHECK(has(question(Language::english), " NO loads the other save: "));
    CHECK(has(question(Language::german), " NEIN lädt den anderen Spielstand: "));
    fs::remove(g.root / "RESCUED.omsave");
    put(g, "CLOSED.omsave", 35060, "b", 60min);  // further
    text = question(Language::english);
    CHECK(has(text, "The other save: stardate 3504.8, saved while the clock was wrong. Go on with the further one?"));
    CHECK(has(question(Language::german), "Der andere Spielstand: "));
    // Nothing but the program's own saves: which one is the last?
    fs::remove(g.root / "CLOSED.omsave");
    fs::remove(g.root / "SAVE10.omsave");
    put(g, "RESCUED.omsave", 35040, "b", 60min);
    CHECK(has(question(Language::english), "An error ended OpenMOO2."));
    fs::rename(g.root / "RESCUED.omsave", g.root / "AUTOSAVE.omsave");
    CHECK(question(Language::english).starts_with("The last save is AUTOSAVE.omsave: "));
    put(g, "AUTOSAVE2.omsave", 35020, "c", -24h);
    CHECK(question(Language::english).starts_with("The last save may be AUTOSAVE"));
    CHECK(question(Language::german).starts_with("Der letzte Spielstand ist vielleicht AUTOSAVE"));
}

TEST_CASE("wrong clock: a damaged save that may be newer is named", "[app][saves][wrong-clock]") {
    Game g = running_game("openmoo2-clock-damaged", kRemake);
    const auto damage = [&](const std::string& name, std::chrono::minutes ago) {
        std::ofstream(g.root / name, std::ios::binary) << "half a save";
        fs::last_write_time(g.root / name, fs::file_time_type::clock::now() - ago);
    };
    put(g, "RESCUED.omsave", 35040, "a", -24h);
    damage("SAVE10.omsave", 10min);
    app::ContinueStep step = app::first_step(g.session);
    REQUIRE(step.ask == app::ContinueStep::Ask::damaged);
    CHECK(step.other.file.filename() == "SAVE10.omsave");
    CHECK(step.opens.file.filename() == "RESCUED.omsave");
    g.session.language = Language::english;
    CHECK(app::older_game_question(g.session, {.slot = step.opens, .instead_of = step.other})
              .find("There is another save: RESCUED.omsave") != std::string::npos);
    step = app::next_step(g.session, step, true);
    CHECK(step.ask == app::ContinueStep::Ask::nothing);
    CHECK(step.opens.file.filename() == "RESCUED.omsave");
    // Also one that comes behind the one he says YES to; and only once.
    put(g, "SAVE10.omsave", 35030, "b", 60min);
    put(g, "RESCUED.omsave", 35040, "a", 30min);
    damage("AUTOSAVE.omsave", -24h);
    const Walk walk = walk_through(g.session, "Y");
    CHECK(walk.damaged == "AUTOSAVE.omsave ");
    CHECK(walk.opened.filename() == "RESCUED.omsave");
    play_on(g, walk);
    CHECK(say_no(g.session).damaged.empty());
}

TEST_CASE("wrong clock: beside a damaged save slot 10 is named, too (#2076)", "[app][saves][wrong-clock]") {
    Game g = running_game("openmoo2-clock-damaged-ten", kRemake);
    put(g, "SAVE10.omsave", 35030, "b", -24h);
    put(g, "RESCUED.omsave", 35040, "a", 30min);
    std::ofstream(g.root / "AUTOSAVE.omsave", std::ios::binary) << "half a save";
    fs::last_write_time(g.root / "AUTOSAVE.omsave", fs::file_time_type::clock::now() - 10min);
    const app::ContinueStep damaged = app::first_step(g.session);
    REQUIRE(damaged.ask == app::ContinueStep::Ask::damaged);
    CHECK(damaged.opens.file.filename() == "RESCUED.omsave");
    const app::ContinueStep next = app::next_step(g.session, damaged, true);
    REQUIRE(next.ask == app::ContinueStep::Ask::newer);
    CHECK(next.newer->state.file.filename() == "SAVE10.omsave");
    for (const bool yes : {true, false}) {
        const app::ContinueStep last = app::next_step(g.session, next, yes);
        CHECK(last.ask == app::ContinueStep::Ask::nothing);
        CHECK(last.opens.file.filename() == (yes ? "SAVE10.omsave" : "RESCUED.omsave"));
    }
}

TEST_CASE("wrong clock: a save he has said YES to is not named again after a damaged one (#2076)",
          "[app][saves][wrong-clock]") {
    Game g = running_game("openmoo2-clock-damaged-yes", kRemake);
    put(g, "SAVE10.GAM", 35030, "a", -24h);
    put(g, "SAVE10.omsave", 35060, "b", 24h * 7300);
    put(g, "CLOSED.omsave", 35050, "c", 45min);
    std::ofstream(g.root / "RESCUED.omsave", std::ios::binary) << "half a save";
    fs::last_write_time(g.root / "RESCUED.omsave", fs::file_time_type::clock::now() - 20min);
    const Walk walk = walk_through(g.session, "Y");
    CHECK(walk.asked == Names{"SAVE10.GAM", "CLOSED.omsave"});
    CHECK(walk.damaged == "RESCUED.omsave ");
    CHECK(walk.opened.filename() == "CLOSED.omsave");
}

TEST_CASE(
    "wrong clock: a further slot 10 the question about a damaged save did not name is asked about next time (#2076)",
    "[app][saves][wrong-clock]") {
    Game g = running_game("openmoo2-clock-damaged-further", kRemake);
    put(g, "SAVE10.omsave", 35060, "a", 60min);
    put(g, "RESCUED.omsave", 35050, "b", 30min);
    std::ofstream(g.root / "AUTOSAVE.omsave", std::ios::binary) << "half a save";
    fs::last_write_time(g.root / "AUTOSAVE.omsave", fs::file_time_type::clock::now() - 10min);
    const Walk walk = walk_through(g.session, "Y");
    CHECK(walk.damaged == "AUTOSAVE.omsave ");
    CHECK(walk.asked == Names{"RESCUED.omsave"});
    CHECK(walk.opened.filename() == "RESCUED.omsave");
    play_on(g, walk);
    const Walk again = say_no(g.session);
    REQUIRE(again.asked.size() == 1);  // the kept copy of slot 10
    CHECK(app::read_save_slot(g.root / again.asked.front(), 1).stardate_x10 == 35060);
}

TEST_CASE("wrong clock: a save that is held just now is told before any question, never after a YES (#2076)",
          "[app][saves][wrong-clock]") {
    using Ask = app::ContinueStep::Ask;
    Game g = running_game("openmoo2-clock-held", kRemake);
    const auto damage = [&](const std::string& name, std::chrono::minutes ago) {
        std::ofstream(g.root / name, std::ios::binary) << "half a save";
        fs::last_write_time(g.root / name, fs::file_time_type::clock::now() - ago);
    };
    std::string held = "SAVE10.omsave", first,
                opened;  // `first`: what is told at once; `opened`: with YES to everything
    SECTION("slot 10 of a wrong clock, beside a damaged save") {
        put(g, "SAVE10.omsave", 35030, "b", -24h);
        put(g, "RESCUED.omsave", 35040, "a", 30min);
        damage("AUTOSAVE.omsave", 10min);
        first = held;
    }
    SECTION("slot 10 of a wrong clock, nothing damaged") {
        put(g, "SAVE10.omsave", 35030, "b", -24h);
        put(g, "RESCUED.omsave", 35040, "a", 30min);
        first = held;
    }
    SECTION("slot 10, and nothing else that can be loaded") {
        put(g, "SAVE10.omsave", 35030, "b", 60min);
        damage("AUTOSAVE.omsave", 10min);
        first = held;
    }
    SECTION("slot 10 is surely older") {
        put(g, "SAVE10.omsave", 35030, "b", 60min);
        put(g, "RESCUED.omsave", 35040, "a", 30min);
        damage("AUTOSAVE.omsave", 10min);
        opened = "RESCUED.omsave";
    }
    SECTION("another one that may be newer than what is offered") {
        put(g, "SAVE10.omsave", 35030, "b", 60min);
        put(g, "RESCUED.omsave", 35040, "a", 30min);
        put(g, "AUTOSAVE.omsave", 35035, "c", -24h);
        first = held = "AUTOSAVE.omsave";
    }
    SECTION("another one, surely older than slot 10") {
        put(g, "SAVE10.omsave", 35030, "b", 30min);
        put(g, "AUTOSAVE.omsave", 35020, "c", 60min);
        put(g, "SAVE3.omsave", 35040, "a", -24h);
        held = "AUTOSAVE.omsave";
        opened = "SAVE3.omsave";
    }
    SECTION("another one, surely older than a slot 10 that is named after the damaged save") {
        put(g, "SAVE10.omsave", 35030, "b", -24h);
        put(g, "AUTOSAVE2.omsave", 35020, "c", -23h);
        put(g, "RESCUED.omsave", 35040, "a", 30min);
        damage("AUTOSAVE.omsave", 10min);
        held = "AUTOSAVE2.omsave";
        opened = "SAVE10.omsave";
    }
    const test::HeldFile other_program(g.root / held);
    if (!other_program.holds()) {
        SKIP("this user may read everything");
    }
    const app::ContinueStep step = app::first_step(g.session);
    CHECK((step.ask == Ask::held) == !first.empty());
    CHECK(app::main_menu_saves(g.session).can_continue);
    if (!first.empty()) {
        CHECK(step.other.file.filename() == first);
        return;
    }
    const Walk walk = walk_through(g.session, "Y");
    CHECK(walk.opened.filename() == opened);
    CHECK(walk.damaged.find(held) == std::string::npos);
}

TEST_CASE("wrong clock: two evenings with an empty battery, and a game of Classic from such an evening",
          "[app][saves][kept][wrong-clock]") {
    constexpr std::chrono::minutes kYears = 24h * 2200;
    Game g = running_game("openmoo2-clock-battery", kRemake);
    put(g, "SAVE10.omsave", 35050, "a", kYears - 180min);
    put(g, "RESCUED.omsave", 35020, "b", kYears - 20min, true);  // on the second evening, by the clock before the first
    CHECK(say_no(g.session).asked == Names{"RESCUED.omsave"});
    fs::remove(g.root / "RESCUED.omsave");
    // Our own .GAM has a companion file, an original one has none.
    put(g, "SAVE10.omsave", 35050, "a", 24h * 100);
    put(g, "SAVE10.GAM", 35060, "c", kYears);
    CHECK(app::written_at(g.root / "SAVE10.GAM").clock == app::WrittenAt::Clock::right);
    std::ofstream(save::sidecar_path(g.root / "SAVE10.GAM")) << "ours";
    CHECK(app::written_at(g.root / "SAVE10.GAM").clock == app::WrittenAt::Clock::behind);
    CHECK(app::written_order(app::written_at(g.root / "SAVE10.GAM"), app::written_at(g.root / "SAVE10.omsave")) ==
          std::partial_ordering::unordered);
    // Classic shows its own file again.
    Game classic = running_game("openmoo2-clock-battery-c", save::SidecarMode::classic);
    put(classic, "SAVE10.omsave", 35050, "a", 24h * 100);
    put(classic, "SAVE10.GAM", 35060, "c", kYears);
    std::ofstream(save::sidecar_path(classic.root / "SAVE10.GAM")) << "ours";
    CHECK(app::own_slots(classic.session).slots[9].file.filename() == "SAVE10.GAM");
}

TEST_CASE("wrong clock: where one of many has to go, a time from an empty battery counts as just now",
          "[app][saves][kept][wrong-clock]") {
    Game g = running_game("openmoo2-clock-room", kRemake);
    fs::create_directories(g.root);
    const auto stars = g.session.save;
    const auto game_number = [&](int n) {
        auto game = std::make_shared<save::SaveFile>(*stars);
        game->stars[0].x = static_cast<std::uint16_t>(2000 + n);
        g.session.save = game;
    };
    for (int n = 1; n <= 10; ++n) {
        game_number(n);
        put(g, "KEPT" + std::to_string(n) + ".omsave", 35100, "a", n == 1 ? 24h * 2200 : std::chrono::hours{n});
    }
    game_number(11);
    put(g, "SAVE10.omsave", 35100, "a", 5min);
    game_number(12);
    g.session.own_files = std::make_shared<app::OwnFiles>();
    REQUIRE(app::write_auto_save(g.session).empty());
    CHECK(fs::exists(g.root / "KEPT1.omsave"));  // by its time alone the oldest
    CHECK(fs::exists(g.root / "KEPT10.omsave.backup"));
    // Ten backups of one file: the newest of them is the one with the oldest time.
    const fs::path file = g.root / "SAVE5.omsave";
    for (int n = 1; n <= 11; ++n) {
        std::ofstream(file, std::ios::binary) << "content " << n;
        fs::last_write_time(file,
                            fs::file_time_type::clock::now() - (n == 5 ? 24h * 2200 : std::chrono::hours{100 - n}));
        REQUIRE(app::keep_as_backup(file));
    }
    CHECK(bytes_of(g.root / "SAVE5.omsave.backup-5") == "content 5");
    CHECK(bytes_of(g.root / "SAVE5.omsave.backup-2") == "content 11");
}

TEST_CASE("wrong clock: more old files than an entry holds do not send Continue in a circle, and real answers stay",
          "[app][saves][kept][wrong-clock]") {
    Game g = running_game("openmoo2-clock-many", kRemake);
    put(g, "SAVE10.omsave", 35020, "a", 60min);
    put(g, "RESCUED.omsave", 35030, "b", 30min);
    put(g, "SAVE3.omsave", 35040, "c", -24h);
    const std::string copy = "copy";
    for (int n = 0; n < 130; ++n) {  // copies of his own
        const fs::path to = g.root / (copy + std::to_string(n) + ".omsave");
        fs::copy_file(g.root / "SAVE3.omsave", to);
        fs::last_write_time(to, fs::file_time_type::clock::now() + 12h - std::chrono::minutes{n});
    }
    CHECK(say_no(g.session).asked == Names{"RESCUED.omsave", "SAVE3.omsave"});
    // Loading a save of a wrong clock writes nothing about other games Continue never asks about.
    const auto stars = g.session.save;
    for (int n = 1; n <= 12; ++n) {
        auto game = std::make_shared<save::SaveFile>(*stars);
        game->stars[0].x = static_cast<std::uint16_t>(3000 + n);
        g.session.save = game;
        put(g, "KEPT" + std::to_string(n) + ".omsave", 35100, "a", -10h);
    }
    g.session.save = stars;
    const std::string seen = app::seen_by_loading(g.session, g.root / "SAVE3.omsave");
    CHECK(std::ranges::count(seen, ' ') == 0);
    CHECK(app::with_declined("a:1", seen).starts_with("a:1 "));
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
