// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Files that are replaced whole or not at all (#992).
#include "openmoo2/core/safe_file.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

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
