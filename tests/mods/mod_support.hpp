// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Mods for the tests, made here in memory or in a folder of the test.
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../formats/synthetic_zip.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/mods/mod.hpp"

namespace openmoo2::test {

using ModFiles = std::vector<std::pair<std::string, std::string>>;  // name and content

inline const content::GameRules& shipped_rules() {
    static const content::GameRules rules = [] {
        auto read = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        return read ? std::move(*read) : content::GameRules{};
    }();
    return rules;
}
inline const sim::RuleLimits& shipped_limits() {
    static const sim::RuleLimits limits = content::rule_limits(*shipped_rules().numbers);
    return limits;
}

// mod.json of `id` with `more` behind the head ("\"after\": [...]"), a title and the numbers `set`.
inline ModFiles mod_files(const std::string& id, const std::string& set, const std::string& more = {},
                          const std::string& version = "1.0.0", const std::string& head = {}) {
    return {{"mod.json", std::format(R"({{"format": "openmoo2-mod", "format_version": "1.0", "package": {{"id": "{}",
"version": "{}", "title": "title", "authors": [{{"name": "Test"}}], "licence": "CC0-1.0",
"languages": ["en", "de"], "default_language": "en"{}}}{}}})",
                                     id, version, head.empty() ? "" : ", " + head, more.empty() ? "" : ", " + more)},
            {"text/en.json", std::format(R"({{"title": "Title of {}"}})", id)},
            {"text/de.json", std::format(R"({{"title": "Titel von {}"}})", id)},
            {"rules/numbers.json", std::format(R"({{"set": {{{}}}}})", set)}};
}

// `packed`: the sounds as an ordinary zip program writes them, not as `mod pack` does.
inline std::vector<std::uint8_t> mod_bytes(const ModFiles& files, bool packed = false) {
    std::vector<ZipItem> items;
    for (const auto& [name, text] : files) {
        items.push_back({.name = name, .data = {text.begin(), text.end()}});
        if (packed && name.ends_with(".wav")) {
            items.back().deflated = packed_plainly(items.back().data);
        }
    }
    return build_zip(items);
}

// `whole`: as `mod check` reads it for an author.
inline mods::ReadMod read_mod(const ModFiles& files, bool whole = false) {
    const auto archive = package::Archive::read_bytes(mods::mod_format(), mod_bytes(files), "test");
    if (!archive) {
        mods::ReadMod out;
        out.problems.push_back(archive.error());
        return out;
    }
    return mods::read_mod(**archive, *shipped_rules().numbers, shipped_limits(), whole);
}

// Writes a mod as one file.
inline void write_mod(const std::filesystem::path& path, const ModFiles& files, bool packed = false) {
    std::filesystem::create_directories(path.parent_path());
    const auto bytes = mod_bytes(files, packed);
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

}  // namespace openmoo2::test
