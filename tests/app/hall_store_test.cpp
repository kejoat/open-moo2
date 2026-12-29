// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The hall of fame on the disk (#1113): held by another program, damaged, a full disk. Made-up names only.
#include "openmoo2/app/hall_store.hpp"

#include <algorithm>
#include <atomic>
#include <barrier>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../held_file.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/core/safe_file.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

app::HallScore score(const std::string& leader, std::int16_t points) {
    return {.entry = {.leader = leader, .score = points, .race = 1, .difficulty = 2, .race_name = "Made up"}};
}

// The table after a game with this score, as the end of a game does it.
bool finish_game(const fs::path& file, const app::HallScore& s,
                 const std::optional<sim::HallOfFame>& when_missing = std::nullopt) {
    app::HallAtTheEnd end(file, when_missing);
    (void)end.enter(s);
    return end.finish();
}

bool has(const fs::path& file, const std::string& leader) {
    return std::ranges::any_of(app::load_hall(file).hall.entries,
                               [&](const sim::HallEntry& e) { return e.leader == leader; });
}

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::ptrdiff_t files_in(const fs::path& dir) {
    return std::distance(fs::directory_iterator(dir), fs::directory_iterator());
}

}  // namespace

TEST_CASE("hall of fame: a table another program holds keeps its entries (#1113)", "[app][hall]") {
    const fs::path dir = test::unique_root("hall-held");
    const fs::path file = app::hall_file_in(dir, false);
    REQUIRE(finish_game(file, score("First", 100)));
    const std::string before = read(file);
    app::HallAtTheEnd at_the_end(file, sim::HallOfFame{});
    {
        test::HeldFile held(file);
        if (!held.holds()) {
            SKIP("this user may read everything");
        }
        CHECK(app::load_hall(file).unread);
        // Held to the end: not saved, nothing is lost, and the page shows the score all the same.
        CHECK(at_the_end.enter(score("Second", 200)).inserted);
        CHECK(at_the_end.hall().best_score() == 200);
        CHECK(at_the_end.save().inserted);
        CHECK(std::ranges::count(at_the_end.hall().entries, std::string{"Second"}, &sim::HallEntry::leader) == 1);
        CHECK_FALSE(at_the_end.finish());
        CHECK(at_the_end.in_the_way() == file);
    }
    CHECK(read(file) == before);
    CHECK(files_in(dir) == 1);
    // Let go of while the program waits: both stand in it.
    {
        test::HeldFile held(file);
        const test::LetGoAtFirstWait let_go(held);
        CHECK(at_the_end.finish());
        CHECK(let_go.waits() >= 1);
    }
    CHECK(has(file, "First"));
    CHECK(has(file, "Second"));
    CHECK(files_in(dir) == 1);
}

TEST_CASE("hall of fame: a damaged table is kept beside the new one, a full disk changes nothing (#1113)",
          "[app][hall]") {
    const fs::path dir = test::unique_root("hall-damaged");
    const fs::path file = app::hall_file_in(dir, false);
    fs::create_directories(dir);
    std::ofstream(file, std::ios::binary) << "no table";
    REQUIRE(finish_game(file, score("First", 100)));
    CHECK(read(dir / "HOF-REMAKE-old.M2") == "no table");
    CHECK(has(file, "First"));
    CHECK(files_in(dir) == 2);
    const std::string before = read(file);
    for (const std::size_t room : {std::size_t{0}, before.size() - 1}) {
        const DiskFullAfter disk(room);
        CHECK_FALSE(finish_game(file, score("Second", 200)));
        CHECK(read(file) == before);
        CHECK(files_in(dir) == 2);
    }
    // A second program has entered a score since the game here ended: both stay (#2174).
    app::HallAtTheEnd here(file);
    REQUIRE(finish_game(file, score("Other", 300)));
    CHECK(here.enter(score("Second", 200)).message == sim::HallMessage::good);  // the other one is the best
    CHECK(here.finish());
    CHECK(has(file, "First"));
    CHECK(has(file, "Other"));
    CHECK(has(file, "Second"));
    CHECK(files_in(dir) == 2);  // nothing had to be put aside
    // Missing: Classic's filled table counts, or none.
    sim::HallOfFame filled;
    (void)filled.insert(score("Filled", 5).entry);
    CHECK(app::load_hall(dir / "none.M2", filled).hall.entries == filled.entries);
    CHECK_FALSE(app::load_hall(dir / "none.M2").unread);
}

