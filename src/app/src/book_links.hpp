// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Links in the texts of the encyclopedia (#2816, docs/design/encyclopedia.md "Links in the text"): the names of other
// pages in a text, the marks our own sentences have, and the sentences for what no text names.
#include <cstddef>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/ui/encyclopedia_book.hpp"

namespace openmoo2::app {

// A sentence that names pages: "before A, B and C after". With an empty `before` it is never said: only the pages the
// text names are linked.
struct LinkSentence {
    std::string before{};  // font codes
    std::string after{};
    std::vector<std::size_t> pages{};
    std::vector<std::string> notes{};  // behind the name of each page, in brackets; none or as many as pages
    std::vector<std::string> words{};  // what this text calls its page, though another one has that name
};

// Words that lead to a rule page of ours, each of them where the text names it. Without that page they stay words.
struct LinkWords {
    std::string rule{};                // its BookPage::id
    std::vector<std::string> words{};  // font codes
};

// Fills BookPage::links of a finished book. `hidden` = pages nobody may be led to; `and_word` = the word before the
// last name of a list, with its blanks, in font codes.
class BookLinker {
public:
    BookLinker(ui::Book& book, DataLanguage data, std::function<bool(std::size_t page)> hidden, std::string and_word);

    // Resolves the marks of page `at`, links the pages of `sentences` where the text names them, adds the sentences
    // whose pages it does not all name, links the `words`, then every other name in the text.
    void page(std::size_t at, std::span<const LinkSentence> sentences, std::span<const LinkWords> words = {});

private:
    // A text without the codes of the data, and where each of its letters stands.
    struct Plain {
        std::string letters{};
        std::vector<std::size_t> at{};
    };
    [[nodiscard]] static Plain plain(std::string_view text);
    [[nodiscard]] bool letter(char c) const noexcept;
    void marks(ui::BookPage& page) const;
    [[nodiscard]] static bool linked(const ui::BookPage& page, std::size_t to);
    static bool add(ui::BookPage& page, ui::BookLink link);  // false = the place is taken
    bool place(ui::BookPage& page, std::size_t to, std::string_view words) const;
    bool name(ui::BookPage& page, std::size_t to) const;
    void names(ui::BookPage& page, std::size_t at, std::span<const LinkSentence> sentences) const;
    [[nodiscard]] std::size_t best(std::span<const std::size_t> pages, ui::BookArea area) const;

    ui::Book& book_;
    DataLanguage data_;
    std::function<bool(std::size_t)> hidden_;
    std::string and_;
    std::map<std::string, std::vector<std::size_t>, std::less<>> titles_{};  // of the areas whose names link themselves
    std::map<std::string, std::vector<std::string>, std::less<>> by_word_{};  // first word -> titles, the longest first
};

}  // namespace openmoo2::app
