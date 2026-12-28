// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's encyclopedia: a list of pages by area with search, the page with its facts and links.
#include "openmoo2/ui/encyclopedia_screen.hpp"

#include <algorithm>
#include <tuple>
#include <utility>

#include "metal_list.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/text_input.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {
namespace {

// Sizes of the window.
constexpr std::int32_t kMargin = 8;
constexpr std::int32_t kPanelTop = 4;
constexpr std::int32_t kButtonWidth = 130;
constexpr std::int32_t kGutter = 14;  // between the two halves
constexpr std::int32_t kMostText = 430;
constexpr std::size_t kQueryMax = 30;
constexpr std::int32_t kWheelStep = 3;

constexpr TextLook kTitle{
    .font = 4, .shade = {30, 30, 33}, .body = {49, 49, 51}, .outline = 1, .outline_colour = {9, 9, 11}};

constexpr std::int32_t kValueGap = 8;      // between a label and its value, and between a value and the picture
constexpr std::int32_t kValueIndent = 16;  // of a value's further lines
constexpr char kDivision = '\b';           // the data's mark: a word may be divided here

// The empty columns at the left of a picture; its visible part starts behind them.
std::int32_t clear_columns(const render::Sprite& sprite) {
    const PixelImage image = to_pixels(sprite);
    for (std::int32_t x = 0; x < image.size.w; ++x) {
        for (std::int32_t y = 0; y < image.size.h; ++y) {
            if (image.at(x, y) != PixelImage::kClear) {
                return x;
            }
        }
    }
    return 0;
}

// The text without the marks.
std::string without_marks(std::string_view text) {
    std::string out{text};
    std::erase(out, kDivision);
    return out;
}

// The longest start of a word that fits behind `line` and what is left of the word; nothing fits = an empty start.
// `anywhere` = also after a letter, at least one.
std::pair<std::string, std::string_view> divided(std::string_view word, const std::string& line, std::int32_t room,
                                                 const std::function<std::int32_t(std::string_view)>& width,
                                                 bool anywhere) {
    for (std::size_t at = word.size() - 1; at > 0; --at) {
        const bool own_hyphen = word[at - 1] == '-';
        if (!anywhere && word[at] != kDivision && !own_hyphen) {
            continue;
        }
        std::string start = without_marks(word.substr(0, at));
        if (start.empty()) {
            continue;
        }
        if (!own_hyphen) {
            start += '-';
        }
        if (width(line + start) <= room || (anywhere && at == 1)) {
            return {std::move(start), word.substr(word[at] == kDivision ? at + 1 : at)};
        }
    }
    return {std::string{}, word};
}

}  // namespace

// Breaks a value into lines, word by word.
std::vector<std::string> value_lines(std::string_view value, std::int32_t first, std::int32_t rest,
                                     const std::function<std::int32_t(std::string_view)>& width) {
    std::vector<std::string> out;
    std::string line;
    const auto next_line = [&] {
        out.push_back(std::move(line));
        line.clear();
    };
    while (!value.empty()) {
        const std::size_t end = std::min(value.find(' '), value.size());
        std::string_view word = value.substr(0, end);
        value.remove_prefix(std::min(end + 1, value.size()));
        while (!word.empty()) {
            const std::int32_t room = out.empty() ? first : rest;
            const std::string before = line.empty() ? std::string{} : line + " ";
            if (std::string whole = before + without_marks(word); width(whole) <= room) {
                line = std::move(whole);
                break;
            }
            // Below the label there may be more room: only a line that begins with the word divides it anywhere.
            const bool last_way = line.empty() && (!out.empty() || rest <= first);
            auto [start, left] = divided(word, before, room, width, false);
            if (start.empty() && last_way) {
                std::tie(start, left) = divided(word, before, room, width, true);
            }
            if (start.empty() && last_way) {  // a single letter
                line = without_marks(word);
                break;
            }
            if (!start.empty()) {
                line = before + start;
                word = left;
            }
            next_line();
        }
    }
    if (!line.empty() || out.empty()) {
        next_line();
    }
    return out;
}

