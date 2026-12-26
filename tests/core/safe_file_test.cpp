// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Files that are replaced whole or not at all (#992).
#include "openmoo2/core/safe_file.hpp"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#include "../held_file.hpp"
#include "../test_tmp.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

std::string text_of(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace

TEST_CASE("safe file: the new content takes the old one's place, and a failure leaves it (#992)", "[core]") {
    const fs::path dir = test::unique_root("openmoo2-safe-file");
    fs::create_directories(dir);
    const fs::path file = dir / fs::path(u8"F\u00e4hre.txt");
    CHECK_FALSE(replace_file(file, bytes_of("one")).has_value());
    CHECK(text_of(file) == "one");
    CHECK_FALSE(replace_file(file, bytes_of("")).has_value());
    CHECK(text_of(file).empty());
    CHECK_FALSE(replace_file(file, bytes_of("two")).has_value());

    // The first step alone changes nothing.
    CHECK_FALSE(write_beside(file, bytes_of("three")).has_value());
    CHECK(text_of(file) == "two");
    drop_beside(file);
    CHECK(std::distance(fs::directory_iterator(dir), fs::directory_iterator()) == 1);

    // No folder; a folder in the place of the file.
    CHECK(replace_file(dir / "none" / "x.txt", bytes_of("x")) == FileProblem::write);
    fs::create_directories(dir / "taken" / "x");
    CHECK(replace_file(dir / "taken", bytes_of("x")) == FileProblem::replace);
    CHECK(fs::is_directory(dir / "taken" / "x"));
    CHECK_FALSE(fs::exists(dir / "taken.tmp"));
    CHECK(text_of(file) == "two");
}

TEST_CASE("safe file: somebody who only reads the file for a moment does not stop it (#1060)", "[core]") {
    const fs::path dir = test::unique_root("openmoo2-safe-file-read");
    fs::create_directories(dir);
    const fs::path file = dir / "a.txt";
    REQUIRE_FALSE(replace_file(file, bytes_of("before")).has_value());
    std::ifstream reader(file, std::ios::binary);
    REQUIRE(reader.is_open());
    std::thread soon([&reader] {
        std::this_thread::sleep_for(std::chrono::milliseconds{30});
        reader.close();
    });
    const auto problem = replace_file(file, bytes_of("after"));
    soon.join();
    CHECK_FALSE(problem.has_value());
    CHECK(text_of(file) == "after");
}

TEST_CASE("safe file: a disk that is full after some bytes costs nothing of the file of before (#1110)", "[core]") {
    const fs::path dir = test::unique_root("openmoo2-safe-file-full");
    fs::create_directories(dir);
    const fs::path file = dir / "a.txt";
    REQUIRE_FALSE(replace_file(file, bytes_of("before")).has_value());
    for (const std::uint64_t room : {0U, 1U, 4U}) {
        const DiskFullAfter full(room);
        CHECK(replace_file(file, bytes_of("after")) == FileProblem::write);
        CHECK(text_of(file) == "before");
        CHECK(std::distance(fs::directory_iterator(dir), fs::directory_iterator()) == 1);
    }
    {
        const DiskFullAfter full(8);  // enough for the first, not for the second
        CHECK_FALSE(replace_file(file, bytes_of("after")).has_value());
        CHECK(replace_file(file, bytes_of("later")) == FileProblem::write);
    }
    CHECK(text_of(file) == "after");
    CHECK_FALSE(replace_file(file, bytes_of("later")).has_value());
}

TEST_CASE("safe file: a full disk leaves no half copy and nothing over a content without its copy (#1113)",
          "[core][files]") {
    const fs::path dir = test::unique_root("openmoo2-safe-file-full-copy");
    fs::create_directories(dir);
    const fs::path file = dir / "mine.txt";
    const std::string before(300, 'a');
    const std::string after(5000, 'b');
    REQUIRE_FALSE(replace_file(file, bytes_of(before)).has_value());
    for (const std::uint64_t room : {0U, 1U, 4999U}) {
        INFO("room for " << room << " bytes");
        const DiskFullAfter disk(room);
        CHECK(replace_known_file(file, bytes_of(before), bytes_of(after)) == FileProblem::write);
        CHECK(text_of(file) == before);
        CHECK(std::distance(fs::directory_iterator(dir), fs::directory_iterator()) == 1);
    }
    {  // no room for the copy of a content the writer does not know: nothing is written
        const DiskFullAfter disk(299);
        CHECK(replace_known_file(file, std::nullopt, bytes_of("c")) == FileProblem::copy);
    }
    CHECK(text_of(file) == before);
    CHECK(std::distance(fs::directory_iterator(dir), fs::directory_iterator()) == 1);
    {  // the copy still fits, the new content does not: both hold what was there
        const DiskFullAfter disk(300);
        CHECK(replace_known_file(file, std::nullopt, bytes_of("c")) == FileProblem::write);
    }
    CHECK(text_of(file) == before);
    CHECK(text_of(dir / "mine-old.txt") == before);
    CHECK_FALSE(replace_known_file(file, bytes_of(before), bytes_of(after)).has_value());
    CHECK(text_of(file) == after);
}

TEST_CASE("safe file: nothing goes over a content the writer does not know without a copy (#1113)", "[core][files]") {
    const fs::path dir = test::unique_root("openmoo2-safe-file-known");
    fs::create_directories(dir);
    const fs::path file = dir / "mine.txt";
    const auto files = [&dir] { return std::distance(fs::directory_iterator(dir), fs::directory_iterator()); };
    CHECK_FALSE(replace_known_file(file, std::nullopt, bytes_of("one")).has_value());  // missing: as always
    CHECK_FALSE(replace_known_file(file, bytes_of("one"), bytes_of("two")).has_value());
    CHECK(files() == 1);
    // Not understood, and changed by somebody else since it was read.
    CHECK_FALSE(replace_known_file(file, std::nullopt, bytes_of("three")).has_value());
    CHECK(text_of(dir / "mine-old.txt") == "two");
    CHECK_FALSE(replace_known_file(file, bytes_of("two"), bytes_of("four")).has_value());
    CHECK(text_of(dir / "mine-old-2.txt") == "three");
    CHECK(text_of(file) == "four");
    CHECK(files() == 3);
    // The same content is kept once.
    CHECK(keep_old_copy(file, bytes_of("two")).value().file == dir / "mine-old.txt");
    CHECK_FALSE(keep_old_copy(file, bytes_of("two")).value().made);
    CHECK(files() == 3);
    // Held: nothing is written, and it is no missing file.
    {
        const test::HeldFile held(file);
        if (!held.holds()) {
            SKIP("this user may read everything");
        }
        CHECK(replace_known_file(file, bytes_of("four"), bytes_of("five")) == FileProblem::held);
        CHECK(replace_known_file(file, std::nullopt, bytes_of("five")) == FileProblem::held);
    }
    CHECK(text_of(file) == "four");
    CHECK(files() == 3);
    // A copy that cannot be read is no copy of ours: the next name.
    {
        const test::HeldFile held(dir / "mine-old.txt");
        CHECK(keep_old_copy(file, bytes_of("two")).value().file == dir / "mine-old-3.txt");
    }
    for (const FileProblem p : {FileProblem::write, FileProblem::replace, FileProblem::held, FileProblem::copy}) {
        CHECK_FALSE(file_problem_text(p, 5).empty());
    }
}
