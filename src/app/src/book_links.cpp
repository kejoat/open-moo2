// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "book_links.hpp"

#include <algorithm>
#include <charconv>
#include <optional>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"

namespace openmoo2::app {
namespace {

constexpr char kColourCode = 27;
constexpr char kAlignCode = 26;

// Small letters for a comparison; the letters beyond A to Z have to be the same.
std::string small(std::string_view text) {
    std::string out{text};
    std::ranges::transform(out, out.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return out;
}

std::string_view first_word(std::string_view text) {
    return text.substr(0, text.find(' '));
}

}  // namespace

BookLinker::BookLinker(ui::Book& book, DataLanguage data, std::function<bool(std::size_t page)> hidden,
                       std::string and_word)
    : book_(book), data_(data), hidden_(std::move(hidden)), and_(std::move(and_word)) {
    for (std::size_t i = 0; i < book_.pages.size(); ++i) {
        const ui::BookPage& p = book_.pages[i];
        if (p.area == ui::BookArea::technologies || p.area == ui::BookArea::buildings ||
            p.area == ui::BookArea::ship_parts || p.area == ui::BookArea::races) {
            if (std::string title = plain(p.name).letters; title.size() > 2) {
                titles_[std::move(title)].push_back(i);
            }
        }
    }
    for (const auto& [title, pages] : titles_) {
        by_word_[std::string{first_word(title)}].push_back(title);
    }
    for (auto& [word, titles] : by_word_) {
        std::ranges::sort(titles, std::greater{}, &std::string::size);
    }
}

BookLinker::Plain BookLinker::plain(std::string_view text) {
    Plain out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == kColourCode || c == kAlignCode) {
            ++i;  // the digit belongs to it
        } else if (static_cast<unsigned char>(c) >= ' ' || c == '\n' || c == '\r') {
            out.letters += static_cast<unsigned char>(c) >= ' ' ? c : ' ';
            out.at.push_back(i);
        }
    }
    return out;
}

// A code of the fonts that belongs to a word: some languages keep letters on the codes of signs.
bool BookLinker::letter(char c) const noexcept {
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        static_cast<unsigned char>(c) > 126) {
        return true;
    }
    if (c == ' ') {
        return false;
    }
    const std::string shown = render::font_text_to_utf8({&c, 1}, data_);
    return !shown.empty() && static_cast<unsigned char>(shown.front()) >= 0x80;
}

bool BookLinker::linked(const ui::BookPage& page, std::size_t to) {
    return std::ranges::any_of(page.links, [to](const ui::BookLink& link) { return link.page == to; });
}

// Keeps the order of the text; a place that is taken already stays with its link.
bool BookLinker::add(ui::BookPage& page, ui::BookLink link) {
    const auto after = std::ranges::find_if(page.links, [&](const ui::BookLink& l) { return l.at + l.size > link.at; });
    if (after != page.links.end() && link.at + link.size > after->at) {
        return false;
    }
    page.links.insert(after, link);
    return true;
}

// <r339>, <r339|words>, <rule:ID>, <rule:ID|words>
void BookLinker::marks(ui::BookPage& page) const {
    for (std::size_t at = 0; (at = page.text.find('<', at)) != std::string::npos;) {
        const std::string_view rest = std::string_view{page.text}.substr(at + 1);
        const std::size_t end = rest.find('>');
        if (end == std::string_view::npos) {
            return;
        }
        const std::string_view inside = rest.substr(0, end);
        const std::size_t bar = std::min(inside.find('|'), inside.size());
        const std::string_view target = inside.substr(0, bar);
        std::optional<std::size_t> to;
        bool mark = false;
        if (constexpr std::string_view kRule = "rule:"; target.starts_with(kRule)) {
            mark = true;
            const auto found = std::ranges::find(book_.pages, target.substr(kRule.size()), &ui::BookPage::id);
            if (found != book_.pages.end() && !found->id.empty()) {
                to = static_cast<std::size_t>(found - book_.pages.begin());
            }
        } else if (target.starts_with('r')) {
            std::uint16_t record = 0;
            const auto read = std::from_chars(target.data() + 1, target.data() + target.size(), record);
            mark = read.ec == std::errc{} && read.ptr == target.data() + target.size();
            to = mark ? book_.page_of_record(record) : std::nullopt;
        }
        if (!mark) {
            ++at;
            continue;
        }
        if (!to) {
            OPENMOO2_LOG_WARN("app", "encyclopedia: a sentence leads to {}, which has no page", target);
        }
        const std::string words = bar < inside.size() ? std::string{inside.substr(bar + 1)}
                                  : to                ? book_.pages[*to].name
                                                      : std::string{};
        page.text.replace(at, end + 2, words);
        if (to && !hidden_(*to) && &book_.pages[*to] != &page) {
            add(page, {.page = *to, .at = at, .size = words.size()});
        }
        at += words.size();
    }
}

