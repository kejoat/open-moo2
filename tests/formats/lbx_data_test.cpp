// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated test: runs only when MOO2_LBX_DIR points to a folder with the player's own LBX files (no game data is
// part of the repository). Parses and round-trips every .LBX there; videos must be identified as such.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "openmoo2/formats/lbx.hpp"

using namespace openmoo2::formats;
namespace fs = std::filesystem;

namespace {
// The value of an environment variable, empty when it is not set.
std::string env_value(const char* name) {
#ifdef _WIN32
    char* buffer = nullptr;
    std::size_t length = 0;
    std::string value;
    if (_dupenv_s(&buffer, &length, name) == 0 && buffer != nullptr) {
        value = buffer;
        std::free(buffer);  // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    }
    return value;
#else
    const char* v = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once in a test
    return v == nullptr ? std::string{} : std::string{v};
#endif
}
}  // namespace

TEST_CASE("lbx: real files parse and round-trip byte-identically (needs MOO2_LBX_DIR)", "[formats][lbx][data]") {
    const std::string dir_env = env_value("MOO2_LBX_DIR");
    if (dir_env.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path dir{dir_env};
    REQUIRE(fs::is_directory(dir));
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(dir)) {
        std::string ext = e.path().extension().string();
        std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (e.is_regular_file() && ext == ".lbx") {
            files.push_back(e.path());
        }
    }
    std::ranges::sort(files);
    REQUIRE_FALSE(files.empty());

    std::size_t archives = 0;
    std::size_t videos = 0;
    std::size_t entries = 0;
    for (const fs::path& path : files) {
        INFO(path.generic_string());
        std::ifstream in(path, std::ios::binary);
        const Bytes data{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        const auto file = parse_lbx_file(data, path.filename().generic_string());
        REQUIRE(file.has_value());
        if (file->kind == LbxFileKind::video) {
            ++videos;
            continue;
        }
        ++archives;
        entries += file->archive.count();
        const auto out = file->archive.serialize(path.filename().generic_string());
        REQUIRE(out.has_value());
        CHECK(*out == data);
        CHECK(file->archive.file_size() == data.size());
    }
    // Counts for comparison with `lbx.py roundtrip` (1.31: 407 archives, 11 videos, 11061 entries).
    std::cerr << "lbx data test: " << archives << " archives, " << videos << " videos, " << entries << " entries\n";
    CHECK(archives > 0);
}