// The places of every part for a canvas.
EncyclopediaLayout encyclopedia_layout(render::Size canvas) noexcept {
    EncyclopediaLayout l;
    l.panel = {{kMargin, kPanelTop},
               {canvas.w - 2 * kMargin - kMetalPanelSize.w, canvas.h - 2 * kPanelTop - kMetalPanelSize.h}};
    const render::Rect field = l.panel.list();
    const std::int32_t left = std::clamp(field.w / 3, 184, 240);
    l.search = {field.x + 6, field.y + 6, left - 12, kBookRow};
    l.areas = {field.x + 6, l.search.y + kBookRow + 6, left - 12, kBookRow * static_cast<std::int32_t>(kBookAreaCount)};
    const std::int32_t list_top = l.areas.y + l.areas.h + 10;
    l.list_rows = static_cast<std::size_t>((field.y + field.h - 4 - list_top) / kBookRow);
    const std::int32_t list_h = static_cast<std::int32_t>(l.list_rows) * kBookRow;
    l.list = {field.x + 6, list_top, left - 12 - kScrollBarWidth - 2, list_h};
    l.entry_bar = {l.list.x + l.list.w + 2, list_top, kScrollBarWidth, list_h};
    const std::int32_t page_x = field.x + left + kGutter;
    const std::int32_t page_right = field.x + field.w - kScrollBarWidth - 6;
    l.page_rows = static_cast<std::size_t>((field.h - 12) / kBookLine);
    const std::int32_t page_h = static_cast<std::int32_t>(l.page_rows) * kBookLine;
    l.page = {page_x, field.y + 6, std::min(page_right - page_x - 8, kMostText), page_h};
    l.page_bar = {page_right, field.y + 6, kScrollBarWidth, page_h};
    const std::int32_t middle = l.panel.rect().w / 2;
    l.back = l.panel.button(middle - kButtonWidth - 30, kButtonWidth);
    l.tree = l.panel.button(middle, kButtonWidth);
    l.close = l.panel.button(middle + kButtonWidth + 30, kButtonWidth);
    return l;
}

// Opens on the start page, else on the first of the list.
EncyclopediaScreen::EncyclopediaScreen(std::shared_ptr<const MetalArt> art, std::shared_ptr<const Book> book,
                                       Language language, std::optional<std::size_t> start,
                                       std::function<Transition(std::shared_ptr<bool>)> tree)
    : art_(std::move(art)),
      book_(std::move(book)),
      language_(language),
      shown_language_(language),
      tree_(std::move(tree)),
      layout_(encyclopedia_layout(kScreenSize)),
      buttons_({layout_.back, layout_.tree, layout_.close}),
      list_scroll_(layout_.entry_bar, layout_.list_rows),
      page_scroll_(layout_.page_bar, layout_.page_rows) {
    buttons_.enable(1, static_cast<bool>(tree_));
    buttons_.enable(0, false);
    if (start && *start < book_->pages.size()) {
        area_ = book_->pages[*start].area;
    }
    refilter();
    if (start && *start < book_->pages.size()) {
        show(*start);
    } else if (!shown_.empty()) {
        show(shown_.front());
    }
    OPENMOO2_LOG_DEBUG("ui", "encyclopedia opens: {} pages, start page {}, tech tree {}", book_->pages.size(),
                       start.value_or(book_->pages.size()), static_cast<bool>(tree_));
}

