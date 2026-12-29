// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Long paths (#2094): the program's ways with files work past 260 letters, in other alphabets too, and where Windows
// does not allow it the length is named.
#include "openmoo2/core/long_path.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "../long_folder.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

TEST_CASE("long paths: the shipped programs tell Windows that they can use them (#2094)", "[core][long-path]") {
    std::ifstream in(fs::path(OPENMOO2_SOURCE_DIR) / "packaging" / "windows" / "utf8.manifest", std::ios::binary);
    const std::string manifest{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    CHECK(manifest.find(">true</longPathAware>") != std::string::npos);
}

TEST_CASE("long paths: files are written, read, copied and listed past 260 letters (#2094)", "[core][long-path]") {
    if (!long_paths_usable()) {
        REQUIRE_FALSE(test::windows_has_long_paths());  // else the manifest is lost
        SKIP("long paths are switched off in this Windows");
    }
    const fs::path dir = test::long_folder(test::unique_root("openmoo2-long-path"));
    REQUIRE(dir.native().size() > 300);
    REQUIRE(fs::create_directories(dir));
    const fs::path file = dir / u8"Spielstand Жук 一.GAM";
    CHECK_FALSE(replace_file(file, bytes_of("one")).has_value());
    CHECK_FALSE(replace_file(file, bytes_of("two")).has_value());
    REQUIRE(read_file_text(file, kSmallFile).has_value());
    CHECK(*read_file_text(file, kSmallFile) == "two");
    CHECK_FALSE(create_file(dir / "new.ini", bytes_of("three")).has_value());
    REQUIRE(read_file_text(dir / "new.ini", kSmallFile).has_value());
    CHECK(*read_file_text(dir / "new.ini", kSmallFile) == "three");
    CHECK_FALSE(replace_known_file(file, std::nullopt, bytes_of("four")).has_value());
    CHECK(fs::exists(dir / u8"Spielstand Жук 一-old.GAM"));
    CHECK(set_aside(dir / "new.ini").has_value());
    CHECK(fs::copy_file(file, dir / "copy.GAM"));
    CHECK(FolderLock(dir, std::chrono::milliseconds{100}).held());
    CHECK(std::distance(fs::directory_iterator(dir), fs::directory_iterator{}) == 4);
}

TEST_CASE("long paths: a path that is refused for its length is told from one that is not there (#2094)",
          "[core][long-path]") {
    const fs::path shorter = fs::path("a") / std::string(100, 'b');
    const fs::path longer = fs::path("a") / std::string(200, 'b') / std::string(100, 'c');
    CHECK(path_too_long(shorter, kShortFolderPath, std::make_error_code(std::errc::filename_too_long)));
    CHECK_FALSE(path_too_long(shorter, kShortFolderPath));
    {
        const LongPathsAssumedOff off;
        CHECK_FALSE(long_paths_usable());
        CHECK(path_too_long(longer, kShortFolderPath));
        CHECK_FALSE(path_too_long(shorter, kShortFolderPath));
    }
#if !defined(_WIN32)
    CHECK(long_paths_usable());
    CHECK_FALSE(path_too_long(longer, kShortFolderPath));
#endif
}

TEST_CASE("long paths: the whole path counts, and one written for Windows itself takes any length (#2150)",
          "[core][long-path]") {
    const LongPathsAssumedOff off;
    CHECK_FALSE(path_too_long("saves", kShortFolderPath));
    // Short as written, too long with the folder the program runs in.
    const fs::path relative{std::string(kShortFolderPath - 1, 'a')};
    CHECK(path_too_long(relative, kShortFolderPath));
#if defined(_WIN32)
    CHECK_FALSE(path_too_long(fs::path{L"\\\\?\\C:\\" + std::wstring(300, L'a')}, kShortFolderPath));
#endif
}
