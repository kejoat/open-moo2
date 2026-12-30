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
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../formats/lbx_builder.hpp"
#include "../formats/text_builder.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/data_language.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/help_window.hpp"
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
            for (std::size_t late = std::max(size, std::size_t{391}); late < ui::kAllHStrings; ++late) {
                CHECK_FALSE(strings[late].empty());
                CHECK(std::ranges::all_of(strings[late], [](char c) { return c >= ' ' && c <= 'z'; }));
                words.insert(strings[late]);
            }
            CHECK(words.size() == ui::kAllHStrings - std::max(size, std::size_t{391}));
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

namespace {

constexpr std::size_t kPage = 1403, kLink = 99, kText = 103;

// Help pages named "page 0", "page 1" and so on; `links` = pages that another one goes on.
std::string help_pages(std::size_t count, const std::vector<std::pair<std::size_t, std::size_t>>& links) {
    std::string out(count * kPage, '\0');
    for (std::size_t n = 0; n < count; ++n) {
        out.replace(n * kPage, 5, "page ");
        const std::string number = std::to_string(n);
        out.replace(n * kPage + 5, number.size(), number);
        out.replace(n * kPage + kText, number.size(), number);
    }
    for (const auto& [from, to] : links) {
        out[from * kPage + kLink] = static_cast<char>(to & 0xFFU);
        out[from * kPage + kLink + 1] = static_cast<char>(to >> 8U);
    }
    return out;
}

// The title of every page as the program reads it; "-" for a page that is not there.
std::vector<std::string> titles(const std::string& folder, const std::string& pages, std::size_t count) {
    const auto dir = data_with(folder, DataLanguage::english, 397);
    const auto archive = test::make_lbx({test::make_table(static_cast<std::uint16_t>(count), kPage, pages)});
    std::ofstream(dir / "HELP.LBX", std::ios::binary)
        .write(reinterpret_cast<const char*>(archive.data()), static_cast<std::streamsize>(archive.size()));
    content::DataFiles files(dir);
    ui::Assets assets(files);
    std::vector<std::string> out;
    for (std::size_t n = 0; n < 707; ++n) {
        const auto page = assets.help_record(n);
        out.push_back(page ? page->title : "-");
        const auto window = ui::load_help_pages(assets, n);
        CHECK(window.has_value() == page.has_value());
        if (window && page) {
            CHECK(window->front().title == page->title);  // the help box reads the pages itself
            CHECK(window->size() == (page->next == 0 ? 1U : 2U));
        }
    }
    return out;
}

}  // namespace

TEST_CASE("late words: an older help has its pages at the numbers of the whole one (#2504)", "[ui][language][help]") {
    const auto old = titles("late-help-old", help_pages(704, {{252, 251}, {477, 481}, {617, 618}}), 704);
    CHECK(old[440] == "page 440");
    CHECK(old[441] == "Initiative of Ships");
    CHECK(old[442] == "page 441");
    CHECK(old[704] == "page 703");
    CHECK(old[705] == "-");
    // The Italian one: a page too many at 603, one missing at 687.
    const auto extra = titles("late-help-extra", help_pages(704, {{252, 251}, {477, 481}, {618, 619}}), 704);
    CHECK(extra[441] == "Initiative of Ships");
    CHECK(extra[603] == "page 602");
    CHECK(extra[604] == "page 604");
    CHECK(extra[686] == "page 686");
    CHECK(extra[687] == "Annulla");
    CHECK(extra[688] == "page 687");
    CHECK(extra[704] == "page 703");
    CHECK(std::ranges::find(extra, "page 603") == extra.end());
    // A whole one, and one of another length, stay as they are.
    const auto whole = titles("late-help-whole", help_pages(707, {}), 707);
    const auto other = titles("late-help-other", help_pages(703, {}), 703);
    for (std::size_t n = 0; n < 707; ++n) {
        CHECK(whole[n] == "page " + std::to_string(n));
        CHECK(other[n] == (n < 703 ? "page " + std::to_string(n) : "-"));
    }
}

TEST_CASE("late words: the links between the pages of an older help move with them (#2504)", "[ui][language][help]") {
    const std::string pages = help_pages(704, {{252, 251}, {477, 481}, {617, 618}});
    const auto entry = test::make_table(704, kPage, pages);
    const auto filled = ui::filled_help(entry, DataLanguage::german);
    REQUIRE(filled.size() == 4 + ui::kFilledHelpPages * kPage);
    const auto link = [&filled](std::size_t page) {
        const std::size_t at = 4 + page * kPage + kLink;
        return static_cast<std::size_t>(filled[at]) + (static_cast<std::size_t>(filled[at + 1]) << 8U);
    };
    CHECK(link(252) == 251);
    CHECK(link(477) == 0);
    CHECK(link(478) == 482);
    CHECK(link(618) == 619);
    // Not a help of that size, or one that only says so: nothing is touched, nothing read behind its end.
    CHECK(ui::filled_help({}, DataLanguage::german).empty());
    CHECK(ui::filled_help(std::span{entry}.first(entry.size() - 1), DataLanguage::german).empty());
    CHECK(ui::filled_help(test::make_table(704, 20, ""), DataLanguage::german).empty());
    CHECK(ui::filled_help(filled, DataLanguage::german).empty());
}
