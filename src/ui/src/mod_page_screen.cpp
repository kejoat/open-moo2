// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The page of a mod: its rows, the window round them (mod_page_screen.hpp).
#include "openmoo2/ui/mod_page_screen.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <span>
#include <utility>

#include "book_look.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/book_buttons.hpp"
#include "openmoo2/ui/titled_box.hpp"

namespace openmoo2::ui {
namespace {

// Sizes of the window. Lines longer than that are hard to follow, and a table would have holes.
constexpr std::int32_t kMargin = 8, kPanelTop = 4;
constexpr std::int32_t kMostPanel = 760;
constexpr std::int32_t kInset = 14;  // from the edge of the dark field to what is read, the same on all sides
constexpr std::int32_t kRule = 3;    // the line of the frame below the first line

// Distances in a table and beside a bar.
constexpr std::int32_t kLeastGap = 8, kMostGap = 36;
constexpr std::int32_t kBarGap = 12;
constexpr std::int32_t kMostBar = 280;
constexpr std::int32_t kMostWords = 55;  // percent of the width that the words before bars may take
constexpr std::int32_t kBarHeight = 8;
constexpr std::int32_t kBarDown = 2;
constexpr std::string_view kUnknown = "-";

// Buttons of a page stand side by side as long as they have room.
constexpr std::int32_t kButtonAround = 28, kLeastButton = 72, kMostButton = 300, kButtonGap = 10;
constexpr formats::Vga6 kChosenEdge{37, 63, 29};

constexpr TextLook kTitle{
    .font = 4, .shade = {30, 30, 33}, .body = {49, 49, 51}, .outline = 1, .outline_colour = {9, 9, 11}};
// The ground of a bar, its green and the warm colour below 0.
constexpr formats::Vga6 kBarGround{1, 14, 1}, kBarGreen{25, 42, 19}, kBarBelow{44, 24, 12}, kBarZero{41, 41, 43};

// How many bytes of the text fit into so many pixels with `behind` after them, whole letters only. Found by doubling
// and halving: a word of a mod can have a thousand letters, and the window is laid out anew at every step of a resize.
std::size_t fitting(std::string_view text, std::string_view behind, const TextLook& look, std::int32_t width,
                    const LookWidth& measure) {
    const auto whole = [text](std::size_t at) {  // the start of the letter that `at` stands in
        while (at > 0 && at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0U) == 0x80U) {
            --at;
        }
        return std::min(at, text.size());
    };
    const auto fits = [&](std::size_t at) {
        return measure(look, std::string{text.substr(0, at)}.append(behind)) <= width;
    };
    constexpr std::size_t kFirst = 16;
    std::size_t most = kFirst;
    while (most < text.size() && fits(whole(most))) {
        most *= 2;
    }
    std::size_t low = 0, high = std::min(most, text.size());  // the answer lies between them, both ends included
    while (low < high) {
        const std::size_t middle = low + (high - low + 1) / 2;
        if (fits(whole(middle))) {
            low = middle;
        } else {
            high = middle - 1;
        }
    }
    return whole(low);
}

// Cuts a text for so many pixels; dots say that it goes on.
std::string fitted(std::string text, const TextLook& look, std::int32_t width, const LookWidth& measure) {
    if (measure(look, text) <= width) {
        return text;
    }
    return text.substr(0, fitting(text, "...", look, width, measure)) + "...";
}

// A piece of text in a room; what is cut keeps all of it for the hint at the pointer.
ModPageRow::Piece in_room(ModPageRow::Piece piece, const TextLook& look, std::int32_t width, const LookWidth& measure) {
    std::string shown = fitted(piece.text, look, width, measure);
    if (shown != piece.text) {
        piece.whole = std::exchange(piece.text, std::move(shown));
        piece.width = measure(look, piece.text);
    }
    return piece;
}

// Whether the two words belong together: a number and its unit, "25 BC".
bool number_and_unit(std::string_view number, std::string_view unit) {
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    const auto capital = [](char c) { return c >= 'A' && c <= 'Z'; };
    while (!unit.empty() && std::string_view{".,;:!?)"}.find(unit.back()) != std::string_view::npos) {
        unit.remove_suffix(1);
    }
    return !number.empty() && digit(number.back()) && unit.size() == 2 && std::ranges::all_of(unit, capital);
}

// The text in lines of this width; a word that is longer goes on in the next line, a number stays with its unit.
std::vector<std::string> lines_of(std::string_view text, const TextLook& look, std::int32_t width,
                                  const LookWidth& measure) {
    std::vector<std::string> out;
    std::string line;
    while (!text.empty()) {
        const std::size_t space = std::min(text.find(' '), text.size());
        std::string word{text.substr(0, space)};
        text.remove_prefix(std::min(space + 1, text.size()));
        if (word.empty()) {
            continue;
        }
        if (!line.empty() && measure(look, line + " " + word) <= width) {
            line += " " + word;
            continue;
        }
        if (const std::size_t last = line.rfind(' ');
            last != std::string::npos && number_and_unit(std::string_view{line}.substr(last + 1), word)) {
            word = line.substr(last + 1) + " " + word;
            line.resize(last);
        }
        if (!line.empty()) {
            out.push_back(std::exchange(line, {}));
        }
        std::string_view rest = word;  // of a word that no line can hold
        for (std::size_t at = fitting(rest, {}, look, width, measure); at > 0 && at < rest.size();
             at = fitting(rest, {}, look, width, measure)) {
            out.emplace_back(rest.substr(0, at));
            rest.remove_prefix(at);
        }
        line = std::string{rest};  // not even one letter has room: it stands there all the same
    }
    if (!line.empty()) {
        out.push_back(std::move(line));
    }
    return out;
}

// The same look in the small letters.
TextLook small_look(TextLook look) {
    constexpr std::size_t kSmallFont = 1;
    look.font = kSmallFont;
    return look;
}

// The same in the large ones; a heading has them already.
TextLook large_look(TextLook look) {
    constexpr std::size_t kLargeFont = 3;
    look.font = std::max(look.font, kLargeFont);
    return look;
}

// The columns of a table: how wide each is, where it begins and whether numbers stand in it.
struct Columns {
    bool fits = true;  // the numbers side by side
    std::vector<std::int32_t> width{}, x{};
    std::vector<bool> numbers{};
};
Columns columns_of(const ModPagePart& part, std::int32_t width, const LookWidth& measure) {
    const std::size_t count = part.columns.size();
    Columns out{.width = std::vector<std::int32_t>(count, 0),
                .x = std::vector<std::int32_t>(count, 0),
                .numbers = std::vector<bool>(count, false)};
    std::vector<std::int32_t> least(count, 0);  // what its numbers need: they are never cut
    std::vector<bool> words(count, false);
    for (std::size_t c = 0; c < count; ++c) {
        out.width[c] = measure(book_look::kLabel, part.columns[c]);
        for (const std::vector<ModPagePart::Cell>& row : part.rows) {
            if (c >= row.size() || row[c].text.empty()) {
                continue;
            }
            const std::int32_t w = measure(row[c].number ? book_look::kValue : book_look::kText, row[c].text);
            out.width[c] = std::max(out.width[c], w);
            if (row[c].number) {
                least[c] = std::max(least[c], w);
                out.numbers[c] = true;
            } else {
                words[c] = true;
            }
        }
        out.numbers[c] = out.numbers[c] && !words[c];
    }
    // Too wide together: the widest give way first, each down to what its numbers need.
    const auto sum = [&](std::int32_t most) {
        std::int32_t all = 0;
        for (std::size_t c = 0; c < count; ++c) {
            all += std::max(std::min(out.width[c], most), least[c]);
        }
        return all;
    };
    const auto gaps = static_cast<std::int32_t>(std::max<std::size_t>(count, 1) - 1);
    const std::int32_t room = width - gaps * kLeastGap;
    if (sum(0) > room) {  // not even the numbers alone: each column has the same share
        out.fits = false;
        for (std::int32_t& w : least) {
            w = std::min(w, std::max(room, 0) / static_cast<std::int32_t>(count));
        }
    }
    std::int32_t low = 0, high = width;
    while (low < high) {  // the largest width that lets all of them stand side by side
        const std::int32_t middle = low + (high - low + 1) / 2;
        if (sum(middle) <= room) {
            low = middle;
        } else {
            high = middle - 1;
        }
    }
    for (std::size_t c = 0; c < count; ++c) {
        out.width[c] = std::max(std::min(out.width[c], low), least[c]);
    }
    const std::int32_t gap = gaps == 0 ? 0 : std::clamp((width - sum(low)) / gaps, kLeastGap, kMostGap);
    std::int32_t at = 0;
    for (std::size_t c = 0; c < count; ++c) {
        out.x[c] = at;
        at += out.width[c] + gap;
    }
    return out;
}

using Row = ModPageRow;

void add_table(std::vector<Row>& out, const ModPagePart& part, std::int32_t width, const LookWidth& measure) {
    const LookWidth small = [&measure](const TextLook& look, std::string_view text) {
        return measure(small_look(look), text);
    };
    Columns at = columns_of(part, width, measure);
    const bool tight = !at.fits;
    const LookWidth& wide = tight ? small : measure;
    if (tight) {
        at = columns_of(part, width, small);
    }
    const auto piece = [&](std::size_t c, const std::string& text, const TextLook& look, bool right, bool value) {
        const bool whole = !value || wide(look, text) <= at.width[c];
        Row::Piece out_piece{
            .x = right ? at.x[c] + at.width[c] : at.x[c], .text = text, .right = right, .value = value};
        if (!whole) {  // a number is never cut in the middle
            out_piece.whole = std::exchange(out_piece.text, "...");
            out_piece.width = wide(look, out_piece.text);
            return out_piece;
        }
        return in_room(std::move(out_piece), look, at.width[c], wide);
    };
    Row head{.kind = Row::Kind::columns, .small = tight};
    for (std::size_t c = 0; c < part.columns.size(); ++c) {
        head.pieces.push_back(piece(c, part.columns[c], book_look::kLabel, at.numbers[c], false));
    }
    out.push_back(std::move(head));
    for (const std::vector<ModPagePart::Cell>& cells : part.rows) {
        Row row{.kind = Row::Kind::cells, .small = tight};
        for (std::size_t c = 0; c < std::min(cells.size(), part.columns.size()); ++c) {
            const ModPagePart::Cell& cell = cells[c];
            row.pieces.push_back(piece(c, cell.text, cell.number ? book_look::kValue : book_look::kText,
                                       at.numbers[c] || cell.number, cell.number));
        }
        out.push_back(std::move(row));
    }
}

// How a goal stands, behind the last line of its text or below it.
void add_state(std::vector<Row>& out, const ModPagePart& part, std::int32_t width, const LookWidth& measure) {
    const TextLook& look = part.pale ? book_look::kLabel : book_look::kValue;
    std::vector<std::string> lines = lines_of(part.state, look, width, measure);
    const bool any = !out.empty() && out.back().kind == Row::Kind::text && !out.back().pieces.empty();
    const std::int32_t behind = any ? measure(book_look::kText, out.back().pieces.back().text) + kLeastGap : 0;
    if (any && lines.size() == 1 && behind + measure(look, lines.front()) <= width) {
        out.back().pieces.push_back(
            {.x = behind, .text = std::move(lines.front()), .value = !part.pale, .pale = part.pale});
        return;
    }
    for (std::string& line : lines) {
        Row row{.kind = Row::Kind::text};
        row.pieces.push_back({.x = 0, .text = std::move(line), .value = !part.pale, .pale = part.pale});
        out.push_back(std::move(row));
    }
}

// Bars that follow each other have their words, numbers and beginnings below each other.
void add_bars(std::vector<Row>& out, std::span<const ModPagePart> bars, std::int32_t width, const LookWidth& measure) {
    const auto number = [](const ModPagePart& bar) {
        return bar.value ? std::format("{}", *bar.value) : std::string{kUnknown};
    };
    std::int32_t words = 0, numbers = 0;
    for (const ModPagePart& bar : bars) {
        words = std::max(words, measure(book_look::kText, bar.text));
        numbers = std::max(numbers, measure(book_look::kValue, number(bar)));
    }
    constexpr std::int32_t kLeastBar = 40;
    const std::int32_t usual = width * kMostWords / 100;
    const bool named = std::ranges::any_of(bars, &ModPagePart::named);
    const bool any_bar = !std::ranges::all_of(bars, &ModPagePart::plain);
    const std::int32_t rest = width - kBarGap - numbers - (any_bar ? kBarGap + kLeastBar : 0);
    words = std::min(words, named ? std::max(usual, rest) : usual);
    const std::int32_t right = words + kBarGap + numbers;
    const std::int32_t bar_x = right + kBarGap;
    const std::int32_t bar_width = std::clamp(width - bar_x, 0, kMostBar);
    // How much of its `most` a value is, never more than all of it, and the largest such part below 0.
    constexpr std::int64_t kWhole = 10'000;
    const auto part_of = [](const ModPagePart& bar) {
        return std::min(*bar.value < 0 ? -*bar.value : *bar.value, std::max<std::int64_t>(bar.most, 1));
    };
    std::int64_t below = 0;
    for (const ModPagePart& bar : bars) {
        if (bar.value && !bar.plain && *bar.value < 0) {
            below =
                std::max(below, std::max<std::int64_t>(part_of(bar) * kWhole / std::max<std::int64_t>(bar.most, 1), 1));
        }
    }
    const std::int32_t zero =
        below == 0 ? 0
                   : std::max(static_cast<std::int32_t>(bar_width * below / (kWhole + below)), std::min(2, bar_width));
    for (const ModPagePart& bar : bars) {
        Row row{.kind = Row::Kind::bar, .bar_x = bar_x, .bar_width = bar_width, .zero = zero};
        row.pieces.push_back(in_room({.x = 0, .text = bar.text}, book_look::kText, words, measure));
        row.pieces.push_back({.x = right, .text = number(bar), .right = true, .value = true});
        if (bar.value && !bar.plain) {
            const std::int64_t part = part_of(bar);
            row.below_zero = *bar.value < 0;
            const std::int32_t room = row.below_zero ? zero : bar_width - zero;
            row.full = std::min(
                static_cast<std::int32_t>(part * (bar_width - zero) / std::max<std::int64_t>(bar.most, 1)), room);
            row.full = part > 0 ? std::max(row.full, std::min(1, room)) : 0;  // a little is not nothing
        } else {
            row.bar_width = 0;  // not known: an empty bar would say 0; or its number is enough
            row.zero = bar.plain ? 0 : row.zero;
        }
        out.push_back(std::move(row));
    }
}

// Buttons that follow each other, in as few rows as they need.
void add_buttons(std::vector<Row>& out, const ModPage& page, std::size_t first, std::size_t end, std::int32_t width,
                 const LookWidth& measure) {
    std::int32_t x = 0;
    for (std::size_t i = first; i < end; ++i) {
        // The lettering of a button is wider than the text of a page.
        constexpr std::int32_t kCapitals = 130;  // percent
        const std::int32_t words = measure(book_look::kText, page.parts[i].text) * kCapitals / 100 + kButtonAround;
        const std::int32_t w = std::min(std::clamp(words, kLeastButton, kMostButton), width);
        if (i == first || x + w > width) {
            out.push_back({.kind = Row::Kind::buttons});
            out.push_back({.kind = Row::Kind::rest});
            x = 0;
        }
        out[out.size() - 2].buttons.push_back({.x = x, .width = w, .text = page.parts[i].text, .part = i});
        x += w + kButtonGap;
    }
}

}  // namespace