// New size: places anew and keeps the scroll places.
void EncyclopediaScreen::canvas_changed() {
    layout_ = encyclopedia_layout(frame_size());
    const std::size_t first = list_scroll_.first();
    const std::size_t line = page_scroll_.first();
    buttons_ = ButtonRow{{layout_.back, layout_.tree, layout_.close}};
    buttons_.enable(1, static_cast<bool>(tree_));
    buttons_.enable(0, over_tree_ || !history_.empty());
    list_scroll_ = ListScroller{layout_.entry_bar, layout_.list_rows};
    page_scroll_ = ListScroller{layout_.page_bar, layout_.page_rows};
    list_scroll_.set_total(shown_.size());
    list_scroll_.scroll_to(first);
    page_scroll_.set_total(line + layout_.page_rows);  // the rows are laid out at the next drawing
    page_scroll_.scroll_to(line);
    stale_ = true;
}

// The list of the area, or of the search words.
void EncyclopediaScreen::refilter() {
    shown_ = query_.empty() ? book_->in_area(area_) : book_->matches(query_);
    list_scroll_.set_total(shown_.size());
    list_scroll_.scroll_to(0);
    focus_ = 0;
}

// Another language since the last look: the book in it, at the same page, link history and line.
void EncyclopediaScreen::look_at_language() {
    if (shown_language_ == language_) {
        return;
    }
    shown_language_ = language_;
    stale_ = true;
    auto again = source_ ? source_() : nullptr;
    if (!again || again->pages.size() != book_->pages.size()) {
        return;
    }
    OPENMOO2_LOG_DEBUG("ui", "encyclopedia: the book again in another language");
    book_ = std::move(again);
    refilter();  // the names have another order
    mark_open_page();
}

// Shows a page from its top and marks it in the list.
void EncyclopediaScreen::show(std::size_t page) {
    page_ = page;
    if (part_ == BookPart::links) {  // those of the page before are gone
        part_ = BookPart::list;
    }
    OPENMOO2_LOG_DEBUG("ui", "encyclopedia: page {}", page);
    page_scroll_.set_total(0);
    page_scroll_.scroll_to(0);
    stale_ = true;
    mark_open_page();
}

// The open page is the marked one of the list, if it is in it.
void EncyclopediaScreen::mark_open_page() {
    const auto at = page_ ? std::ranges::find(shown_, *page_) : shown_.end();
    if (at != shown_.end()) {
        focus_ = static_cast<std::size_t>(at - shown_.begin());
        list_scroll_.show(focus_);
    }
}

// Follows a link or list entry and remembers where it came from.
void EncyclopediaScreen::open(std::size_t page) {
    if (page >= book_->pages.size() || page == page_) {
        return;
    }
    if (page_) {
        history_.push_back(*page_);
        buttons_.enable(0, true);
    }
    if (query_.empty() && book_->pages[page].area != area_) {
        area_ = book_->pages[page].area;
        refilter();
    }
    show(page);
}

// Switches the area and drops the search.
void EncyclopediaScreen::choose_area(BookArea area) {
    area_ = area;
    OPENMOO2_LOG_DEBUG("ui", "encyclopedia: area {}", static_cast<int>(area));
    query_.clear();
    refilter();
    if (!shown_.empty()) {
        open(shown_.front());
    }
}

// Opened from the tech tree: Back and Close reach the tree.
void EncyclopediaScreen::set_over_tree(std::shared_ptr<bool> close_all) {
    closing_ = std::move(close_all);
    over_tree_ = true;
    buttons_.enable(0, true);
}

// Only the top screen ticks, so the flag reaches this window when the tree above has closed.
Transition EncyclopediaScreen::tick() {
    if (over_tree_ || !*closing_) {
        return Transition::stay();
    }
    *closing_ = false;
    return Transition::pop();
}

// One page back, or closes without history.
Transition EncyclopediaScreen::back() {
    if (history_.empty()) {
        OPENMOO2_LOG_DEBUG("ui", "encyclopedia closes: no page to go back to");
        return Transition::pop();
    }
    const std::size_t page = history_.back();
    history_.pop_back();
    buttons_.enable(0, over_tree_ || !history_.empty());
    if (query_.empty() && book_->pages[page].area != area_) {
        area_ = book_->pages[page].area;
        refilter();
    }
    show(page);
    return Transition::stay();
}

