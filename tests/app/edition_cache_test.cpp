// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The edition-check cache file is replaced as a whole and read by complete lines only (#311). The tests use a cache
// file of their own, never the user's.
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <sstream>

#include "first_start_fixture.hpp"
#include "openmoo2/app/app.hpp"

namespace fs = std::filesystem;
namespace fx = openmoo2::test::first_start;

namespace {
// The whole file.
std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
}  // namespace

TEST_CASE("edition cache: written through a temporary file, a half line is never kept", "[app][cache]") {
    const fs::path root = fx::scratch("edition-cache");
    fx::make_game(root / "game");
    const fs::path cache = root / "cache" / "edition-check.cache";
    // The first line as older versions wrote it on Windows.
    fx::write_file(cache, "complete\tline\tone\tx\ty\r\nhalf written line without newl");
    openmoo2::app::check_data_edition(root / "game", nullptr, cache);
    const std::string text = slurp(cache);
    CHECK(text.starts_with("complete\tline\tone\tx\ty\n"));
    CHECK(text.find("half written") == std::string::npos);
    CHECK(text.back() == '\n');
    for (const auto& e : fs::directory_iterator(root / "cache")) {
        CHECK(e.path().extension() != ".tmp");  // no temporary file left behind
    }
    // The same folder again is answered from the cache: the file does not change.
    openmoo2::app::check_data_edition(root / "game", nullptr, cache);
    CHECK(slurp(cache) == text);
    // Another folder adds a line, every line stays whole.
    fx::make_game(root / "other", "HGSTRNGS");
    openmoo2::app::check_data_edition(root / "other", nullptr, cache);
    const std::string more = slurp(cache);
    CHECK(more.size() > text.size());
    CHECK(more.starts_with(text));
    CHECK(more.back() == '\n');
}