TEST_CASE("hall of fame: every score stays when several programs end a game at the same time (#2174)",
          "[app][hall][threads]") {
    const fs::path dir = test::unique_root("hall-together");
    fs::create_directories(dir);
    const fs::path file = app::hall_file_in(dir, false);
    constexpr int kPrograms = 5, kGames = 2;  // ten places
    std::barrier start(kPrograms);
    std::atomic<int> saved{0};
    std::vector<std::thread> programs;
    for (int p = 0; p < kPrograms; ++p) {
        programs.emplace_back([&, p] {
            app::HallAtTheEnd end(file);
            start.arrive_and_wait();  // all of them know the same table
            for (int g = 0; g < kGames; ++g) {
                (void)end.enter(score(std::format("P{}G{}", p, g), static_cast<std::int16_t>(100 + 10 * p + g)));
                saved += end.finish() ? 1 : 0;
            }
        });
    }
    std::ranges::for_each(programs, &std::thread::join);
    CHECK(saved == kPrograms * kGames);
    for (int p = 0; p < kPrograms; ++p) {
        for (int g = 0; g < kGames; ++g) {
            INFO("program " << p << ", game " << g);
            CHECK(has(file, std::format("P{}G{}", p, g)));
        }
    }
    CHECK(files_in(dir) == 1);
}

TEST_CASE("hall of fame: the end of a game reaches the file with the score, not before (#2180)", "[app][hall]") {
    const fs::path dir = test::unique_root("hall-when");
    fs::create_directories(dir);
    const fs::path file = app::hall_file_in(dir, false);
    app::HallAtTheEnd end(file);
    CHECK(files_in(dir) == 0);
    CHECK(end.enter(score("First", 300)).message == sim::HallMessage::best);
    CHECK(has(file, "First"));
    CHECK_FALSE(has(file, "Second"));
    CHECK(end.enter(score("Second", 200)).message == sim::HallMessage::good);
    CHECK(has(file, "Second"));
    // In two steps, as Classic: the place first, the file with the second.
    CHECK(end.place(score("Third", 250)).message == sim::HallMessage::good);
    CHECK(end.hall().entries[8].leader == "Third");
    CHECK_FALSE(has(file, "Third"));
    CHECK(end.save().place == 8);
    CHECK(has(file, "Third"));
    CHECK(std::ranges::count(end.hall().entries, std::string{"Third"}, &sim::HallEntry::leader) == 1);
    // After a cheat code, and with a score below them all, the file stays as it is.
    const std::string before = read(file);
    const app::HallScore cheat{.entry = score("Cheat", 900).entry, .cheated = true};
    CHECK(end.enter(cheat).message == sim::HallMessage::cheated);
    CHECK(end.enter(score("Low", -5)).message == sim::HallMessage::none);
    CHECK(read(file) == before);
    CHECK(end.finish());
    // Classic without a file (seen in the original 2026-12-29): the made-up table is written when the page opens, and
    // the first score takes the place of its best entry. One that was there before loses its lowest.
    sim::HallOfFame made_up;
    for (std::size_t i = 0; i < sim::kHallEntries; ++i) {
        made_up.entries.at(i) = score(std::format("Made {}", i), static_cast<std::int16_t>(1000 - 50 * i)).entry;
    }
    const fs::path classic = app::hall_file_in(dir, true);
    for (const bool there : {false, true}) {
        INFO("the table is there before the game ends: " << there);
        fs::remove(classic);
        if (there) {
            app::write_first_hall(classic, made_up);
        }
        app::HallAtTheEnd game(classic, made_up);
        CHECK(fs::exists(classic) == there);
        game.page_opens();
        CHECK(read(classic).size() == sim::kHallFileBytes);
        CHECK(has(classic, "Made 0"));
        CHECK(game.enter(score("Classic", 700)).inserted);
        CHECK(has(classic, "Classic"));
        CHECK(has(classic, "Made 0") == there);
        CHECK(has(classic, "Made 9") != there);
    }
    // Nothing entered (seen in the original 2026-12-29): the page shows the made-up table in order all the same, and
    // the next winner's score drops the lowest entry, not the best one.
    for (const bool cheated : {false, true}) {
        INFO("cheated: " << cheated);
        fs::remove(classic);
        app::HallAtTheEnd low(classic, made_up);
        low.page_opens();
        const app::HallScore none{.entry = score("None", cheated ? 700 : 10).entry, .cheated = cheated};
        CHECK_FALSE(low.place(none).inserted);
        CHECK_FALSE(low.save().inserted);
        CHECK(low.hall().entries.back().leader == "Made 0");  // the last one stands on top
        CHECK(low.hall().entries.front().leader == "Made 9");
        CHECK(low.enter(score("Next", 700)).inserted);
        CHECK(has(classic, "Made 0"));
        CHECK_FALSE(has(classic, "Made 9"));
    }
    // Without a file the table lives as long as the end of the game.
    app::HallAtTheEnd memory({});
    CHECK(memory.enter(score("First", 300)).message == sim::HallMessage::best);
    CHECK(memory.enter(score("Second", 200)).message == sim::HallMessage::good);
    CHECK(memory.finish());
}