ModPageLayout mod_page_layout(render::Size canvas, bool large) noexcept {
    const std::int32_t pitch = mod_page_pitch(large);
    ModPageLayout l;
    const std::int32_t width = std::min(canvas.w - 2 * kMargin, kMostPanel);
    l.panel = {{(canvas.w - width) / 2, kPanelTop},
               {width - kMetalPanelSize.w, canvas.h - 2 * kPanelTop - kMetalPanelSize.h}};
    const render::Rect field = l.panel.list();
    const std::int32_t left = field.x + kInset;
    const std::int32_t right = field.x + field.w - kInset;
    l.whose = {left, field.y + 7};
    l.rule_y = l.whose.y + pitch + 4;
    const std::int32_t top = l.rule_y + kRule + kInset - 4;
    const std::int32_t bottom = field.y + field.h - kInset / 2;
    l.visible = static_cast<std::size_t>(std::max((bottom - top) / pitch, 1));
    const std::int32_t height = static_cast<std::int32_t>(l.visible) * pitch;
    l.bar = {right - kScrollBarWidth + kInset / 2, top, kScrollBarWidth, height};
    l.rows = {left, top, l.bar.x - kInset - left, height};
    const BookButtons buttons = book_buttons(l.panel);
    l.scripts = buttons.back;
    l.close = buttons.close;
    return l;
}