// Links the first free place where the text has these words, in small or capital letters, with or without the blanks:
// the data writes "autofire" and "Auto Fire".
bool BookLinker::place(ui::BookPage& page, std::size_t to, std::string_view words) const {
    const auto without_blanks = [](std::string_view text) {
        std::string out = small(plain(text).letters);
        std::erase(out, ' ');
        return out;
    };
    const std::string wanted = without_blanks(words);
    if (wanted.empty() || wanted == without_blanks(page.name)) {
        return false;
    }
    const Plain text = plain(page.text);
    std::vector<std::size_t> at_letter;
    for (std::size_t i = 0; i < text.letters.size(); ++i) {
        if (text.letters[i] != ' ') {
            at_letter.push_back(i);
        }
    }
    const std::string letters = without_blanks(page.text);
    for (std::size_t at = 0; (at = letters.find(wanted, at)) != std::string::npos; ++at) {
        const std::size_t first = at_letter.at(at);
        const std::size_t last = at_letter.at(at + wanted.size() - 1);
        const bool part = (first > 0 && letter(text.letters[first - 1])) ||
                          (last + 1 < text.letters.size() && letter(text.letters[last + 1]));
        if (!part && add(page, {.page = to, .at = text.at[first], .size = text.at[last] + 1 - text.at[first]})) {
            return true;
        }
    }
    return false;
}

// Links page `to` where the text names it by its title or another name.
bool BookLinker::name(ui::BookPage& page, std::size_t to) const {
    return linked(page, to) || place(page, to, book_.pages[to].name) ||
           std::ranges::any_of(book_.pages[to].named, [&](const std::string& other) { return place(page, to, other); });
}

// Of pages with the same title: one of the same area, else the technology before what it gives.
std::size_t BookLinker::best(std::span<const std::size_t> pages, ui::BookArea area) const {
    const auto same = std::ranges::find_if(pages, [&](std::size_t p) { return book_.pages[p].area == area; });
    return same != pages.end() ? *same : pages.front();
}

// Every title that stands in the text, the longest one at each place, each page once. A word that a sentence has taken
// for its own page leads to no other one, also when that page is hidden.
void BookLinker::names(ui::BookPage& page, std::size_t at, std::span<const LinkSentence> sentences) const {
    const auto taken = [&sentences](const std::string& title) {
        return std::ranges::any_of(sentences, [&title](const LinkSentence& s) {
            return std::ranges::any_of(s.words, [&title](const std::string& w) { return plain(w).letters == title; });
        });
    };
    const Plain text = plain(page.text);
    const std::string_view letters = text.letters;
    for (std::size_t i = 0; i < letters.size(); ++i) {
        if (!letter(letters[i]) || (i > 0 && letter(letters[i - 1]))) {
            continue;
        }
        // The first word of a title may hold a sign, so the shorter beginnings are looked up, too.
        for (std::size_t end = std::min(letters.find(' ', i), letters.size()); end > i; --end) {
            const auto found = by_word_.find(letters.substr(i, end - i));
            if (found == by_word_.end()) {
                continue;
            }
            const auto title = std::ranges::find_if(found->second, [&](const std::string& t) {
                return letters.substr(i).starts_with(t) &&
                       (i + t.size() == letters.size() || !letter(letters[i + t.size()]));
            });
            if (title == found->second.end()) {
                continue;
            }
            const std::size_t to = best(titles_.at(*title), page.area);
            const std::size_t last = i + title->size() - 1;
            if (to != at && *title != plain(page.name).letters && !hidden_(to) && !linked(page, to) && !taken(*title)) {
                add(page, {.page = to, .at = text.at[i], .size = text.at[last] + 1 - text.at[i]});
            }
            i = last;
            break;
        }
    }
}

void BookLinker::page(std::size_t at, std::span<const LinkSentence> sentences, std::span<const LinkWords> words) {
    ui::BookPage& page = book_.pages[at];
    marks(page);
    std::string more;
    std::vector<ui::BookLink> in_more;
    for (const LinkSentence& s : sentences) {
        std::vector<std::size_t> pages;
        std::vector<std::string> notes;
        for (std::size_t i = 0; i < s.pages.size(); ++i) {
            if (!hidden_(s.pages[i])) {
                pages.push_back(s.pages[i]);
                notes.push_back(i < s.notes.size() && !s.notes[i].empty() ? " (" + s.notes[i] + ")" : std::string{});
            }
        }
        bool all = true;
        for (const std::size_t p : pages) {
            const bool named = name(page, p) || std::ranges::any_of(s.words, [&](const std::string& word) {
                                   return place(page, p, word);
                               });
            all = named && all;
        }
        if (all || s.before.empty()) {
            continue;
        }
        more += (more.empty() ? "" : " ") + s.before;
        for (std::size_t i = 0; i < pages.size(); ++i) {
            more += i == 0 ? "" : i + 1 < pages.size() ? ", " : and_;
            in_more.push_back({.page = pages[i], .at = more.size(), .size = book_.pages[pages[i]].name.size()});
            more += book_.pages[pages[i]].name + notes[i];
        }
        more += more.ends_with('.') && s.after.starts_with('.') ? s.after.substr(1) : s.after;  // "Comm.." (#2919)
    }
    for (const LinkWords& w : words) {
        const auto rule = std::ranges::find(book_.pages, w.rule, &ui::BookPage::id);
        if (w.rule.empty() || rule == book_.pages.end() || &*rule == &page) {
            continue;
        }
        for (const std::string& word : w.words) {
            place(page, static_cast<std::size_t>(rule - book_.pages.begin()), word);
        }
    }
    names(page, at, sentences);
    if (!more.empty()) {
        page.text += page.text.empty() ? "" : "\n\n";
        for (ui::BookLink& link : in_more) {
            link.at += page.text.size();
            page.links.push_back(link);
        }
        page.text += more;
    }
}

}  // namespace openmoo2::app