// The next part of the window that has something to press; the light begins at the chosen chapter, else at the first.
void EncyclopediaScreen::next_part(bool back) {
    constexpr int kParts = 4;
    do {
        part_ = static_cast<BookPart>((static_cast<int>(part_) + (back ? kParts - 1 : 1)) % kParts);
    } while (part_ == BookPart::links && link_count() == 0);
    part_at_ = part_ == BookPart::chapters ? static_cast<std::size_t>(area_) : 0;
    while (part_ == BookPart::buttons && !buttons_.enabled(part_at_)) {
        ++part_at_;  // CLOSE is always there
    }
    if (const auto row = link_row()) {
        page_scroll_.show(*row);
    }
    OPENMOO2_LOG_DEBUG("ui", "encyclopedia: keys in part {}", static_cast<int>(part_));
}

// An arrow inside a part that is not the list: `by` 1 forward, -1 back, round the end.
bool EncyclopediaScreen::step_part(int by) {
    const std::size_t count = part_ == BookPart::links      ? link_count()
                              : part_ == BookPart::chapters ? kBookAreaCount
                              : part_ == BookPart::buttons  ? buttons_.count()
                                                            : 0;
    if (count == 0) {
        return false;
    }
    do {
        part_at_ = (part_at_ + (by > 0 ? 1 : count - 1)) % count;
    } while (part_ == BookPart::buttons && !buttons_.enabled(part_at_));
    if (const auto row = link_row()) {
        page_scroll_.show(*row);
    }
    return true;
}

std::optional<std::size_t> EncyclopediaScreen::link_row() const {
    if (part_ != BookPart::links) {
        return std::nullopt;
    }
    const auto at = std::ranges::find_if(
        rows_, [this](const Row& row) { return row.kind == Row::Kind::link && row.link == part_at_; });
    return at == rows_.end() ? std::nullopt : std::optional{static_cast<std::size_t>(at - rows_.begin())};
}

// Enter: what is lit. Something that was scrolled out of sight only comes back.
Transition EncyclopediaScreen::press_part() {
    switch (part_) {
        case BookPart::list:
            if (focus_ < shown_.size()) {
                const bool seen = list_scroll_.nearest_seen(focus_) == focus_;
                list_scroll_.show(focus_);
                if (seen) {
                    open(shown_[focus_]);
                }
            }
            break;
        case BookPart::links:
            if (const auto row = link_row(); row && page_scroll_.nearest_seen(*row) != *row) {
                page_scroll_.show(*row);
            } else if (part_at_ < link_count()) {
                open(book_->pages[*page_].links[part_at_].page);
            }
            break;
        case BookPart::chapters:
            choose_area(static_cast<BookArea>(part_at_));
            break;
        case BookPart::buttons:
            return press_button(part_at_);
    }
    return Transition::stay();
}

// Back, Tech tree, Close.
Transition EncyclopediaScreen::press_button(std::size_t button) {
    if (button == 0) {
        Transition out = back();
        if (part_ == BookPart::buttons && !buttons_.enabled(0)) {
            part_ = BookPart::list;  // nothing to go back to any more
        }
        return out;
    }
    if (button == 1) {
        OPENMOO2_LOG_DEBUG("ui", "encyclopedia: tech tree");
        return tree_(closing_);
    }
    OPENMOO2_LOG_DEBUG("ui", "encyclopedia closes: button");
    *closing_ = over_tree_;
    return Transition::pop();
}