std::vector<ModPageRow> mod_page_rows(const ModPage& page, std::int32_t width, const LookWidth& measure) {
    std::vector<Row> out;
    if (page.large) {  // the same page, measured in the other letters
        ModPage usual = page;
        usual.large = false;
        out = mod_page_rows(usual, width, [&measure](const TextLook& look, std::string_view text) {
            return measure(large_look(look), text);
        });
        for (Row& row : out) {
            row.large = true;
        }
        return out;
    }
    const auto text = [&](std::string_view words, const TextLook& look, Row::Kind kind) {
        for (std::string& line : lines_of(words, look, width, measure)) {
            Row row{.kind = kind};
            row.pieces.push_back({.x = 0, .text = std::move(line)});
            out.push_back(std::move(row));
        }
    };
    if (!page.instead.empty()) {
        text(page.instead, book_look::kText, Row::Kind::text);
        return out;
    }
    for (std::size_t i = 0; i < page.parts.size();) {
        const ModPagePart& part = page.parts[i];
        if (!out.empty() && !part.follows) {
            out.push_back({});
        }
        std::size_t next = i + 1;
        switch (part.kind) {
            case ModPagePart::Kind::heading:
                text(part.text, kTitle, Row::Kind::heading);
                break;
            case ModPagePart::Kind::text:
                text(part.text, book_look::kText, Row::Kind::text);
                if (!part.state.empty()) {
                    add_state(out, part, width, measure);
                }
                break;
            case ModPagePart::Kind::table:
                if (!part.columns.empty()) {
                    add_table(out, part, width, measure);
                }
                break;
            case ModPagePart::Kind::bar:
                while (next < page.parts.size() && page.parts[next].kind == ModPagePart::Kind::bar) {
                    ++next;
                }
                add_bars(out, std::span{page.parts}.subspan(i, next - i), width, measure);
                break;
            case ModPagePart::Kind::button:
                while (next < page.parts.size() && page.parts[next].kind == ModPagePart::Kind::button) {
                    ++next;
                }
                add_buttons(out, page, i, next, width, measure);
                break;
        }
        i = next;
    }
    return out;
}

