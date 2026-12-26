// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The hall of fame on the disk (#1113): held by another program, damaged, a full disk. Made-up names only.
#include "openmoo2/app/hall_store.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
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
bool finish_game(const fs::path& file, const app::HallScore& s) {
    app::LoadedHall loaded = app::load_hall(file);
    (void)loaded.hall.insert(s.entry, s.cheated);
    return app::save_hall(file, std::move(loaded), std::vector{s});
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
    app::LoadedHall at_the_end;
    {
        test::HeldFile held(file);
        if (!held.holds()) {
            SKIP("this user may read everything");
        }
        at_the_end = app::load_hall(file, sim::HallOfFame{});
        CHECK(at_the_end.unread);
        CHECK_FALSE(at_the_end.known);
        // Held to the end: not saved, and nothing is lost.
        (void)at_the_end.hall.insert(score("Second", 200).entry);
        CHECK_FALSE(app::save_hall(file, at_the_end, std::vector{score("Second", 200)}));
    }
    CHECK(read(file) == before);
    CHECK(files_in(dir) == 1);
    // Let go of while the program waits: both stand in it.
    {
        test::HeldFile held(file);
        std::thread other([&held] {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            held.release();
        });
        CHECK(app::save_hall(file, at_the_end, std::vector{score("Second", 200)}));
        other.join();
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
    // A second program has entered a score since this one read the table: that table is kept, too.
    app::LoadedHall first = app::load_hall(file);
    REQUIRE(finish_game(file, score("Other", 300)));
    const std::string others = read(file);
    (void)first.hall.insert(score("Second", 200).entry);
    CHECK(app::save_hall(file, std::move(first), std::vector{score("Second", 200)}));
    CHECK(read(dir / "HOF-REMAKE-old-2.M2") == others);
    // Missing: Classic's filled table counts, or none.
    sim::HallOfFame filled;
    (void)filled.insert(score("Filled", 5).entry);
    CHECK(app::load_hall(dir / "none.M2", filled).hall.entries == filled.entries);
    CHECK_FALSE(app::load_hall(dir / "none.M2").unread);
    CHECK(app::save_hall({}, {}, {}));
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
        app::LoadedHall loaded = app::load_hall(classic, made_up);
        const app::HallScore s = score("In Classic", 300);
        (void)loaded.hall.insert(s.entry);
        REQUIRE(app::save_hall(classic, std::move(loaded), std::vector{s}));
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
        app::LoadedHall loaded;
        {
            const DiskFullAfter disk(10);
            loaded = app::load_hall(remake);
        }
        const app::HallScore s = score("In the Remake", 200);
        (void)loaded.hall.insert(s.entry);
        REQUIRE(app::save_hall(remake, std::move(loaded), std::vector{s}));
        CHECK(has(remake, "Shared"));
        CHECK(has(remake, "In the Remake"));
        CHECK(files_in(dir) == 2);
    }
    SECTION("another program holds the table") {
        app::LoadedHall loaded;
        const app::HallScore s = score("In the Remake", 200);
        {
            test::HeldFile held(classic);
            if (!held.holds()) {
                SKIP("this user may read everything");
            }
            loaded = app::load_hall(remake);
            CHECK(loaded.unread);
            CHECK(loaded.held == classic);  // the file the player is told of
            CHECK_FALSE(fs::exists(remake));
            CHECK_FALSE(app::save_hall(remake, loaded, std::vector{s}));
        }
        REQUIRE(app::save_hall(remake, std::move(loaded), std::vector{s}));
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
