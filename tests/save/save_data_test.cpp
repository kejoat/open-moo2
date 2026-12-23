// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated test: runs only when MOO2_SAVE_DIR points to a folder with the player's own SAVE*.GAM files (no game
// data is part of the repository). Every save must parse and serialise to exactly the same bytes.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>

#include "openmoo2/save/fields.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/save.hpp"

using namespace openmoo2::save;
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

TEST_CASE("save: real saves parse and round-trip byte-identically (needs MOO2_SAVE_DIR)", "[save][data]") {
    const std::string dir_env = env_value("MOO2_SAVE_DIR");
    if (dir_env.empty()) {
        SKIP("MOO2_SAVE_DIR is not set");
    }
    REQUIRE(fs::is_directory(fs::path{dir_env}));
    std::vector<fs::path> files;
    for (const auto& e : fs::recursive_directory_iterator(dir_env)) {
        std::string ext = e.path().extension().string();
        std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (e.is_regular_file() && ext == ".gam") {
            files.push_back(e.path());
        }
    }
    std::ranges::sort(files);
    REQUIRE_FALSE(files.empty());
    for (const fs::path& path : files) {
        INFO(path.generic_string());
        std::ifstream in(path, std::ios::binary);
        const Bytes data{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        const auto parsed = parse_save(data, path.filename().generic_string());
        REQUIRE(parsed.has_value());
        CHECK(parsed->file_size() == kStandardSize);
        const auto out = serialize_save(*parsed);
        REQUIRE(out.has_value());
        CHECK(*out == data);
        // The writer for the original accepts it and writes the same bytes.
        const auto original = serialize_original_save(*parsed, path.filename().generic_string());
        REQUIRE(original.has_value());
        CHECK(*original == data);
        // Every region of the layout can be described.
        for (const RegionDef& r : regions()) {
            for (std::size_t i = 0; i < r.count; ++i) {
                REQUIRE(describe_region(*parsed, r.name, i).has_value());
            }
        }
        // Simulation records out of and back into the file change no byte.
        auto state = to_game_state(*parsed, path.filename().generic_string());
        REQUIRE(state.has_value());
        SaveFile copy = *parsed;
        REQUIRE_FALSE(apply_game_state(copy, *state).has_value());
        CHECK(*serialize_save(copy) == data);
    }
    std::cout << files.size() << " real save(s) round-tripped\n";
}

// Writes changed copies of the first real saves (MOO2_SAVE_WRITE_DIR) so that the original can be asked to load them
// (headless check of #103, run by hand). The edits: the human treasury, the first star's name and the description.
TEST_CASE("save: saves written by the remake (needs MOO2_SAVE_DIR and MOO2_SAVE_WRITE_DIR)", "[save][data]") {
    const std::string dir_env = env_value("MOO2_SAVE_DIR");
    const std::string out_env = env_value("MOO2_SAVE_WRITE_DIR");
    if (dir_env.empty() || out_env.empty()) {
        SKIP("MOO2_SAVE_DIR or MOO2_SAVE_WRITE_DIR is not set");
    }
    std::vector<fs::path> files;
    for (const auto& e : fs::recursive_directory_iterator(dir_env)) {
        if (e.is_regular_file() && e.path().extension() == ".GAM" && fs::file_size(e.path()) == kStandardSize) {
            files.push_back(e.path());
        }
    }
    std::ranges::sort(files);
    REQUIRE_FALSE(files.empty());
    fs::create_directories(out_env);
    std::size_t index = 0;
    for (const fs::path& path : files) {
        if (index >= 3) {
            break;
        }
        auto s = read_save_file(path);
        REQUIRE(s.has_value());
        const auto before = serialize_save(*s);
        REQUIRE_FALSE(set_field(*s, "player", 0, "treasury_bc", s->players[0].treasury_bc + 1000).has_value());
        s->stars[0].name = "Remake";
        s->header.description = "Written by the remake";
        const fs::path target = fs::path(out_env) / std::format("W{}.GAM", index + 1);
        const auto written = write_original_save_file(target, *s);
        REQUIRE(written.has_value());
        const auto back = read_save_file(target);
        REQUIRE(back.has_value());
        CHECK(back->players[0].treasury_bc == s->players[0].treasury_bc);
        CHECK(back->stars[0].name == "Remake");
        // Only the three edited fields differ from the source file.
        const auto after = serialize_save(*back);
        std::size_t different = 0;
        for (std::size_t i = 0; i < before->size(); ++i) {
            if ((*before)[i] != (*after)[i]) {
                ++different;
            }
        }
        CHECK(different > 0);
        CHECK(different < 80);
        ++index;
    }
}