ModPageScreen::ModPageScreen(std::shared_ptr<const MetalArt> art, ModPage page, Language language,
                             std::function<Transition()> scripts)
    : art_(std::move(art)),
      page_(std::move(page)),
      language_(language),
      scripts_(std::move(scripts)),
      layout_(mod_page_layout(kScreenSize)),
      scroller_(layout_.bar, layout_.visible),
      buttons_({layout_.scripts, layout_.close}) {
    OPENMOO2_LOG_DEBUG("ui", "page of a mod: {} parts", page_.parts.size());
}

ModPageScreen::ModPageScreen(std::shared_ptr<const MetalArt> art, ModPage page, Language language, GoalsWindow goals)
    : ModPageScreen(std::move(art), std::move(page), language) {
    goals_ = std::move(goals);
    place_parts();
}

// The goals have one button, in the middle.
ButtonRow ModPageScreen::button_row() const {
    return goals_ ? ButtonRow{{book_buttons(layout_.panel).centre}} : ButtonRow{{layout_.scripts, layout_.close}};
}

Transition ModPageScreen::leave() const {
    return goals_ && goals_->then ? in_my_place(goals_->then()) : Transition::pop();
}

render::Size ModPageScreen::largest_canvas() const noexcept {
    constexpr render::Size kLargest{1720, 720};
    return kLargest;
}

