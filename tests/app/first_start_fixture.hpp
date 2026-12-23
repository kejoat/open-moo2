// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Synthetic game folders and a made-up edition table for the tests of the first start (#292). No game data: the files
// hold dummy bytes and the table holds their hashes.
#pragma once
#include <array>
#include <filesystem>
#include <fstream>
#include <string>

#include "../formats/synthetic_disc.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/edition.hpp"
#include "openmoo2/core/sha256.hpp"

namespace openmoo2::test::first_start {

namespace fs = std::filesystem;

inline constexpr std::array<const char*, 4> kNames{"FONTS.LBX", "MAINMENU.LBX", "HESTRNGS.LBX", "HGSTRNGS.LBX"};

// The dummy bytes of one data file: an archive header and text that differs in length per name.
inline std::string dummy(const std::string& name) {
    return std::string("\0\0\xAD\xFE\0\0\0\0\x0C\0\0\0", 12) + "dummy data of " + name +
           std::string(100 + name.size(), 'x');
}

// An edition table with one made-up profile that lists the four dummy files.
inline content::EditionTable fake_table() {
    content::EditionTable t;
    t.profiles = {{"fake-a", "Fake edition A", "en"}};
    for (const char* n : kNames) {
        const std::string name = n;
        t.files.push_back({name, dummy(name).size(), sha256_hex(dummy(name)), 1U});
    }
    return t;
}

inline void write_file(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << content;
}

// A game folder; `skip` leaves out the files whose name it contains.
inline void make_game(const fs::path& dir, const std::string& skip = {}) {
    for (const char* n : kNames) {
        const std::string name = n;
        if (!skip.empty() && name.find(skip) != std::string::npos) {
            continue;
        }
        write_file(dir / name, dummy(name));
    }
}

inline fs::path scratch(const std::string& base) {
    const fs::path root = unique_root(base);
    fs::remove_all(root);
    fs::create_directories(root);
    return root;
}

// A disc image holding the four dummy files.
inline void make_disc_image(const fs::path& image) {
    std::vector<DiscFile> files;
    for (const char* n : kNames) {
        const std::string name = n;
        files.push_back({name, bytes_of(dummy(name))});
    }
    write_bytes(image, build_iso(files));
}

}  // namespace openmoo2::test::first_start
