// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Files that are replaced whole or not at all (#992).
#include "openmoo2/core/safe_file.hpp"

#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../held_file.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/core/read_file.hpp"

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
    // Counted in tries: only Windows needs more than one, elsewhere a file that is open can be replaced.
    int tries = 0;
    std::ifstream reader(file, std::ios::binary);
    REQUIRE(reader.is_open());
    SECTION("he is through after some tries") {
        const InsteadOfWaiting counted([&] {
            if (++tries == 3) {
                reader.close();
            }
            return tries < 10;
        });
        CHECK_FALSE(replace_file(file, bytes_of("after")).has_value());
        CHECK(text_of(file) == "after");
#if defined(_WIN32)
        CHECK(tries == 3);
#else
        CHECK(tries == 0);
#endif
    }
#if defined(_WIN32)
    SECTION("he keeps it: the old file stays, and nothing lies beside it") {
        const InsteadOfWaiting counted([&] { return ++tries < 5; });
        CHECK(replace_file(file, bytes_of("after")) == FileProblem::replace);
        CHECK(tries == 5);
        CHECK(text_of(file) == "before");
        CHECK_FALSE(fs::exists(dir / "a.txt.tmp"));
    }
    SECTION("a virus scanner looks at the file just written, which gets a new name") {
        reader.close();
        const fs::path fresh = dir / "b.txt";
        REQUIRE_FALSE(write_beside(fresh, bytes_of("new")).has_value());
        std::ifstream scanner(dir / "b.txt.tmp", std::ios::binary);
        REQUIRE(scanner.is_open());
        const InsteadOfWaiting counted([&] {
            if (++tries == 2) {
                scanner.close();
            }
            return tries < 5;
        });
        CHECK_FALSE(take_place(fresh).has_value());
        CHECK(tries == 2);
        CHECK(text_of(fresh) == "new");
    }
    SECTION("nobody waits for a write-protected file or a folder") {
        reader.close();
        const InsteadOfWaiting counted([&] { return ++tries < 5; });
        // Windows knows one mark for all: it is set only when nobody has the right to write.
        constexpr fs::perms kWrite = fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write;
        fs::permissions(file, kWrite, fs::perm_options::remove);
        CHECK(replace_file(file, bytes_of("after")) == FileProblem::replace);
        fs::permissions(file, kWrite, fs::perm_options::add);
        CHECK(text_of(file) == "before");
        fs::create_directories(dir / "folder");
        CHECK(replace_file(dir / "folder", bytes_of("after")) == FileProblem::replace);
        CHECK(tries == 0);
    }
#endif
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

TEST_CASE("safe file: what is left under the temporary name is never written into (#1313)", "[core][files]") {
    const fs::path dir = test::unique_root("openmoo2-safe-file-second-name");
    fs::create_directories(dir);
    const fs::path file = dir / "mine.txt";
    const fs::path temp = dir / "mine.txt.tmp";
    CHECK_FALSE(replace_file(file, bytes_of("the old content")).has_value());
    // As a program that was killed can leave it: two names of one file.
    std::error_code ec;
    fs::create_hard_link(file, temp, ec);
    if (ec) {
        SKIP("this disk has no second names");
    }
    {
        const DiskFullAfter disk(3);
        CHECK(replace_file(file, bytes_of("the new content")) == FileProblem::write);
    }
    CHECK(text_of(file) == "the old content");
    fs::create_hard_link(file, temp, ec);
    CHECK_FALSE(replace_file(file, bytes_of("the new content")).has_value());
    CHECK(text_of(file) == "the new content");
    CHECK_FALSE(fs::exists(temp));
    // Something that cannot be taken away: no write, and nothing is lost.
    fs::create_directories(temp / "x");
    CHECK(replace_file(file, bytes_of("another")) == FileProblem::write);
    CHECK(text_of(file) == "the new content");
}

TEST_CASE("safe file: another name is taken only when nobody has it (#2526)", "[core][files]") {
    const fs::path dir = test::unique_root("openmoo2-safe-file-name");
    fs::create_directories(dir);
    REQUIRE_FALSE(create_file(dir / "one", bytes_of("one")).has_value());
    REQUIRE_FALSE(create_file(dir / "two", bytes_of("two")).has_value());
    std::error_code ec;
    CHECK_FALSE(move_to_free_name(dir / "one", dir / "two", ec));
    CHECK_FALSE(ec);  // taken, no fault
    CHECK(text_of(dir / "one") == "one");
    CHECK(text_of(dir / "two") == "two");
    CHECK(move_to_free_name(dir / "one", dir / "three", ec));
    CHECK_FALSE(fs::exists(dir / "one"));
    CHECK(text_of(dir / "three") == "one");
    CHECK_FALSE(move_to_free_name(dir / "nothing", dir / "four", ec));
    CHECK(ec);
}

TEST_CASE("safe file: whoever makes a file first has it, the others leave it (#1313)", "[core][files]") {
    const fs::path dir = test::unique_root("openmoo2-safe-file-create");
    fs::create_directories(dir);
    const auto files = [&dir] { return std::distance(fs::directory_iterator(dir), fs::directory_iterator()); };
    constexpr int kRounds = 40, kPrograms = 6;
    for (int round = 0; round < kRounds; ++round) {
        const fs::path file = dir / ("made-" + std::to_string(round) + ".txt");
        std::atomic<int> ready{0};
        std::vector<std::string> seen(kPrograms);
        std::vector<std::thread> programs;
        for (int p = 0; p < kPrograms; ++p) {
            programs.emplace_back([&, p] {
                const std::string content(5000, static_cast<char>('a' + p));
                ++ready;
                while (ready < kPrograms) {  // all at once
                }
                if (!create_file(file, bytes_of(content))) {
                    // As the program reads it: Windows holds a file for a moment while it gets its name.
                    if (auto text = read_file_text(file, 100'000, std::chrono::seconds{60})) {
                        seen[static_cast<std::size_t>(p)] = std::move(*text);
                    }
                }
            });
        }
        for (std::thread& t : programs) {
            t.join();
        }
        const std::string made = text_of(file);
        INFO("round " << round);
        CHECK(made == std::string(5000, made.empty() ? '?' : made.front()));
        for (const std::string& s : seen) {
            CHECK(s == made);  // what one has seen stays
        }
    }
    CHECK(files() == kRounds);
    // No room: nothing is left, and the next one makes it.
    {
        const DiskFullAfter disk(3);
        CHECK(create_file(dir / "late.txt", bytes_of("content")) == FileProblem::write);
        CHECK(files() == kRounds);
    }
    CHECK_FALSE(create_file(dir / "late.txt", bytes_of("content")).has_value());
    CHECK(text_of(dir / "late.txt") == "content");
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