TEST_CASE("hall of fame: the table both modes shared is copied once to the Remake, then each has its own (#1313)",
          "[app][hall]") {
    const fs::path dir = test::unique_root("hall-two");
    fs::remove_all(dir);  // each section begins anew
    const fs::path classic = app::hall_file_in(dir, true);
    const fs::path remake = app::hall_file_in(dir, false);
    CHECK(classic == dir / "HOF.M2");  // the name the original and older versions know
    CHECK(remake != classic);
    // An older version has left one table.
    fs::create_directories(dir);
    const auto shared_table = [&] {
        sim::HallOfFame hall;
        (void)hall.insert(score("Shared", 100).entry);
        const auto bytes = hall.serialize();
        std::ofstream(classic, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    };
    shared_table();
    const std::string before = read(classic);
    SECTION("the Remake comes first") {
        CHECK(has(remake, "Shared"));  // a look is enough
        CHECK(read(remake) == before);
        CHECK(read(classic) == before);
        REQUIRE(finish_game(remake, score("In the Remake", 200)));
        CHECK_FALSE(has(classic, "In the Remake"));
        REQUIRE(finish_game(classic, score("In Classic", 300)));
    }
    SECTION("Classic comes first: the Remake gets the table from before its score") {
        REQUIRE(finish_game(classic, score("In Classic", 300)));
        CHECK(read(remake) == before);
        REQUIRE(finish_game(remake, score("In the Remake", 200)));
    }
    CHECK(has(classic, "Shared"));
    CHECK(has(classic, "In Classic"));
    CHECK_FALSE(has(classic, "In the Remake"));
    CHECK(has(remake, "Shared"));
    CHECK(has(remake, "In the Remake"));
    CHECK_FALSE(has(remake, "In Classic"));
    CHECK(files_in(dir) == 2);
}

TEST_CASE("hall of fame: the made-up entries of Classic never come into the Remake's table (#1313)", "[app][hall]") {
    const fs::path dir = test::unique_root("hall-made-up");
    fs::remove_all(dir);  // each section begins anew
    const fs::path classic = app::hall_file_in(dir, true);
    const fs::path remake = app::hall_file_in(dir, false);
    sim::HallOfFame made_up;
    (void)made_up.insert(score("Made up", 5).entry);
    SECTION("a look in Classic") {
        app::write_first_hall(classic, made_up);
        CHECK(has(classic, "Made up"));
        const std::string first = read(classic);
        app::write_first_hall(classic, sim::HallOfFame{});  // the table is there: it stays
        CHECK(read(classic) == first);
    }
    SECTION("a game of Classic") {
        REQUIRE(finish_game(classic, score("In Classic", 300), made_up));
        CHECK(has(classic, "Made up"));
    }
    CHECK(read(remake).size() == 452);
    CHECK(app::load_hall(remake).hall.entries == sim::HallOfFame{}.entries);
    CHECK(files_in(dir) == 2);
}

TEST_CASE("hall of fame: a copy that fails loses nothing and is tried again (#1313)", "[app][hall]") {
    const fs::path dir = test::unique_root("hall-copy");
    fs::remove_all(dir);  // each section begins anew
    const fs::path classic = app::hall_file_in(dir, true);
    const fs::path remake = app::hall_file_in(dir, false);
    sim::HallOfFame shared;
    (void)shared.insert(score("Shared", 100).entry);
    app::write_first_hall(classic, shared);
    REQUIRE(has(classic, "Shared"));
    fs::remove(remake);  // as an older version leaves the folder
    const std::string before = read(classic);

    SECTION("a full disk") {
        {
            const DiskFullAfter disk(10);
            CHECK(has(remake, "Shared"));  // shown all the same
            CHECK_FALSE(fs::exists(remake));
            CHECK_FALSE(finish_game(remake, score("Lost", 200)));
            CHECK(files_in(dir) == 1);
        }
        CHECK(has(remake, "Shared"));
        CHECK(fs::exists(remake));
    }
    SECTION("the first score of the Remake is written with the whole copy") {
        app::HallAtTheEnd end(remake);
        {
            const DiskFullAfter disk(10);
            CHECK(end.enter(score("In the Remake", 200)).inserted);
            CHECK_FALSE(fs::exists(remake));
        }
        REQUIRE(end.finish());
        CHECK(has(remake, "Shared"));
        CHECK(has(remake, "In the Remake"));
        CHECK(files_in(dir) == 2);
    }
    SECTION("another program holds the table") {
        app::HallAtTheEnd end(remake);
        {
            test::HeldFile held(classic);
            if (!held.holds()) {
                SKIP("this user may read everything");
            }
            const app::LoadedHall loaded = app::load_hall(remake);
            CHECK(loaded.unread);
            CHECK(loaded.held == classic);  // the file the player is told of
            CHECK(end.enter(score("In the Remake", 200)).inserted);
            CHECK_FALSE(end.finish());
            CHECK(end.in_the_way() == classic);
            CHECK_FALSE(fs::exists(remake));
        }
        REQUIRE(end.finish());
        CHECK(has(remake, "Shared"));
        CHECK(has(remake, "In the Remake"));
    }
    SECTION("Classic: no made-up table before the Remake has its own, but a score is never lost") {
        fs::remove(classic);
        {
            const DiskFullAfter disk(0, app::kRemakeHallName);
            app::write_first_hall(classic, shared);
            CHECK_FALSE(fs::exists(classic));
            REQUIRE(finish_game(classic, score("In Classic", 300)));
            CHECK(has(classic, "In Classic"));
            CHECK_FALSE(fs::exists(remake));
        }
        CHECK(has(remake, "In Classic"));
    }
    if (fs::exists(classic) && !has(classic, "In Classic")) {
        CHECK(read(classic) == before);
    }
}

TEST_CASE("hall of fame: a damaged shared table stays for Classic, the Remake begins empty (#1313)", "[app][hall]") {
    const fs::path dir = test::unique_root("hall-shared-damaged");
    const fs::path classic = app::hall_file_in(dir, true);
    const fs::path remake = app::hall_file_in(dir, false);
    fs::create_directories(dir);
    std::ofstream(classic, std::ios::binary) << "no table";
    CHECK(app::load_hall(remake).hall.entries == sim::HallOfFame{}.entries);
    CHECK(read(classic) == "no table");
    REQUIRE(finish_game(classic, score("In Classic", 300)));
    CHECK(read(dir / "HOF-old.M2") == "no table");
    CHECK_FALSE(has(remake, "In Classic"));
}

TEST_CASE("hall of fame: Classic fills a damaged table at the look, not one that is held (#1313)", "[app][hall]") {
    const fs::path dir = test::unique_root("hall-look-damaged");
    const fs::path classic = app::hall_file_in(dir, true);
    fs::create_directories(dir);
    sim::HallOfFame made_up;
    (void)made_up.insert(score("Made up", 5).entry);
    CHECK(app::wants_first_hall(classic));
    CHECK_FALSE(app::wants_first_hall({}));
    std::ofstream(classic, std::ios::binary) << "no table";
    CHECK(app::wants_first_hall(classic));
    {
        const test::HeldFile held(classic);
        if (held.holds()) {
            CHECK_FALSE(app::wants_first_hall(classic));
        }
    }
    app::write_first_hall(classic, made_up);
    CHECK(has(classic, "Made up"));
    CHECK(read(dir / "HOF-old.M2") == "no table");
    CHECK_FALSE(app::wants_first_hall(classic));
    CHECK_FALSE(has(app::hall_file_in(dir, false), "Made up"));
}