void ModPageScreen::canvas_changed() {
    place_parts();
}

// Another size: the same row stays at the top.
void ModPageScreen::place_parts() {
    layout_ = mod_page_layout(frame_size(), page_.large);
    const std::size_t first = scroller_.first();
    buttons_ = button_row();
    scroller_ = ListScroller{layout_.bar, layout_.visible};
    scroller_.set_total(first + layout_.visible);
    scroller_.scroll_to(first);
    stale_ = true;
}

// Another language since the last look: the texts of the mod and of the program anew, from the same row on.
void ModPageScreen::look_at_language() {
    if (goals_ && page_.large != access_look().large_boxes) {  // the same page in the other letters
        page_.large = access_look().large_boxes;
        place_parts();
    }
    if (shown_language_ == language_) {
        return;
    }
    shown_language_ = language_;
    if (source_) {
        page_ = source_();
        held_.reset();  // the buttons of the page are new ones
        chosen_.reset();
    }
    stale_ = true;
}

std::int32_t ModPageScreen::scroll_list(std::int32_t lines) {
    const auto before = static_cast<std::int32_t>(scroller_.first());
    scroller_.scroll_by(lines);
    return static_cast<std::int32_t>(scroller_.first()) - before;
}

Transition ModPageScreen::press(std::size_t button) {
    return button == 0 && scripts_ ? scripts_() : leave();
}

