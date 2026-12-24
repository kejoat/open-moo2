// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Made-up copies older than 1.31, made-up official patches and an edition table that knows them (issue #584). No game
// data: every file holds dummy bytes, the table their hashes.
#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "../formats/synthetic_disc.hpp"
#include "../formats/synthetic_zip.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/edition.hpp"
#include "openmoo2/core/sha256.hpp"

namespace openmoo2::test::older {

namespace fs = std::filesystem;

// File name -> variant of its content.
using Files = std::map<std::string, int>;

// The bytes of a file in one variant: an empty archive and some text.
inline std::string bytes(const std::string& name, int variant) {
    return std::string("\0\0\xAD\xFE\0\0\0\0\x0C\0\0\0", 12) + "made-up " + name + " variant " +
           std::to_string(variant) + std::string(40 + name.size(), 'y');
}

// `over` laid over `base`, as a patch does.
inline Files laid_over(Files base, const Files& over) {
    for (const auto& [name, variant] : over) {
        base[name] = variant;
    }
    return base;
}

// Thirty files that never change, and the pictures of the menu.
inline Files common() {
    Files f;
    for (int i = 0; i < 30; ++i) {
        f["PIC" + std::to_string(10 + i) + ".LBX"] = 0;
    }
    return f;
}

// Variants: 1 = 1.1, 3 = 1.30, 4 = the text of the 1.31 CD, 9 = official 1.31.
inline Files cd_11() {
    return laid_over(common(), {{"RULES.LBX", 1},
                                {"HELP.LBX", 1},
                                {"IFONTS.LBX", 9},
                                {"WARNING.LBX", 9},
                                {"INSTALL.LBX", 9},
                                {"FILEDATA.LBX", 9}});
}
inline Files cd_130() {
    return laid_over(common(), {{"RULES.LBX", 3},
                                {"HESTRNGS.LBX", 3},
                                {"HELP.LBX", 3},
                                {"IFONTS.LBX", 3},
                                {"WARNING.LBX", 9},
                                {"INSTALL.LBX", 3},
                                {"FILEDATA.LBX", 3},
                                {"HGSTRNGS.LBX", 3},
                                {"GER_HELP.LBX", 3},
                                {"HFSTRNGS.LBX", 3}});
}
inline Files patch_en() {
    return {{"RULES.LBX", 9}, {"ADDED.LBX", 9}, {"HESTRNGS.LBX", 9}, {"HELP.LBX", 9}};
}
inline Files patch_de() {
    return {{"RULES.LBX", 9}, {"ADDED.LBX", 9}, {"HGSTRNGS.LBX", 9}, {"GER_HELP.LBX", 9}};
}
inline Files cd_131() {
    return laid_over(cd_130(), {{"RULES.LBX", 9},
                                {"ADDED.LBX", 9},
                                {"HESTRNGS.LBX", 4},
                                {"HELP.LBX", 4},
                                {"HGSTRNGS.LBX", 4},
                                {"GER_HELP.LBX", 4},
                                {"HFSTRNGS.LBX", 4}});
}
inline Files installed_en() {
    return laid_over(cd_11(), patch_en());
}

// The table of all of them; the 1.1 copy with the patch is byte for byte the English install and has no row of its own.
inline content::EditionTable table() {
    const std::vector<std::pair<content::EditionProfile, Files>> all{
        {{"cd-1.1", "Made-up CD 1.1", "en", "1.1", true, ""}, cd_11()},
        {{"cd-1.30", "Made-up CD 1.30", "de", "1.30", true, ""}, cd_130()},
        {{"cd-1.31", "Made-up CD 1.31", "fr", "1.30", false, ""}, cd_131()},
        {{"installed-1.31-en", "Made-up English 1.31", "en", "1.31", false, ""}, installed_en()},
        {{"patch-1.31-en", "Made-up 1.31 patch, English", "en", "1.31", false, ""}, patch_en()},
        {{"patch-1.31-de", "Made-up 1.31 patch, German", "de", "", false, ""}, patch_de()},
        {{"cd-1.30-patched-en", "Made-up CD 1.30, English patch", "de", "1.31", false, "cd-1.30"},
         laid_over(cd_130(), patch_en())},
        {{"cd-1.30-patched-de", "Made-up CD 1.30, German patch", "de", "1.30", false, "cd-1.30"},
         laid_over(cd_130(), patch_de())},
        {{"cd-1.30-patched-en-de", "Made-up CD 1.30, both patches", "de", "1.31", false, "cd-1.30"},
         laid_over(laid_over(cd_130(), patch_en()), patch_de())},
    };
    content::EditionTable t;
    std::map<std::pair<std::string, int>, std::uint32_t> masks;
    for (std::size_t p = 0; p < all.size(); ++p) {
        t.profiles.push_back(all[p].first);
        for (const auto& file : all[p].second) {
            masks[file] |= std::uint32_t{1} << p;
        }
    }
    for (const auto& [file, mask] : masks) {
        const std::string b = bytes(file.first, file.second);
        t.files.push_back({file.first, b.size(), sha256_hex(b), mask});
    }
    return t;
}

inline void write_file(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << content;
}

inline std::string read_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// The files as a folder, a patch archive and a disc image.
inline void make_folder(const fs::path& dir, const Files& files) {
    for (const auto& [name, variant] : files) {
        write_file(dir / name, bytes(name, variant));
    }
}
inline void make_zip(const fs::path& file, const Files& files) {
    std::vector<ZipItem> items{{"README.TXT", bytes_of("made-up"), {}}, {"ORION2.EXE", bytes_of("made-up"), {}}};
    for (const auto& [name, variant] : files) {
        items.push_back({name, bytes_of(bytes(name, variant)), {}});
    }
    write_bytes(file, build_zip(items));
}
inline void make_image(const fs::path& file, const Files& files) {
    std::vector<DiscFile> on_disc;
    for (const auto& [name, variant] : files) {
        on_disc.push_back({name, bytes_of(bytes(name, variant))});
    }
    write_bytes(file, build_iso(on_disc));
}

// Every file below a folder with its content (an import must not change a source, nor the old data when it fails).
inline std::map<std::string, std::string> contents(const fs::path& dir) {
    std::map<std::string, std::string> out;
    for (const auto& e : fs::recursive_directory_iterator(dir)) {
        if (e.is_regular_file()) {
            out[fs::relative(e.path(), dir).generic_string()] = read_file(e.path());
        }
    }
    return out;
}

// The archives of a data folder as they should be.
inline std::map<std::string, std::string> expected(const Files& files) {
    std::map<std::string, std::string> out;
    for (const auto& [name, variant] : files) {
        out[name] = bytes(name, variant);
    }
    return out;
}
inline std::map<std::string, std::string> archives(const fs::path& dir) {
    std::map<std::string, std::string> out = contents(dir);
    std::erase_if(out, [](const auto& f) { return !f.first.ends_with(".LBX"); });
    return out;
}

inline fs::path scratch(const std::string& name) {
    const fs::path root = unique_root("moo2-older-" + name);
    fs::remove_all(root);
    fs::create_directories(root / "scratch");
    return root;
}

}  // namespace openmoo2::test::older
