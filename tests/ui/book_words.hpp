// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Links in the text of a made-up page of the encyclopedia (#2816).
#include <cstddef>
#include <string_view>

#include "openmoo2/ui/encyclopedia_book.hpp"

namespace openmoo2::test {

// Adds words to the text of a page that lead to page `to`.
inline void add_link(ui::BookPage& page, std::string_view words, std::size_t to) {
    if (!page.text.empty()) {
        page.text += ' ';
    }
    page.links.push_back({.page = to, .at = page.text.size(), .size = words.size()});
    page.text += words;
}

}  // namespace openmoo2::test
