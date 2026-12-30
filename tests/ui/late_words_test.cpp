// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The older text tables of an edition's other languages (#2504): what they lack has our own words, so the map opens in
// every language of the data. Made-up tables, no game data.
#include "../../src/ui/src/late_words.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../formats/lbx_builder.hpp"
#include "../formats/text_builder.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/data_language.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/map_values.hpp"

using namespace openmoo2;

namespace {

// A folder with the two text tables of one language; its H strings are "text 0", "text 1" and so on.
std::filesystem::path data_with(const std::string& name, DataLanguage language, std::size_t strings) {
    const auto dir = test::unique_root(name);
    std::filesystem::create_directories(dir);
    std::string packed;
    for (std::size_t n = 0; n < strings; ++n) {
        packed += "text " + std::to_string(n);
        packed.push_back('\0');
    }
    const auto archive = test::make_lbx({test::make_table(1, static_cast<std::uint16_t>(packed.size()), packed)});
    const content::LanguageFiles& own = content::language_files(language);
    for (const auto file : {own.e_strings, own.h_strings}) {
        std::ofstream(dir / file, std::ios::binary)
            .write(reinterpret_cast<const char*>(archive.data()), static_cast<std::streamsize>(archive.size()));
    }
    return dir;
}

}  // namespace

TEST_CASE("late words: an older table is filled up in every language, a whole or a damaged one stays (#2504)",
          "[ui][language]") {
    for (std::size_t n = 0; n < kDataLanguages; ++n) {
        const auto language = static_cast<DataLanguage>(n);
        INFO(data_language_word(language).code);
        for (const std::size_t size : {std::size_t{390}, std::size_t{393}}) {
            std::vector<std::string> strings(size, "x");
            CHECK(ui::add_late_words(strings, language) == ui::kAllHStrings - size);
            REQUIRE(strings.size() == ui::kAllHStrings);
            CHECK(std::ranges::all_of(strings.begin(), strings.begin() + static_cast<std::ptrdiff_t>(size),
                                      [](const std::string& s) { return s == "x"; }));
            std::set<std::string> words;
            for (std::size_t late = 392; late < ui::kAllHStrings; ++late) {
                CHECK_FALSE(strings[late].empty());
                CHECK(std::ranges::all_of(strings[late], [](char c) { return c >= ' ' && c <= 'z'; }));
                words.insert(strings[late]);
            }
            CHECK(words.size() == 5);
        }
        for (const std::size_t size : {std::size_t{397}, std::size_t{400}, std::size_t{389}, std::size_t{0}}) {
            std::vector<std::string> strings(size, "x");
            CHECK(ui::add_late_words(strings, language) == 0);
            CHECK(strings == std::vector<std::string>(size, "x"));
        }
    }
}

TEST_CASE("late words: the map has its words in every language of the data (#2504)", "[ui][language][galaxy]") {
    for (std::size_t n = 0; n < kDataLanguages; ++n) {
        const auto language = static_cast<DataLanguage>(n);
        const std::string code{data_language_word(language).code};
        INFO(code);
        for (const std::size_t size : {std::size_t{390}, std::size_t{397}}) {
            CAPTURE(size);
            content::DataFiles files(data_with("late-words-" + code + std::to_string(size), language, size));
            REQUIRE(files.language() == language);
            ui::Assets assets(files);
            const auto words = ui::load_map_value_texts(assets);
            INFO((words ? std::string{} : words.error()));
            REQUIRE(words.has_value());
            CHECK(words->pending == "text 387");
            CHECK((words->no_target == "text 392") == (size == 397));
            CHECK_FALSE(words->no_target.empty());
        }
    }
}

TEST_CASE("late words: a damaged table is still named (#2504)", "[ui][language][galaxy]") {
    content::DataFiles files(data_with("late-words-damaged", DataLanguage::english, 300));
    ui::Assets assets(files);
    const auto words = ui::load_map_value_texts(assets);
    REQUIRE_FALSE(words.has_value());
    CHECK(words.error().find("300 strings") != std::string::npos);
}