// Escape, arrows, Tab from part to part, paging, Enter and typing into the search.
Transition EncyclopediaScreen::key(const InputEvent& e) {
    const std::size_t last = shown_.empty() ? 0 : shown_.size() - 1;
    const auto page_step = static_cast<std::int32_t>(layout_.page_rows) - 1;
    switch (e.key) {
        case Key::escape:
            OPENMOO2_LOG_DEBUG("ui", "encyclopedia closes: escape");
            return Transition::pop();
        case Key::right:
            if (part_ == BookPart::buttons) {
                (void)step_part(1);
                return Transition::stay();
            }
            break;
        case Key::left:
            if (part_ == BookPart::buttons) {
                (void)step_part(-1);
                return Transition::stay();
            }
            if (!query_.empty()) {  // in a search it moves the cursor
                edit_.key(query_, e, own_text_rule(text_tools(), kQueryMax), text_tools());
                return Transition::stay();
            }
            return back();
        case Key::tab:
            next_part(e.shift);
            return Transition::stay();
        case Key::up:
        case Key::down:
            if (step_part(e.key == Key::down ? 1 : -1)) {
                return Transition::stay();
            }
            [[fallthrough]];
        case Key::home:
        case Key::end:
            if (shown_.empty()) {
                return Transition::stay();
            }
            part_ = BookPart::list;
            focus_ = e.key == Key::up     ? focus_ - (focus_ > 0 ? 1 : 0)
                     : e.key == Key::down ? std::min(focus_ + 1, last)
                     : e.key == Key::home ? 0
                                          : last;
            list_scroll_.show(focus_);
            open(shown_[focus_]);
            return Transition::stay();
        case Key::page_up:
            page_scroll_.scroll_by(-page_step);
            return Transition::stay();
        case Key::page_down:
            page_scroll_.scroll_by(page_step);
            return Transition::stay();
        case Key::enter:
            return press_part();
        default:
            break;
    }
    if (e.key == Key::backspace && query_.empty()) {
        return back();
    }
    if (edit_.key(query_, e, own_text_rule(text_tools(), kQueryMax), text_tools()) == TextEdit::Did::changed) {
        part_ = BookPart::list;
        if (query_.empty() && page_) {
            area_ = book_->pages[*page_].area;  // the search may have opened a page of another area
        }
        refilter();
        mark_open_page();
        OPENMOO2_LOG_DEBUG("ui", "encyclopedia: search of {} characters, {} pages", query_.size(), shown_.size());
        if (!query_.empty() && !shown_.empty()) {
            open(shown_.front());
        }
    }
    return Transition::stay();
}

// The list row, area or link at a point, and their places.
std::optional<std::size_t> EncyclopediaScreen::list_row_at(render::Point at) const noexcept {
    if (!layout_.list.contains(at)) {
        return std::nullopt;
    }
    const std::size_t i = list_scroll_.first() + static_cast<std::size_t>((at.y - layout_.list.y) / kBookRow);
    return i < shown_.size() ? std::optional{i} : std::nullopt;
}

std::optional<BookArea> EncyclopediaScreen::area_at(render::Point at) const noexcept {
    if (!layout_.areas.contains(at)) {
        return std::nullopt;
    }
    return static_cast<BookArea>((at.y - layout_.areas.y) / kBookRow);
}

render::Rect EncyclopediaScreen::row_rect(std::size_t visible) const noexcept {
    return {layout_.page.x, layout_.page.y + static_cast<std::int32_t>(visible) * kBookLine, layout_.page.w, kBookLine};
}

