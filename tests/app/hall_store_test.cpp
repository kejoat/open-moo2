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
    const fs::path file = dir / "HOF.M2";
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
    const fs::path file = dir / "HOF.M2";
    fs::create_directories(dir);
    std::ofstream(file, std::ios::binary) << "no table";
    REQUIRE(finish_game(file, score("First", 100)));
    CHECK(read(dir / "HOF-old.M2") == "no table");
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
    CHECK(read(dir / "HOF-old-2.M2") == others);
    // Missing: Classic's filled table counts, or none.
    sim::HallOfFame filled;
    (void)filled.insert(score("Filled", 5).entry);
    CHECK(app::load_hall(dir / "none.M2", filled).hall.entries == filled.entries);
    CHECK_FALSE(app::load_hall(dir / "none.M2").unread);
    CHECK(app::save_hall({}, {}, {}));
}