Transition ModPageScreen::press_part(std::size_t part) {
    if (!hooks_.press || part >= page_.parts.size() || page_.parts[part].kind != ModPagePart::Kind::button) {
        return Transition::stay();
    }
    const ModPagePart pressed = page_.parts[part];
    chosen_.reset();  // the Enter that closes the note must not lead to the same press again
    return hooks_.press(pressed.button, pressed.number);
}

// The game can be another one when the window above is closed.
Transition ModPageScreen::tick() {
    if (auto page = hooks_.again ? hooks_.again() : std::nullopt) {
        page_ = std::move(*page);
        held_.reset();
        if (chosen_ && (*chosen_ >= page_.parts.size() || page_.parts[*chosen_].kind != ModPagePart::Kind::button)) {
            chosen_.reset();
        }
        stale_ = true;
    }
    return Transition::stay();
}

// The next button of the page for the keys; its row comes into view.
void ModPageScreen::choose_button(bool back) {
    chosen_ = next_mod_page_button(page_, chosen_, back);
    for (std::size_t r = 0; chosen_ && r < rows_.size(); ++r) {
        if (std::ranges::find(rows_[r].buttons, *chosen_, &ModPageRow::Button::part) != rows_[r].buttons.end()) {
            scroller_.show(r);
            scroller_.show(r + 1);
        }
    }
}

std::optional<std::size_t> ModPageScreen::part_at(render::Point at) const {
    const render::Rect& field = layout_.rows;
    if (stale_ ||
        !render::Rect{field.x, field.y, field.w, field.h + kModPageButtonHeight - kModPagePitch}.contains(at)) {
        return std::nullopt;
    }
    for (std::size_t v = 0; v < layout_.visible && scroller_.first() + v < rows_.size(); ++v) {
        const std::int32_t top = field.y + static_cast<std::int32_t>(v) * kModPagePitch;
        if (const auto part = mod_page_button_at(rows_[scroller_.first() + v], {at.x - field.x, at.y - top})) {
            return part;
        }
    }
    return std::nullopt;
}

// Tab goes from one button of the page to the next, Enter presses the chosen one. Arrows and pages move the text, M
// opens the list of the scripts, Escape and Enter close, and so does the key that has opened the page.
Transition ModPageScreen::key(const InputEvent& e) {
    const auto page = static_cast<std::int32_t>(layout_.visible) - 1;
    const auto all = static_cast<std::int32_t>(rows_.size());
    switch (e.key) {
        case Key::tab:
            choose_button(e.shift);
            break;
        case Key::enter:
            if (chosen_) {
                return e.repeat ? Transition::stay() : press_part(*chosen_);
            }
            return leave();
        case Key::escape:
            return leave();
        case Key::up:
            scroller_.scroll_by(-1);
            break;
        case Key::down:
            scroller_.scroll_by(1);
            break;
        case Key::page_up:
            scroller_.scroll_by(-page);
            break;
        case Key::page_down:
        case Key::space:
            scroller_.scroll_by(page);
            break;
        case Key::home:
            scroller_.scroll_by(-all);
            break;
        case Key::end:
            scroller_.scroll_by(all);
            break;
        case Key::character:
            if (e.character == (goals_ ? 'o' : 'x') && !e.repeat) {
                return leave();
            }
            if (e.character == 'm' && !goals_) {
                return press(0);
            }
            break;
        default:
            break;
    }
    return Transition::stay();
}

