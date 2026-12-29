// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The version string of the build (core/version.hpp) and its number.
#include "openmoo2/core/version.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "openmoo2/core/sha256.hpp"

namespace fs = std::filesystem;

TEST_CASE("version string matches the numeric version", "[core]") {
    const auto v = openmoo2::version();
    CHECK(v.major >= 0);
    CHECK(openmoo2::version_string().starts_with("OpenMOO2 "));
    CHECK("OpenMOO2 " + openmoo2::full_version() ==
          std::string{openmoo2::version_string()} + " build " + std::string{openmoo2::build_number()});
}

// The number is made by a script of the build (cmake/BuildNumber.cmake); here once more, so that a build with an old
// number is found, and that line ends do not count on any system. Hidden: ctest runs it where the program was built
// (build_number in tests/CMakeLists.txt); elsewhere the sources may be newer than the program.
TEST_CASE("version: the number of the build is the number of its sources (#943)", "[.build-number]") {
    const fs::path root{OPENMOO2_SOURCE_DIR};
    std::vector<std::string> files;
    const auto collect = [&](const fs::path& folder, const std::vector<std::string>& kinds) {
        for (const fs::directory_entry& entry : fs::recursive_directory_iterator(folder)) {
            const bool wanted =
                kinds.empty() || std::ranges::find(kinds, entry.path().extension().string()) != kinds.end();
            if (entry.is_regular_file() && wanted) {
                files.push_back(entry.path().lexically_relative(root).generic_string());
            }
        }
    };
    collect(root / "src", {".cpp", ".hpp", ".inc", ".in", ".c"});
    collect(root / "data" / "rules", {".rules"});
    collect(root / "cmake" / "vcpkg-ports", {});  // every file of our own libraries' recipes
    files.push_back("vcpkg.json");
    std::ranges::sort(files);
    REQUIRE(files.size() > 300);
    std::string all;
    for (const std::string& name : files) {
        std::ifstream in(root / name, std::ios::binary);
        std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        std::erase(text, '\r');
        all += name + ' ' + openmoo2::sha256_hex(text) + '\n';
    }
    CHECK(openmoo2::build_number() == openmoo2::sha256_hex(all).substr(0, 10));
}
