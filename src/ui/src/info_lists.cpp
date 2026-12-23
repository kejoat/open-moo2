// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The paged lists and the long texts of the turn summary and the reference page (docs/re/info-screen.md).
#include <algorithm>
#include <numeric>

#include "info_draw.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"

namespace openmoo2::ui::info {

// True when a point is on the picture drawn at `corner`.
bool sprite_hit(const InfoSprite& sprite, render::Point corner, render::Point at) {
    return sprite && render::Rect{corner.x, corner.y, sprite->size.w, sprite->size.h}.contains(at);
}

// Fills pages from the top; each entry gets its page and row.
void place_entries(std::vector<InfoListEntry>& entries, std::int32_t top, std::int32_t bottom, std::int32_t gap) {
    std::size_t page = 0;
    std::int32_t y = top;
    for (InfoListEntry& entry : entries) {
        if (y > top && y + entry.height + gap > bottom) {
            ++page;
            y = top;
        }
        entry.page = page;
        entry.y = y;
        y += entry.height + gap;
    }
    OPENMOO2_LOG_TRACE("ui", "list placed: {} entries, last page {}", entries.size(), page);
}

// The entry of this page under a point, -1 if none.
int list_entry_at(const std::vector<InfoListEntry>& entries, std::size_t page, std::int32_t x, std::int32_t width,
                  render::Point at) {
    for (std::size_t k = 0; k < entries.size(); ++k) {
        const InfoListEntry& entry = entries[k];
        if (entry.page == page && render::Rect{x, entry.y, width + 1, entry.height}.contains(at)) {
            return static_cast<int>(k);
        }
    }
    return -1;
}

// Number of pages, at least one.
std::size_t page_count(const std::vector<InfoListEntry>& entries) {
    return entries.empty() ? 1 : entries.back().page + 1;
}

// The two arrows, lit when there is a page that way.
void draw_arrows(Surface& surface, const InfoArt& art, render::Point up, render::Point down, std::size_t page,
                 std::size_t pages) {
    draw(surface, page > 0 ? art.arrow_buttons[0] : art.arrows[0], up);
    draw(surface, page + 1 < pages ? art.arrow_buttons[1] : art.arrows[1], down);
}

namespace {

// The lines of a paragraph as plain texts (with the blanks at their ends).
// A paragraph's lines as plain texts.
struct Lines {
    std::vector<std::string> texts{};
    std::vector<bool> hyphenated{};
    std::int32_t pitch = 0;
    std::int32_t height = 0;
};

Lines lines_of(const render::FontSet& fonts, const render::TextStyle& style, std::string_view text,
               std::int32_t width) {
    render::ParagraphStyle paragraph;
    paragraph.font = style.font;
    paragraph.outline_style = 0;
    const render::ParagraphLayout layout = render::layout_paragraph(fonts, paragraph, text, width);
    Lines out{.texts = {}, .hyphenated = {}, .pitch = layout.pitch, .height = layout.height()};
    for (const render::ParagraphLine& row : layout.lines) {
        std::string words;
        for (const render::ParagraphRun& run : row.runs) {
            words += run.text;
        }
        out.texts.push_back(std::move(words));
        out.hyphenated.push_back(row.hyphenated);
    }
    return out;
}

// How far every character of a line moves to the right until the line is `surplus` pixels wider. The original gives
// one pixel at a time, in rounds over the line: rounds that widen the blanks and rounds that widen every character, in
// a pattern that depends on how many blanks the line has; after three rounds of the second kind only blanks grow.
// How far each character moves so a line fills the width.
std::vector<std::int32_t> spread(std::string_view words, std::int32_t surplus) {
    std::vector<std::int32_t> shift(words.size(), 0);
    const auto blanks = static_cast<std::size_t>(std::ranges::count(words, ' '));
    const std::size_t first = words.find_first_not_of(' ');
    if (first == std::string_view::npos) {
        return shift;
    }
    // Per round: true = every character, false = the blanks.
    static constexpr std::array<bool, 3> kManyBlanks{false, true, false};
    static constexpr std::array<bool, 5> kSomeBlanks{false, false, false, true, false};
    static constexpr std::array<bool, 7> kFewBlanks{false, false, false, false, true, false, true};
    std::span<const bool> rounds = kFewBlanks;
    if (blanks == 0 || blanks > words.size() / 4) {
        rounds = kManyBlanks;
    } else if (blanks > words.size() / 8) {
        rounds = kSomeBlanks;
    }
    const bool can_grow = words.find(' ', first) != std::string_view::npos;
    int wide_rounds = 0;
    for (std::size_t round = 0; surplus > 0; round = (round + 1) % rounds.size()) {
        bool all = rounds[round];
        if (all && ++wide_rounds > 3) {
            all = false;
            if (!can_grow) {
                break;
            }
        }
        for (std::size_t c = first + 1; c < words.size() && surplus > 0; ++c) {
            if (all || words[c] == ' ') {
                ++shift[c];
                --surplus;
            }
        }
    }
    std::partial_sum(shift.begin(), shift.end(), shift.begin());
    return shift;
}

}  // namespace

// A title centred in the width and around `at`.
void print_block(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, render::Point at,
                 std::int32_t width, std::string_view text) {
    const Lines lines = lines_of(fonts, style, text, width);
    std::int32_t y = at.y - (lines.height + 1) / 2;
    for (std::string words : lines.texts) {
        words.erase(words.find_last_not_of(' ') + 1);
        print_centred(surface, fonts, style, at.x + width / 2, y, words);
        y += lines.pitch;
    }
}

// A text with justified lines as the original spreads them.
void print_justified(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, render::Point at,
                     std::int32_t width, std::string_view text) {
    std::int32_t y = at.y;
    for (std::size_t from = 0; from <= text.size();) {  // a line feed ends a paragraph
        const std::size_t to = std::min(text.find_first_of("\r\n", from), text.size());
        const Lines lines = lines_of(fonts, style, text.substr(from, to - from), width);
        for (std::size_t k = 0; k < lines.texts.size(); ++k) {
            const std::string_view words = lines.texts[k];
            // The last line of a paragraph keeps its natural width; the others end one pixel past the width, or at it
            // when a word was broken with a hyphen.
            const std::int32_t natural = render::text_width(fonts, style, words) - fonts.faces[style.font].hspace;
            const std::int32_t end = lines.hyphenated[k] ? width : width + 1;
            const std::vector<std::int32_t> shift = spread(words, k + 1 < lines.texts.size() ? end - natural : 0);
            std::int32_t x = at.x;
            for (std::size_t c = 0; c < words.size(); ++c) {
                const std::string_view glyph = words.substr(c, 1);
                print(surface, fonts, style, {x + shift[c], y}, glyph);
                x += render::text_width(fonts, style, glyph);
            }
            y += lines.pitch;
        }
        from = to + 1;
    }
}

}  // namespace openmoo2::ui::info