Transition ModPageScreen::handle(const InputEvent& e) {
    look_at_language();
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    if (held_) {  // the press belongs to a button of the page until it is let go
        if (e.type == InputEvent::Type::mouse_up && e.button == MouseButton::left) {
            const std::size_t part = *std::exchange(held_, std::nullopt);
            return part_at(e.pos) == part ? press_part(part) : Transition::stay();
        }
        return Transition::stay();
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(*clicked);
    }
    if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left && !button_held) {
        held_ = part_at(e.pos);
        if (held_) {
            chosen_.reset();
            return Transition::stay();
        }
    }
    if (button_held || buttons_.active() || scroller_.handle(e) || e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    // A right click leaves, and so does a click beside the window, as with the other dialogs.
    const bool leaves =
        e.button == MouseButton::right || (e.button == MouseButton::left && !layout_.panel.rect().contains(e.pos));
    return leaves ? leave() : Transition::stay();
}

ClickSound ModPageScreen::click_sound(render::Point at) const {
    if (buttons_.at(at) || part_at(at)) {
        return ClickSound::button;
    }
    return scroller_.scrolls() && scroller_.bar().contains(at) ? ClickSound::field : ClickSound::none;
}

ModPageRow::Piece text_in_room(std::string text, const TextLook& look, std::int32_t width, const LookWidth& measure) {
    return in_room({.text = std::move(text)}, look, width, measure);
}

std::string_view whole_text_at(const ModPageRow& row, render::Point at) noexcept {
    if (at.y < 0 || at.y >= mod_page_pitch(row.large)) {
        return {};
    }
    for (const Row::Piece& piece : row.pieces) {
        const std::int32_t left = piece.right ? piece.x - piece.width : piece.x;
        if (!piece.whole.empty() && at.x >= left && at.x < left + piece.width) {
            return piece.whole;
        }
    }
    return {};
}

std::string ModPageScreen::tooltip(render::Point at) const {
    const render::Rect& field = layout_.rows;
    if (stale_ || !field.contains(at)) {
        return {};
    }
    const std::int32_t pitch = mod_page_pitch(page_.large);
    const std::int32_t line = (at.y - field.y) / pitch;
    const std::size_t row = scroller_.first() + static_cast<std::size_t>(line);
    return row < rows_.size() ? std::string{whole_text_at(rows_[row], {at.x - field.x, at.y - field.y - line * pitch})}
                              : std::string{};
}

