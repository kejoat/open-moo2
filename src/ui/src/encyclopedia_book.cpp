// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The encyclopedia's pages: areas, search and the page of a help record.
#include "openmoo2/ui/encyclopedia_book.hpp"

#include <algorithm>
#include <tuple>
#include <utility>

#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/text_input.hpp"

namespace openmoo2::ui {

// The word for an area.
std::string_view book_area_word(BookArea area, Language language) noexcept {
    constexpr std::array<Bilingual, kBookAreaCount> kWords{{{"Technologies", "Technologien"},
                                                            {"Buildings", "Gebäude"},
                                                            {"Ship parts", "Schiffsteile"},
                                                            {"Planets", "Planeten"},
                                                            {"Races", "Völker"},
                                                            {"Race traits", "Volkseigenschaften"},
                                                            {"How to", "Anleitungen"},
                                                            {"Rules", "Regeln"}}};
    return kWords[static_cast<std::size_t>(area)].in(language);
}

// Areas listed in alphabetical order.
bool book_area_sorted(BookArea area) noexcept {
    return area == BookArea::technologies || area == BookArea::buildings || area == BookArea::ship_parts;
}

// The pages of an area.
std::vector<std::size_t> Book::in_area(BookArea area, BookHide hide) const {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < pages.size(); ++i) {
        if (pages[i].area == area && !book_hidden(pages[i].state, hide)) {
            out.push_back(i);
        }
    }
    if (book_area_sorted(area)) {
        std::ranges::stable_sort(out, {}, [this](std::size_t i) {  // as unsigned: a page in no group comes last
            return std::pair{static_cast<unsigned>(pages[i].group), fold_for_search(pages[i].key, false)};
        });
    }
    return out;
}

// Pages whose name matches the words, names that begin with them first.
std::vector<std::size_t> Book::matches(std::string_view query, BookHide hide) const {
    std::vector<std::pair<std::tuple<int, std::string, int>, std::size_t>> found;
    for (std::size_t i = 0; i < pages.size(); ++i) {
        if (book_hidden(pages[i].state, hide) ||
            (!text_matches(pages[i].key, query) && !text_matches(pages[i].also, query))) {
            continue;
        }
        const bool first = text_starts_with(pages[i].key, query) || text_starts_with(pages[i].also, query);
        found.push_back({{first ? 0 : 1, fold_for_search(pages[i].key, false), static_cast<int>(pages[i].area)}, i});
    }
    std::ranges::sort(found);
    std::vector<std::size_t> out;
    out.reserve(found.size());
    for (const auto& f : found) {
        out.push_back(f.second);
    }
    return out;
}

// The page of a help record.
std::optional<std::size_t> Book::page_of_record(std::uint16_t record) const noexcept {
    for (std::size_t i = 0; record != 0 && i < pages.size(); ++i) {
        if (pages[i].record == record) {
            return i;
        }
    }
    return std::nullopt;
}

}  // namespace openmoo2::ui
