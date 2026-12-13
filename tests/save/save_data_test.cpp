// Data-gated test: runs only when MOO2_SAVE_DIR points to a folder with the player's own SAVE*.GAM files (no game
// data is part of the repository). Every save must parse and serialise to exactly the same bytes.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "openmoo2/save/save.hpp"

using namespace openmoo2::save;
namespace fs = std::filesystem;

namespace {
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
    }
    std::cout << files.size() << " real save(s) round-tripped\n";
}