std::optional<std::size_t> mod_page_button_at(const ModPageRow& row, render::Point at) noexcept {
    for (const ModPageRow::Button& b : row.buttons) {
        if (render::Rect{b.x, 0, b.width, kModPageButtonHeight}.contains(at)) {
            return b.part;
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> next_mod_page_button(const ModPage& page, std::optional<std::size_t> from, bool back) {
    const std::size_t count = page.parts.size();
    for (std::size_t n = 1; n <= count; ++n) {
        const std::size_t start = from ? *from : back ? 0 : count - 1;
        const std::size_t at = back ? (start + count - n) % count : (start + n) % count;
        if (page.parts[at].kind == ModPagePart::Kind::button) {
            return at;
        }
    }
    return std::nullopt;
}

void draw_mod_page_row(NativePainter& painter, const ModPageRow& row, render::Point at, const ModPageButtons& buttons) {
    render::Framebuffer8& s = painter.surface().pixels();
    const std::int32_t more = (mod_page_pitch(row.large) - kModPagePitch) / 2;  // the middle of larger letters
    for (const ModPageRow::Button& b : row.buttons) {
        const render::Rect r{at.x + b.x, at.y, b.width, kModPageButtonHeight};
        if (buttons.art != nullptr) {
            draw_button(painter, *buttons.art, r, b.text, buttons.held == b.part, buttons.may_press);
        }
        if (buttons.chosen == b.part) {
            const std::uint8_t edge = painter.colour(kChosenEdge);
            s.fill_rect({r.x - 2, r.y - 2, r.w + 4, 1}, edge);
            s.fill_rect({r.x - 2, r.y + r.h + 1, r.w + 4, 1}, edge);
            s.fill_rect({r.x - 2, r.y - 2, 1, r.h + 4}, edge);
            s.fill_rect({r.x + r.w + 1, r.y - 2, 1, r.h + 4}, edge);
        }
    }
    if (row.kind == Row::Kind::bar && row.bar_width > 0) {
        const render::Rect whole{at.x + row.bar_x, at.y + kBarDown + more, row.bar_width, kBarHeight};
        s.fill_rect(whole, painter.colour(kBarGround));
        const std::int32_t from = whole.x + row.zero - (row.below_zero ? row.full : 0);
        s.fill_rect({from, whole.y, row.full, whole.h}, painter.colour(row.below_zero ? kBarBelow : kBarGreen));
    }
    if (row.kind == Row::Kind::bar && row.zero > 0) {  // one line through all bars of the group
        s.fill_rect({at.x + row.bar_x + row.zero, at.y - 1, 1, mod_page_pitch(row.large)}, painter.colour(kBarZero));
    }
    for (const Row::Piece& piece : row.pieces) {
        const TextLook& look = row.kind == Row::Kind::heading   ? kTitle
                               : row.kind == Row::Kind::columns ? book_look::kLabel
                               : piece.value                    ? book_look::kValue
                               : piece.pale                     ? book_look::kLabel
                                                                : book_look::kText;
        painter.text(row.small   ? small_look(look)
                     : row.large ? large_look(look)
                                 : look,
                     {at.x + piece.x, at.y}, piece.text, piece.right ? TextPlace::right : TextPlace::left);
    }
}

void ModPageScreen::draw(Surface& surface) {
    look_at_language();
    if (!art_) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_;
    NativePainter painter(surface, art.palette, art.fonts.get());
    if (std::exchange(stale_, false)) {
        rows_ = mod_page_rows(page_, layout_.rows.w, [&painter](const TextLook& look, std::string_view text) {
            return painter.width(look, text);
        });
        const std::size_t first = scroller_.first();
        scroller_.set_total(rows_.size());
        scroller_.scroll_to(first);
    }
    constexpr Bilingual kHead{"Page of a mod", "Seite eines Mods"};
    constexpr Bilingual kGoals{"Goals", "Ziele"};
    draw_metal_panel(painter, art, layout_.panel, (goals_ ? kGoals : kHead).in(language_), 0);
    const std::int32_t right = layout_.rows.x + layout_.rows.w;
    const TextLook when = page_.large ? large_look(book_look::kLabel) : book_look::kLabel;
    const TextLook whose = page_.large ? large_look(book_look::kOpen) : book_look::kOpen;
    const std::int32_t taken = painter.text(when, {right, layout_.whose.y}, page_.when, TextPlace::right) + kBarGap;
    painter.text(whose, layout_.whose, shortened(painter, whose, page_.whose, right - taken - layout_.whose.x));
    draw_metal_rule(painter, art, layout_.panel, layout_.rule_y);
    const ModPageButtons buttons{.art = &art.button, .may_press = page_.may_press, .held = held_, .chosen = chosen_};
    for (std::size_t v = 0; v < layout_.visible && scroller_.first() + v < rows_.size(); ++v) {
        draw_mod_page_row(painter, rows_[scroller_.first() + v],
                          {layout_.rows.x, layout_.rows.y + static_cast<std::int32_t>(v) * mod_page_pitch(page_.large)},
                          buttons);
    }
    if (scroller_.scrolls()) {
        draw_scroll_bar(surface, art.scroll, scroller_);
    }
    constexpr std::array<Bilingual, kModPageButtons> kButtons{{{"Mods", "Mods"}, {"Close", "Schließen"}}};
    for (std::size_t b = goals_ ? 1 : 0; b < kButtons.size(); ++b) {
        const std::size_t place = goals_ ? 0 : b;
        draw_socket(painter, art, buttons_.rect(place));
        draw_button(painter, art.button, buttons_.rect(place), kButtons[b].in(language_), buttons_.held() == place,
                    true);
    }
}

}  // namespace openmoo2::ui