std::optional<render::Rect> EncyclopediaScreen::link_rect(std::size_t n) const {
    for (std::size_t v = 0; v < layout_.page_rows && page_scroll_.first() + v < rows_.size(); ++v) {
        const Row& row = rows_[page_scroll_.first() + v];
        if (row.kind == Row::Kind::link && row.link == n) {
            return row_rect(v);
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> EncyclopediaScreen::link_at(render::Point at) const noexcept {
    if (!layout_.page.contains(at)) {
        return std::nullopt;
    }
    const std::size_t i = page_scroll_.first() + static_cast<std::size_t>((at.y - layout_.page.y) / kBookLine);
    if (i < rows_.size() && rows_[i].kind == Row::Kind::link) {
        return rows_[i].link;
    }
    return std::nullopt;
}

// Buttons, wheel, scroll bars and clicks; a right click goes back.
Transition EncyclopediaScreen::handle(const InputEvent& e) {
    look_at_language();
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    if (e.type != InputEvent::Type::mouse_move || e.pos != mouse_) {
        part_ = BookPart::list;  // the mouse takes the light away, and Enter must not press what is not lit
    }
    mouse_ = e.pos;
    const FieldPlace line{query_at_, layout_.search.x + layout_.search.w - query_at_.x};
    if (edit_.mouse(e, search_field(), query_, [&](render::Point at) {
            return typed_line_at(line, query_, edit_, look_width(art_ ? art_->fonts.get() : nullptr, metal_list::kLit),
                                 at);
        })) {
        return Transition::stay();
    }
    const bool held = buttons_.active();
    if (const auto button = buttons_.handle(e)) {
        return press_button(*button);
    }
    if (held || buttons_.active()) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_wheel) {
        ListScroller& s = e.pos.x >= layout_.page.x ? page_scroll_ : list_scroll_;
        s.scroll_by(e.wheel > 0 ? -kWheelStep : kWheelStep);
        return Transition::stay();
    }
    if (list_scroll_.handle(e) || page_scroll_.handle(e)) {
        return Transition::stay();
    }
    if (e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    if (e.button == MouseButton::right) {
        return back();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (const auto area = area_at(e.pos)) {
        choose_area(*area);
    } else if (const auto row = list_row_at(e.pos)) {
        focus_ = *row;
        open(shown_[*row]);
    } else if (const auto link = link_at(e.pos); link && page_) {
        open(book_->pages[*page_].links[*link].page);
    }
    return Transition::stay();
}

// Buttons and rows sound.
ClickSound EncyclopediaScreen::click_sound(render::Point at) const {
    if (buttons_.at(at)) {
        return ClickSound::button;
    }
    return area_at(at) || list_row_at(at) || link_at(at) ? ClickSound::field : ClickSound::none;
}

// Wraps the page into rows: title, facts beside the picture, text and links.
void EncyclopediaScreen::layout_rows(const NativePainter& painter) {
    rows_.clear();
    stale_ = false;
    if (!page_ || !art_->fonts) {
        page_scroll_.set_total(0);
        return;
    }
    const BookPage& p = book_->pages[*page_];
    const std::int32_t width = layout_.page.w;
    rows_.push_back({.kind = Row::Kind::title, .first = p.name});
    // Beside the picture the lines are narrower.
    const std::int32_t beside = p.picture ? width - p.picture->size.w + clear_columns(*p.picture) - kValueGap : width;
    const std::int32_t under =
        p.picture ? (p.picture->size.h + kBookLine - 1) / kBookLine + 1 : 1;  // rows the picture covers
    rows_.push_back({});
    for (const BookFact& fact : p.facts) {
        const std::int32_t room = beside - painter.line_width(metal_list::kLabel, fact.label) - kValueGap;
        bool first = true;
        for (std::string& line : value_lines(fact.value, room, beside - kValueIndent, [&](std::string_view text) {
                 return painter.line_width(metal_list::kLit, text);
             })) {
            rows_.push_back(
                {.kind = Row::Kind::fact, .first = first ? fact.label : std::string{}, .second = std::move(line)});
            first = false;
        }
    }
    while (static_cast<std::int32_t>(rows_.size()) < under) {
        rows_.push_back({});
    }
    if (!p.text.empty()) {
        rows_.push_back({});
        render::ParagraphStyle style;
        style.font = metal_list::kHint.font;
        style.outline_style = 0;
        for (const render::ParagraphLine& line : render::layout_paragraph(*art_->fonts, style, p.text, width).lines) {
            std::string words;
            for (const render::ParagraphRun& run : line.runs) {
                words += run.text;  // a divided word has its hyphen already (#877)
            }
            rows_.push_back({.kind = Row::Kind::text, .first = words});
        }
    }
    if (!p.links.empty()) {
        rows_.push_back({});
        constexpr Bilingual kSee{"See also:", "Siehe auch:"};
        rows_.push_back({.kind = Row::Kind::heading, .first = render::utf8_to_font_text(kSee.in(language_))});
        for (std::size_t i = 0; i < p.links.size(); ++i) {
            rows_.push_back({.kind = Row::Kind::link, .first = p.links[i].label, .link = i});
        }
    }
    const std::size_t first = page_scroll_.first();
    page_scroll_.set_total(rows_.size());
    page_scroll_.scroll_to(first);
}

// The lines of the page's text.
std::vector<std::string> EncyclopediaScreen::text_lines() const {
    std::vector<std::string> out;
    for (const Row& row : rows_) {
        if (row.kind == Row::Kind::text) {
            out.push_back(row.first);
        }
    }
    return out;
}

// The lines of the values; a row with a label begins a new one.
std::vector<std::vector<std::string>> EncyclopediaScreen::fact_lines() const {
    std::vector<std::vector<std::string>> out;
    for (const Row& row : rows_) {
        if (row.kind != Row::Kind::fact) {
            continue;
        }
        if (!row.first.empty() || out.empty()) {
            out.emplace_back();
        }
        out.back().push_back(row.second);
    }
    return out;
}

// What the keys stand on, for the mark's light.
MarkFields EncyclopediaScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    if (part_ == BookPart::links) {
        out.chosen = link_rect(part_at_);
        return out;
    }
    if (part_ == BookPart::chapters) {
        const render::Rect& all = layout_.areas;
        out.chosen = render::Rect{all.x, all.y + static_cast<std::int32_t>(part_at_) * kBookRow, all.w, kBookRow};
        return out;
    }
    if (part_ == BookPart::buttons) {
        out.chosen = buttons_.rect(part_at_);
        return out;
    }
    if (focus_ < shown_.size() && focus_ >= list_scroll_.first() && focus_ - list_scroll_.first() < layout_.list_rows) {
        const render::Rect& bar = layout_.entry_bar;
        render::Rect line{layout_.panel.list().x,
                          layout_.list.y + static_cast<std::int32_t>(focus_ - list_scroll_.first()) * kBookRow, 0,
                          kBookRow};
        line.w = (list_scroll_.scrolls() ? bar_edge(list_scroll_, line) : bar.x + bar.w) - line.x;
        out.chosen = line;
    }
    return out;
}

// Draws the window.
void EncyclopediaScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    look_at_language();
    const MetalArt& art = *art_;
    surface.clear_clip();
    surface.set_palette(art.palette);
    const BookPage* page = page_ ? &book_->pages[*page_] : nullptr;
    if (page != nullptr && page->palette) {
        surface.apply(*page->palette);
    }
    surface.fill(0);
    NativePainter painter(surface, art.palette, art.fonts.get());
    constexpr Bilingual kHead{"Encyclopedia", "Enzyklopädie"};
    draw_metal_panel(painter, art, layout_.panel, kHead.in(language_), 0);
    if (stale_) {
        layout_rows(painter);
    }

    constexpr Bilingual kFind{"Search: ", "Suche: "};
    const std::int32_t typed =
        layout_.search.x + painter.text(metal_list::kDim, {layout_.search.x, layout_.search.y}, kFind.in(language_));
    query_at_ = {typed + 4, layout_.search.y};
    draw_typed_line(painter, metal_list::kLit, {query_at_, layout_.search.x + layout_.search.w - query_at_.x}, query_,
                    edit_);
    for (std::size_t a = 0; a < kBookAreaCount; ++a) {
        const bool chosen = query_.empty() && a == static_cast<std::size_t>(area_);
        painter.text(chosen ? metal_list::kLit : metal_list::kLabel,
                     {layout_.areas.x + 8, layout_.areas.y + static_cast<std::int32_t>(a) * kBookRow + 2},
                     book_area_word(static_cast<BookArea>(a), language_));
        if (chosen) {
            painter.text(metal_list::kLit,
                         {layout_.areas.x, layout_.areas.y + static_cast<std::int32_t>(a) * kBookRow + 2}, ">");
        }
    }
    draw_metal_rule(painter, art,
                    {layout_.panel.at, {layout_.search.w + 12 - (kMetalPanelSize.w - 46), layout_.panel.extra.h}},
                    layout_.list.y - 8);
    for (std::size_t v = 0; v < layout_.list_rows; ++v) {
        const std::size_t i = list_scroll_.first() + v;
        if (i >= shown_.size()) {
            break;
        }
        const TextLook& look = shown_[i] == page_ ? metal_list::kLit : metal_list::kLabel;
        const BookPage& entry = book_->pages[shown_[i]];
        std::string name = entry.name;
        if (painter.line_width(look, name) > layout_.list.w) {  // dots say that the name goes on (#1843)
            while (!name.empty() && painter.line_width(look, name + "...") > layout_.list.w) {
                name.pop_back();
            }
            name += "...";
        }
        painter.line(look, {layout_.list.x, layout_.list.y + static_cast<std::int32_t>(v) * kBookRow + 2}, name);
    }
    if (shown_.empty()) {
        constexpr Bilingual kNone{"Nothing found.", "Nichts gefunden."};
        painter.text(metal_list::kDim, {layout_.list.x, layout_.list.y + 2}, kNone.in(language_));
    }
    draw_scroll_bar(surface, art.scroll, list_scroll_);

    for (std::size_t v = 0; v < layout_.page_rows; ++v) {
        const std::size_t i = page_scroll_.first() + v;
        if (i >= rows_.size()) {
            break;
        }
        const Row& row = rows_[i];
        const render::Rect r = row_rect(v);
        switch (row.kind) {
            case Row::Kind::title:
                painter.line(kTitle, {r.x, r.y}, row.first);
                break;
            case Row::Kind::fact: {
                painter.line(metal_list::kLabel, {r.x, r.y}, row.first);
                const std::int32_t label =
                    row.first.empty() ? kValueIndent : painter.line_width(metal_list::kLabel, row.first) + kValueGap;
                painter.line(metal_list::kLit, {r.x + label, r.y}, row.second);
                break;
            }
            case Row::Kind::text:
                painter.line(metal_list::kHint, {r.x, r.y}, row.first);
                break;
            case Row::Kind::heading:
                painter.line(metal_list::kDim, {r.x, r.y}, row.first);
                break;
            case Row::Kind::link:
                painter.text(metal_list::kLabel, {r.x + 2, r.y}, ">");
                painter.line(metal_list::kLabel, {r.x + 14, r.y}, row.first);
                break;
            case Row::Kind::gap:
                break;
        }
    }
    // The picture beside the title and the numbers; it leaves with them when the page is scrolled.
    if (page != nullptr && page->picture && page_scroll_.first() == 0) {
        surface.draw(*page->picture, {layout_.page.x + layout_.page.w - page->picture->size.w, layout_.page.y});
    }
    draw_scroll_bar(surface, art.scroll, page_scroll_);

    constexpr std::array<Bilingual, 3> kButtons{{{"Back", "Zurück"}, {"Tech tree", "Baum"}, {"Close", "Schließen"}}};
    for (std::size_t b = 0; b < kButtons.size(); ++b) {
        if (b == 1 && !tree_) {
            continue;
        }
        draw_socket(painter, art, buttons_.rect(b));
        draw_button(painter, art.button, buttons_.rect(b), kButtons[b].in(language_), buttons_.held() == b,
                    buttons_.enabled(b));
    }
}

}  // namespace openmoo2::ui
