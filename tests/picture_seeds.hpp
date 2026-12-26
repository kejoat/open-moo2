// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The made-up pictures of tests/fuzz/make_picture_seeds.py for the tests of the player's own pictures (#1177).
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace openmoo2::test {

// One of them by its name; empty when the file is missing.
inline std::vector<std::uint8_t> picture_seed(const std::string& name) {
    std::ifstream in(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "tests" / "fuzz" / "picture-seeds" / (name + ".seed"),
                     std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    return {text.begin(), text.end()};
}

}  // namespace openmoo2::test
