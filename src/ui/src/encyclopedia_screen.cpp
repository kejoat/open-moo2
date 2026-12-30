// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's encyclopedia: a list of pages by area with search, the page with its facts and links.
#include "openmoo2/ui/encyclopedia_screen.hpp"

#include <algorithm>
#include <iterator>
#include <numeric>
#include <span>
#include <tuple>
#include <utility>

#include "book_look.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/book_buttons.hpp"
#include "openmoo2/ui/text_input.hpp"
#include "text_edit_draw.hpp"
#include "word_division.hpp"

namespace openmoo2::ui {
namespace {

// Sizes of the window.
constexpr std::int32_t kMargin = 8;
constexpr std::int32_t kPanelTop = 4;
constexpr std::int32_t kGutter = 24;     // between two columns, with a line in its middle
constexpr std::int32_t kMostText = 560;  // about 90 letters: a longer line is hard to follow
// A third column needs so much for the picture and the links, and leaves so much for the text.
constexpr std::int32_t kLeastSide = 200;
constexpr std::int32_t kLeastText = 270;
constexpr std::int32_t kSidePercent = 36;     // of what the list leaves
constexpr std::int32_t kMostPicture = 2;      // times its size
constexpr render::Size kMotion{15, 13};       // the button beside a turning picture
constexpr std::int32_t kMotionRoom = 19;      // what it takes of the picture's room
constexpr std::int32_t kListEdge = 6;         // from the left edge of the field to the search
constexpr std::int32_t kListIndent = 21;      // the names of the list behind the arrow
constexpr std::int32_t kLinkIndent = 14;      // of a link behind its sign
constexpr std::int32_t kLeastAreaSpace = 10;  // between the words of two areas
constexpr std::int32_t kMostAreaSpace = 100;
constexpr std::size_t kQueryMax = 30;
constexpr std::int32_t kWheelStep = 3;

constexpr TextLook kTitle{
    .font = 4, .shade = {30, 30, 33}, .body = {49, 49, 51}, .outline = 1, .outline_colour = {9, 9, 11}};

constexpr std::int32_t kValueGap = 8;      // between a label and its value, and between a value and the picture
constexpr std::int32_t kValueIndent = 16;  // of a value's further lines
constexpr char kDivision = '\b';           // the data's mark: a word may be divided here

// The part of a picture that shows something; an empty picture = nothing.
render::Rect visible_part(const PixelImage& image) {
    std::int32_t left = image.size.w;
    std::int32_t top = image.size.h;
    std::int32_t right = 0;
    std::int32_t bottom = 0;
    for (std::int32_t y = 0; y < image.size.h; ++y) {
        for (std::int32_t x = 0; x < image.size.w; ++x) {
            if (image.at(x, y) != PixelImage::kClear) {
                left = std::min(left, x);
                right = std::max(right, x + 1);
                top = std::min(top, y);
                bottom = y + 1;
            }
        }
    }
    return right > left ? render::Rect{left, top, right - left, bottom - top} : render::Rect{};
}

// The rows of a page that so many pixels cover.
constexpr std::int32_t rows_of(std::int32_t pixels) noexcept {
    return (pixels + kBookLine - 1) / kBookLine;
}

// What the empire has stands out from what it does not have; a page without a technology is neither (S184).
const TextLook& entry_look(BookState state) noexcept {
    return state == BookState::general ? book_look::kEntry
           : state == BookState::have  ? book_look::kHave
                                       : book_look::kNotYet;
}

// Where the line before a column stands.
constexpr std::int32_t divider_of(const render::Rect& column) noexcept {
    return column.x - kGutter / 2 - 1;
}

// The line between two columns: the metal rule of the panel, upright.
void draw_upright_rule(NativePainter& painter, const MetalArt& art, std::int32_t x, std::int32_t top,
                       std::int32_t bottom) {
    if (art.rule.empty()) {
        return;
    }
    PixelImage upright({art.rule.size.h, art.rule.size.w});
    for (std::int32_t y = 0; y < upright.size.h; ++y) {
        for (std::int32_t i = 0; i < upright.size.w; ++i) {
            upright.set(i, y, art.rule.at(y, i));
        }
    }
    const render::ClipRect clip{x, top, x + upright.size.w - 1, bottom - 1};
    for (std::int32_t y = top; y < bottom; y += upright.size.h) {
        painter.image(upright, {x, y}, &clip);
    }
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
            if (start.empty() && last_way) {  // where a reader would divide it, else after any letter
                const std::size_t at = word_division(
                    word, [&](std::size_t to) { return width(without_marks(word.substr(0, to)) + "-") <= room; });
                if (at > 0) {
                    start = without_marks(word.substr(0, at)) + "-";
                    left = word.substr(at);
                } else {
                    std::tie(start, left) = divided(word, before, room, width, true);
                }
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
EncyclopediaLayout encyclopedia_layout(render::Size canvas, const BookMeasures& words) noexcept {
    EncyclopediaLayout l;
    l.panel = {{kMargin, kPanelTop},
               {canvas.w - 2 * kMargin - kMetalPanelSize.w, canvas.h - 2 * kPanelTop - kMetalPanelSize.h}};
    const render::Rect field = l.panel.list();
    const std::int32_t right = field.x + field.w;
    const std::int32_t bottom = field.y + field.h;
    // The areas in a row over the whole width; words that find no room go on in another row.
    const std::int32_t room = field.w - 16;
    const std::int32_t space = std::clamp(
        (room - std::accumulate(words.areas.begin(), words.areas.end(), 0)) / static_cast<std::int32_t>(kBookAreaCount),
        kLeastAreaSpace, kMostAreaSpace);
    render::Point at{field.x + 8, field.y + 5};
    for (std::size_t a = 0; a < kBookAreaCount; ++a) {
        const std::int32_t width = words.areas[a] + space;
        if (at.x > field.x + 8 && at.x + width > field.x + 8 + room) {
            at = {field.x + 8, at.y + kBookRow};
        }
        l.areas[a] = {at.x, at.y, width, kBookRow};
        at.x += width;
    }
    l.rule_y = at.y + kBookRow + 4;
    const std::int32_t top = l.rule_y + 10;
    // The search over the whole width of the column, below it the list with its scroll bar beside the page.
    const std::int32_t left = field.x + kListEdge;
    const std::int32_t names = std::clamp(words.name + 2, 100, std::max(field.w / 4, 168));
    l.list.x = left + kListIndent;
    l.list.w = names;
    l.entry_bar.x = l.list.x + l.list.w + 5;
    l.entry_bar.w = kScrollBarWidth;
    const std::int32_t divider = l.entry_bar.x + kScrollBarWidth + 3;
    l.search = {left, top, divider - 6 - left, kBookRow};
    const std::int32_t list_top = l.search.y + kBookRow + 7;
    l.list_rows = static_cast<std::size_t>((bottom - 4 - list_top) / kBookRow);
    l.list.y = l.entry_bar.y = list_top;
    l.list.h = l.entry_bar.h = static_cast<std::int32_t>(l.list_rows) * kBookRow;
    // The page; the rest of a wide canvas is the third column.
    l.page_rows = static_cast<std::size_t>((bottom - 6 - top) / kBookLine);
    const std::int32_t page_h = static_cast<std::int32_t>(l.page_rows) * kBookLine;
    l.page_bar = {right - kScrollBarWidth - 4, top, kScrollBarWidth, page_h};
    const std::int32_t page_x = divider + kGutter / 2 + 1;
    const std::int32_t width = l.page_bar.x - 8 - page_x;
    const std::int32_t text = std::min(width - std::max(width * kSidePercent / 100, kLeastSide) - kGutter, kMostText);
    l.page = {page_x, top, text >= kLeastText ? text : width, page_h};
    if (text >= kLeastText) {
        l.side = {page_x + text + kGutter, top, width - text - kGutter, page_h};
    }
    const BookButtons buttons = book_buttons(l.panel);
    l.back = buttons.back;
    l.tree = buttons.centre;
    l.close = buttons.close;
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
    measure();
    place_parts();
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

// The names of all areas, so that nothing moves when another one is chosen.
void EncyclopediaScreen::measure() {
    measures_ = {};
    if (!art_ || !art_->fonts) {
        return;
    }
    render::TextStyle style;
    style.font = book_look::kEntry.font;
    style.hspace = book_look::kEntry.hspace;
    measures_.name = 0;
    for (const BookPage& page : book_->pages) {
        measures_.name = std::max(measures_.name, render::text_width(*art_->fonts, style, page.name));
    }
    for (const std::string& heading : book_->groups) {
        measures_.name = std::max(measures_.name, render::text_width(*art_->fonts, style, heading) - kListIndent);
    }
    const TextWidth width = look_width(art_->fonts.get(), book_look::kEntry);
    for (std::size_t a = 0; a < kBookAreaCount; ++a) {
        measures_.areas[a] = width(book_area_word(static_cast<BookArea>(a), language_));
    }
}

void EncyclopediaScreen::canvas_changed() {
    place_parts();
}

// New size or other words: places anew and keeps the scroll places.
void EncyclopediaScreen::place_parts() {
    layout_ = encyclopedia_layout(frame_size(), measures_);
    const std::size_t first = list_scroll_.first();
    const std::size_t line = page_scroll_.first();
    buttons_ = ButtonRow{{layout_.back, layout_.tree, layout_.close}};
    buttons_.enable(1, static_cast<bool>(tree_));
    buttons_.enable(0, over_tree_ || !history_.empty());
    list_scroll_ = ListScroller{layout_.entry_bar, layout_.list_rows};
    page_scroll_ = ListScroller{layout_.page_bar, layout_.page_rows};
    list_scroll_.set_total(list_.size());
    list_scroll_.scroll_to(first);
    page_scroll_.set_total(line + layout_.page_rows);  // the rows are laid out at the next drawing
    page_scroll_.scroll_to(line);
    stale_ = true;
}

// The list of the area, or of the search words.
void EncyclopediaScreen::refilter() {
    shown_ = query_.empty() ? book_->in_area(area_, hide_) : book_->matches(query_, hide_);
    // A heading wherever a group begins; what a search finds stands in the order of how well it fits.
    list_.clear();
    row_of_.clear();
    const auto lacks = [this](std::size_t page) {
        const BookState state = book_->pages[page].state;
        return state == BookState::reachable || state == BookState::future;
    };
    if (query_.empty() && std::ranges::any_of(shown_, lacks)) {  // a search finds everything
        list_.push_back({.mine = true});
        if (mine_) {
            std::erase_if(shown_, lacks);
        }
    }
    int group = -1;
    for (std::size_t i = 0; i < shown_.size(); ++i) {
        const int own = query_.empty() ? book_->pages[shown_[i]].group : -1;
        if (own != group && own >= 0) {
            list_.push_back({.group = own});
        }
        group = own;
        row_of_.push_back(list_.size());
        list_.push_back({.entry = i, .group = own});
    }
    list_scroll_.set_total(list_.size());
    list_scroll_.scroll_to(0);
    focus_ = 0;
    untouched_ = true;
}

// The open page stays open, also when the list does not hold it any more.
void EncyclopediaScreen::switch_mine() {
    mine_ = !mine_;
    OPENMOO2_LOG_DEBUG("ui", "encyclopedia: only what the empire has: {}", mine_);
    refilter();
    mark_open_page();
    list_scroll_.show(0);  // it stays where it was pressed, so that a second press takes it back
}

std::optional<render::Rect> EncyclopediaScreen::mine_rect() const {
    const bool there = !list_.empty() && list_.front().mine && list_scroll_.first() == 0;
    return there ? std::optional{list_line(0)} : std::nullopt;
}

void EncyclopediaScreen::show_focus() {
    if (focus_ >= row_of_.size()) {
        return;
    }
    const std::size_t row = row_of_[focus_];
    if (row > 0 && !list_[row - 1].entry) {
        list_scroll_.show(row - 1);
    }
    list_scroll_.show(row);
}

// Another language since the last look: the book in it, at the same page, link history and line.
void EncyclopediaScreen::look_at_language() {
    if (shown_language_ == language_) {
        return;
    }
    shown_language_ = language_;
    stale_ = true;
    auto again = source_ ? source_() : nullptr;
    const bool other = again && again->pages.size() == book_->pages.size();
    if (other) {
        OPENMOO2_LOG_DEBUG("ui", "encyclopedia: the book again in another language");
        book_ = std::move(again);
    }
    measure();
    place_parts();
    if (!other) {
        return;
    }
    find_links();
    refilter();  // the names have another order
    mark_open_page();
}

void EncyclopediaScreen::set_hides(std::function<BookHide()> hides) {
    hides_ = std::move(hides);
    look_at_hides();
}

// Another choice since the last look: list and links anew. A page that is hidden now gives way to the first of the
// list.
void EncyclopediaScreen::look_at_hides() {
    const BookHide now = hides_ ? hides_() : BookHide::nothing;
    if (now == hide_) {
        return;
    }
    hide_ = now;
    // The book's own sentences name nothing that is hidden: another choice, other sentences on the same pages.
    if (auto again = source_ ? source_() : nullptr; again && again->pages.size() == book_->pages.size()) {
        book_ = std::move(again);
    }
    const auto hidden = [this](std::size_t page) { return book_hidden(book_->pages[page].state, hide_); };
    std::erase_if(history_, hidden);
    buttons_.enable(0, over_tree_ || !history_.empty());
    part_ = BookPart::list;
    refilter();
    OPENMOO2_LOG_DEBUG("ui", "encyclopedia: hides {}, {} pages in the list", static_cast<int>(hide_), shown_.size());
    if (page_ && !hidden(*page_)) {
        find_links();
        stale_ = true;
        mark_open_page();
    } else if (!shown_.empty()) {
        show(shown_.front());
    } else {
        page_.reset();
        find_links();
        find_turning();
        stale_ = true;
    }
}

void EncyclopediaScreen::find_links() {
    links_.clear();
    rows_.clear();  // they name links by their number; the next drawing makes them again
    side_.clear();
    if (page_) {
        std::ranges::copy_if(book_->pages[*page_].links, std::back_inserter(links_), [this](const BookLink& link) {
            return !book_hidden(book_->pages[link.page].state, hide_);
        });
    }
}

void EncyclopediaScreen::set_turning(TurningSource source, std::function<bool()> moves) {
    turning_source_ = std::move(source);
    moves_ = std::move(moves);
    find_turning();
}

bool EncyclopediaScreen::pictures_move() const {
    return turning_source_ && !access_look().calm && (!moves_ || moves_());
}

// The player has switched the motion on or off since the last look: the picture is held where it is, or goes on.
void EncyclopediaScreen::look_at_motion() {
    const bool trial = trial_on();
    if (moving_ == pictures_move()) {
        if (!moving_ && trial == (motion_ == Motion::held)) {  // the trial was switched while the picture is held
            motion_ = trial ? Motion::still : Motion::held;
        }
        return;
    }
    moving_ = !moving_;
    OPENMOO2_LOG_DEBUG("ui", "encyclopedia: the pictures {}", moving_ ? "turn now" : "are held now");
    if (!trial) {
        motion_ = moving_ ? Motion::turns : Motion::held;
        return;
    }
    if (motion_ == Motion::still) {
        step_ = trial_picture().nearest();
    }
    if (!has_motion_switch()) {  // the animations are off: no way in between
        motion_ = moving_ ? Motion::turns : Motion::still;
    } else if (moving_) {
        motion_ = motion_ == Motion::runs_on ? Motion::turns : Motion::fades_in;
    } else if (motion_ == Motion::fades_in) {
        motion_ = Motion::fades_out;
    } else {
        faded_ = 0;
        motion_ = trial_picture().similar() ? Motion::runs_on : Motion::fades_out;
    }
    faded_ = motion_ == Motion::still ? StopPicture::kFadeTicks : faded_;
}

void EncyclopediaScreen::set_trial(std::function<bool()> stop_shows_still) {
    trial_ = std::move(stop_shows_still);
    find_turning();
}

bool EncyclopediaScreen::trial_on() const {
    return trial_ && trial_() && turning_ && page_ && book_->pages[*page_].picture && book_->pages[*page_].palette;
}

StopPicture& EncyclopediaScreen::trial_picture() {
    if (!trial_picture_ || trial_picture_->turning() != turning_.get() || trial_picture_->factor() != picture_.factor) {
        const BookPage& page = book_->pages[*page_];
        trial_picture_.emplace(turning_, to_pixels(*page.picture), *page.palette, picture_.factor);
    }
    return *trial_picture_;
}

const StopPicture::Shown* EncyclopediaScreen::trial_shown() {
    if (motion_ == Motion::still && trial_on()) {
        return &trial_picture().still();
    }
    return (motion_ == Motion::fades_out || motion_ == Motion::fades_in) && trial_on()
               ? &trial_picture().fade(turning_->frame_at(step_), faded_)
               : nullptr;
}

// Only the open page has its frames in memory. It begins with the one that is nearest to the view of the still picture.
// What a page shows while the pictures are held is decided here (Q155): the turning one, so that nothing jumps. Without
// it (`turning_` null while `moving_` is false, asked again by look_at_motion) it would be the still picture.
void EncyclopediaScreen::find_turning() {
    const BookPage* const page = page_ ? &book_->pages[*page_] : nullptr;
    moving_ = pictures_move();
    turning_ = page != nullptr && page->turns > 0 && turning_source_ ? turning_source_(page->turns) : nullptr;
    step_ = turning_ && page->picture && page->palette
                ? nearest_frame(*turning_, to_pixels(*page->picture), *page->palette)
                : 0;
    trial_picture_.reset();
    motion_ = moving_ ? Motion::turns : trial_on() ? Motion::still : Motion::held;
    faded_ = motion_ == Motion::still ? StopPicture::kFadeTicks : 0;
    stale_ = true;
}

std::optional<std::size_t> EncyclopediaScreen::turning_frame() const {
    if (!turning_ || turning_->frames.empty() || motion_ == Motion::still) {
        return std::nullopt;
    }
    return turning_->frame_at(step_);
}

bool EncyclopediaScreen::has_motion_switch() const {
    return turning_ && motion_switch_.press && !access_look().calm && (!motion_switch_.there || motion_switch_.there());
}

// At the right edge of the third column, on the page left of the picture; it moves with the page as the picture does.
std::optional<render::Rect> EncyclopediaScreen::motion_rect() const {
    if (!has_motion_switch() || picture_.image.empty()) {
        return std::nullopt;
    }
    const std::int32_t up = static_cast<std::int32_t>(page_scroll_.first()) * kBookLine;
    const std::int32_t x = beside() ? layout_.side.x + layout_.side.w - kMotion.w : picture_.at.x - kMotionRoom;
    const render::Rect out{x, picture_.at.y - up, kMotion.w, kMotion.h};
    return out.y >= layout_.page.y ? std::optional{out} : std::nullopt;
}

void EncyclopediaScreen::press_motion() {
    OPENMOO2_LOG_DEBUG("ui", "encyclopedia: the button {} the pictures", moving_ ? "holds" : "turns");
    motion_switch_.press();
    look_at_motion();
}

// Shows a page from its top and marks it in the list.
void EncyclopediaScreen::show(std::size_t page) {
    page_ = page;
    find_links();
    find_turning();
    if (part_ == BookPart::links || part_ == BookPart::motion ||
        part_ == BookPart::mine) {  // gone, or scrolled out of sight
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
        untouched_ = false;
        show_focus();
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
    mark_open_page();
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
    if ((motion_ == Motion::turns || motion_ == Motion::runs_on) && turning_ && !turning_->frames.empty() &&
        clock_.tick()) {
        step_ = (step_ + 1) % turning_->round();
    }
    if (motion_ == Motion::runs_on && turning_->frame_at(step_) == trial_picture().nearest()) {
        motion_ = Motion::fades_out;
    } else if (motion_ == Motion::fades_out && ++faded_ >= StopPicture::kFadeTicks) {
        motion_ = Motion::still;
    } else if (motion_ == Motion::fades_in && --faded_ <= 0) {
        motion_ = Motion::turns;
    }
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
    if (part_ == BookPart::buttons && !buttons_.enabled(part_at_)) {
        part_ = BookPart::list;  // the lit button is dead now
    }
    if (query_.empty() && book_->pages[page].area != area_) {
        area_ = book_->pages[page].area;
        refilter();
    }
    show(page);
    return Transition::stay();
}

// The next part of the window that has something to press; the light begins at the chosen chapter, else at the first.
void EncyclopediaScreen::next_part(bool back) {
    constexpr int kParts = 6;
    do {
        part_ = static_cast<BookPart>((static_cast<int>(part_) + (back ? kParts - 1 : 1)) % kParts);
    } while ((part_ == BookPart::links && link_count() == 0) || (part_ == BookPart::motion && !has_motion_switch()) ||
             (part_ == BookPart::mine && (list_.empty() || !list_.front().mine)));
    if (part_ == BookPart::mine) {
        list_scroll_.show(0);
    }
    if (part_ == BookPart::motion) {
        page_scroll_.scroll_to(0);  // the picture stands at the top
    }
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
    const std::vector<Row>& rows = link_rows();
    const auto at = std::ranges::find_if(
        rows, [this](const Row& row) { return row.kind == Row::Kind::link && row.link == part_at_; });
    return at == rows.end() ? std::nullopt : std::optional{static_cast<std::size_t>(at - rows.begin())};
}

// Enter: what is lit. Something that was scrolled out of sight only comes back.
Transition EncyclopediaScreen::press_part() {
    switch (part_) {
        case BookPart::list:
            if (focus_ < shown_.size()) {
                const bool seen = list_scroll_.nearest_seen(row_of_[focus_]) == row_of_[focus_];
                show_focus();
                if (seen) {
                    open(shown_[focus_]);
                }
            }
            break;
        case BookPart::links:
            if (const auto row = link_row(); row && page_scroll_.nearest_seen(*row) != *row) {
                page_scroll_.show(*row);
            } else if (part_at_ < link_count()) {
                open(links_[part_at_].page);
            }
            break;
        case BookPart::motion:
            if (motion_rect()) {
                press_motion();
            } else {
                page_scroll_.scroll_to(0);
            }
            break;
        case BookPart::chapters:
            choose_area(static_cast<BookArea>(part_at_));
            break;
        case BookPart::mine:
            switch_mine();
            part_ = BookPart::mine;
            break;
        case BookPart::buttons:
            return press_button(part_at_);
    }
    return Transition::stay();
}

// Back, Tech tree, Close.
Transition EncyclopediaScreen::press_button(std::size_t button) {
    if (button == 0) {
        return back();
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
            if (part_ == BookPart::buttons || part_ == BookPart::chapters) {
                (void)step_part(1);
                return Transition::stay();
            }
            break;
        case Key::left:
            if (part_ == BookPart::buttons || part_ == BookPart::chapters) {
                (void)step_part(-1);
                return Transition::stay();
            }
            if (!query_.empty()) {  // in a search it moves the cursor
                edit_.key(query_, e, own_text_rule(text_tools(), kQueryMax), text_tools());
                return Transition::stay();
            }
            return e.repeat ? Transition::stay() : back();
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
            // The list has been made anew without the open page: no entry of it is open yet, so Down begins with the
            // first one (#2487).
            if (e.key == Key::down && untouched_) {
                show_focus();
                open(shown_.front());
                return Transition::stay();
            }
            focus_ = e.key == Key::up     ? focus_ - (focus_ > 0 ? 1 : 0)
                     : e.key == Key::down ? std::min(focus_ + 1, last)
                     : e.key == Key::home ? 0
                                          : last;
            show_focus();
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
        return e.repeat ? Transition::stay() : back();  // held down it only empties the search (#2555)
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
    if (at.y < layout_.list.y || !list_line(0).contains({at.x, layout_.list.y})) {  // the whole line, with its arrow
        return std::nullopt;
    }
    const auto visible = static_cast<std::size_t>((at.y - layout_.list.y) / kBookRow);
    const std::size_t row = list_scroll_.first() + visible;
    return visible < layout_.list_rows && row < list_.size() ? list_[row].entry : std::nullopt;
}

std::optional<render::Rect> EncyclopediaScreen::entry_rect(std::size_t entry) const {
    if (entry >= row_of_.size() || row_of_[entry] < list_scroll_.first() ||
        row_of_[entry] - list_scroll_.first() >= layout_.list_rows) {
        return std::nullopt;
    }
    return list_line(row_of_[entry] - list_scroll_.first());
}

std::optional<render::Rect> EncyclopediaScreen::heading_rect(int group) const {
    for (std::size_t v = 0; v < layout_.list_rows && list_scroll_.first() + v < list_.size(); ++v) {
        const ListRow& row = list_[list_scroll_.first() + v];
        if (!row.entry && row.group == group) {
            return list_line(v);
        }
    }
    return std::nullopt;
}

render::Rect EncyclopediaScreen::list_line(std::size_t visible) const noexcept {
    const std::int32_t left = layout_.panel.list().x;
    const std::int32_t right = list_scroll_.scrolls() ? layout_.entry_bar.x : divider_of(layout_.page);
    return {left, layout_.list.y + static_cast<std::int32_t>(visible) * kBookRow, right - left, kBookRow};
}

std::optional<BookArea> EncyclopediaScreen::area_at(render::Point at) const noexcept {
    for (std::size_t a = 0; a < kBookAreaCount; ++a) {
        if (layout_.areas[a].contains(at)) {
            return static_cast<BookArea>(a);
        }
    }
    return std::nullopt;
}

// A long link takes more than one row.
std::optional<render::Rect> EncyclopediaScreen::link_rect(std::size_t n) const {
    const std::vector<Row>& rows = link_rows();
    const render::Rect& column = link_column();
    std::optional<render::Rect> out;
    for (std::size_t v = 0; v < layout_.page_rows && page_scroll_.first() + v < rows.size(); ++v) {
        const Row& row = rows[page_scroll_.first() + v];
        if (row.kind != Row::Kind::link || row.link != n) {
            continue;
        }
        if (out) {
            out->h += kBookLine;
        } else {
            out = {column.x, column.y + static_cast<std::int32_t>(v) * kBookLine, column.w, kBookLine};
        }
    }
    return out;
}

std::optional<std::size_t> EncyclopediaScreen::link_at(render::Point at) const noexcept {
    const std::vector<Row>& rows = link_rows();
    const render::Rect& column = link_column();
    if (!column.contains(at)) {
        return std::nullopt;
    }
    const std::size_t i = page_scroll_.first() + static_cast<std::size_t>((at.y - column.y) / kBookLine);
    if (i < rows.size() && rows[i].kind == Row::Kind::link) {
        return rows[i].link;
    }
    return std::nullopt;
}

// Buttons, wheel, scroll bars and clicks; a right click goes back.
Transition EncyclopediaScreen::handle(const InputEvent& e) {
    look_at_language();
    look_at_hides();
    look_at_motion();
    if (e.type == InputEvent::Type::key_down) {
        by_pointer_ = false;
        return key(e);
    }
    const bool down = e.type == InputEvent::Type::mouse_down;
    const bool second = down && e.button == MouseButton::left && e.clicks > 1 && !clicked_here_;
    clicked_here_ = clicked_here_ || down;
    if (second) {  // Close lies where CODEX of the information screen was
        OPENMOO2_LOG_DEBUG("ui", "encyclopedia: the second half of a double click on what opened it");
        return Transition::stay();
    }
    if (e.type != InputEvent::Type::mouse_move || e.pos != mouse_) {
        by_pointer_ = true;
        part_ = BookPart::list;  // the mouse takes the light away, and Enter must not press what is not lit
    }
    mouse_ = e.pos;
    const FieldPlace line{query_at_, layout_.search.x + layout_.search.w - query_at_.x};
    if (edit_.mouse(e, search_field(), query_, [&](render::Point at) {
            return typed_line_at(line, query_, edit_, look_width(art_ ? art_->fonts.get() : nullptr, book_look::kValue),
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
    if (const auto mine = mine_rect(); mine && mine->contains(e.pos)) {
        switch_mine();
    } else if (const auto motion = motion_rect(); motion && motion->contains(e.pos)) {
        press_motion();
    } else if (const auto area = area_at(e.pos)) {
        choose_area(*area);
    } else if (const auto row = list_row_at(e.pos)) {
        focus_ = *row;
        open(shown_[*row]);
    } else if (const auto link = link_at(e.pos); link && page_) {
        open(links_[*link].page);
    }
    return Transition::stay();
}

// Buttons and rows sound.
ClickSound EncyclopediaScreen::click_sound(render::Point at) const {
    if (buttons_.at(at)) {
        return ClickSound::button;
    }
    const auto in = [at](const std::optional<render::Rect>& place) { return place && place->contains(at); };
    return area_at(at) || list_row_at(at) || link_at(at) || in(mine_rect()) || in(motion_rect()) ? ClickSound::field
                                                                                                 : ClickSound::none;
}

// The picture on the page at its right edge, or in the third column in the middle and as large as the links leave room.
std::int32_t EncyclopediaScreen::layout_picture(const BookPage& page, std::size_t below) {
    picture_ = {};
    if (turning_) {
        picture_.image = turning_->frames.front();  // for its size; the frame is chosen when it is drawn
    } else if (page.picture) {
        picture_.image = to_pixels(*page.picture);
    } else {
        return 0;
    }
    if (!beside()) {
        picture_.at = {layout_.page.x + layout_.page.w - picture_.image.size.w, layout_.page.y};
        return rows_of(picture_.image.size.h) + 1;
    }
    const render::Rect seen =
        turning_ ? render::Rect{0, 0, picture_.image.size.w, picture_.image.size.h} : visible_part(picture_.image);
    if (seen.w == 0) {
        picture_ = {};
        return 0;
    }
    picture_.image = cropped(picture_.image, seen);
    const auto left = static_cast<std::int32_t>(layout_.page_rows) - static_cast<std::int32_t>(below);
    const std::int32_t room = layout_.side.w - (turning_ ? kMotionRoom : 0);
    while (picture_.factor < kMostPicture && seen.w * (picture_.factor + 1) <= room &&
           rows_of(seen.h * (picture_.factor + 1)) + 1 <= left) {
        ++picture_.factor;
    }
    const std::int32_t wide = seen.w * picture_.factor;  // in the middle, or as far to the left as the button needs
    picture_.at = {layout_.side.x + std::min((layout_.side.w - wide) / 2, std::max(room - wide, 0)), layout_.side.y};
    return rows_of(seen.h * picture_.factor) + 1;
}

// Wraps the page into rows: title, facts, text; the picture and the links beside them or on the page.
void EncyclopediaScreen::layout_rows(const NativePainter& painter) {
    rows_.clear();
    side_.clear();
    picture_ = {};
    stale_ = false;
    if (!page_ || !art_->fonts) {
        page_scroll_.set_total(0);
        return;
    }
    const BookPage& p = book_->pages[*page_];
    const std::int32_t width = layout_.page.w;
    // The links first: they say how much room the picture has.
    std::vector<Row> links;
    if (!links_.empty()) {
        constexpr Bilingual kSee{"See also:", "Siehe auch:"};
        links.push_back({.kind = Row::Kind::heading, .first = render::utf8_to_font_text(kSee.in(language_))});
        const std::int32_t room = link_column().w - kLinkIndent;
        for (std::size_t i = 0; i < links_.size(); ++i) {
            bool first = true;  // the sign stands at the first line only
            for (std::string& line : value_lines(links_[i].label, room, room, [&](std::string_view text) {
                     return painter.line_width(book_look::kEntry, text);
                 })) {
                links.push_back(
                    {.kind = Row::Kind::link,
                     // As a text of ours: French, Spanish and Italian fonts have a letter on the code of ">" (#2539).
                     .first = first ? render::utf8_to_font_text(">") : std::string{},
                     .second = std::move(line),
                     .link = i});
                first = false;
            }
        }
    }
    std::int32_t under = layout_picture(p, links.size());  // rows the picture covers
    const std::int32_t button = turning_ && !beside() ? kMotionRoom : 0;
    // On the page a wide picture gives way to a long name and begins below it.
    if (!beside() && !picture_.image.empty() &&
        painter.line_width(kTitle, p.name) + kValueGap > picture_.at.x - button - layout_.page.x) {
        constexpr std::int32_t kTitleRows = 2;
        picture_.at.y += kTitleRows * kBookLine;
        under += kTitleRows;
    }
    rows_.push_back({.kind = Row::Kind::title, .first = p.name});
    // Beside the picture the lines are narrower.
    const std::int32_t room_beside =
        beside() || picture_.image.empty()
            ? width
            : width - picture_.image.size.w + (turning_ ? 0 : visible_part(picture_.image).x) - button - kValueGap;
    rows_.push_back({});
    for (const BookFact& fact : p.facts) {
        const std::int32_t room = room_beside - painter.line_width(book_look::kLabel, fact.label) - kValueGap;
        bool first = true;
        for (std::string& line : value_lines(fact.value, room, room_beside - kValueIndent, [&](std::string_view text) {
                 return painter.line_width(book_look::kValue, text);
             })) {
            rows_.push_back(
                {.kind = Row::Kind::fact, .first = first ? fact.label : std::string{}, .second = std::move(line)});
            first = false;
        }
    }
    while (!beside() && static_cast<std::int32_t>(rows_.size()) < under) {
        rows_.push_back({});
    }
    if (!p.text.empty()) {
        if (rows_.back().kind != Row::Kind::gap || !beside()) {
            rows_.push_back({});
        }
        render::ParagraphStyle style;
        style.font = book_look::kText.font;
        style.outline_style = 0;
        for (const render::ParagraphLine& line : render::layout_paragraph(*art_->fonts, style, p.text, width).lines) {
            std::string words;
            for (const render::ParagraphRun& run : line.runs) {
                words += run.text;  // a divided word has its hyphen already (#877)
            }
            rows_.push_back({.kind = Row::Kind::text, .first = words});
        }
    }
    if (beside()) {
        side_.resize(static_cast<std::size_t>(under));
    } else if (!links.empty()) {
        rows_.push_back({});
    }
    std::ranges::move(links, std::back_inserter(beside() ? side_ : rows_));
    const std::size_t first = page_scroll_.first();
    page_scroll_.set_total(std::max(rows_.size(), side_.size()));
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

// The signs in front of the links, one for each link that has one.
std::vector<std::string> EncyclopediaScreen::link_marks() const {
    std::vector<std::string> out;
    for (const Row& row : link_rows()) {
        if (row.kind == Row::Kind::link && !row.first.empty()) {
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
    out.light = MarkLight::green;
    if (part_ == BookPart::links) {
        out.chosen = link_rect(part_at_);
        return out;
    }
    if (part_ == BookPart::motion) {
        out.chosen = motion_rect();
        return out;
    }
    if (part_ == BookPart::chapters) {
        out.chosen = layout_.areas.at(part_at_);
        return out;
    }
    if (part_ == BookPart::mine) {
        out.chosen = mine_rect();
        return out;
    }
    if (part_ == BookPart::buttons) {
        out.chosen = buttons_.rect(part_at_);
        out.light = MarkLight::metal;  // grey plates with a dark word, which green light would colour (#2546)
        return out;
    }
    out.chosen = entry_rect(focus_);
    return out;
}

// A row of the page or of the column beside it.
void EncyclopediaScreen::draw_row(NativePainter& painter, const Row& row, const render::Rect& place,
                                  bool glowing) const {
    const render::Point at{place.x, place.y};
    switch (row.kind) {
        case Row::Kind::title:
            painter.line(kTitle, at, row.first);
            break;
        case Row::Kind::fact: {
            painter.line(book_look::kLabel, at, row.first);
            const std::int32_t label =
                row.first.empty() ? kValueIndent : painter.line_width(book_look::kLabel, row.first) + kValueGap;
            painter.line(book_look::kValue, {at.x + label, at.y}, row.second);
            break;
        }
        case Row::Kind::text:
            painter.line(book_look::kText, at, row.first);
            break;
        case Row::Kind::heading:
            painter.line(book_look::kDim, at, row.first);
            break;
        case Row::Kind::link: {
            if (glowing) {
                book_look::draw_glow(painter, {place.x - 4, place.y - 1, place.w + 8, place.h});
            }
            const TextLook& look =
                glowing ? book_look::kGlowing : entry_look(book_->pages[links_[row.link].page].state);
            painter.line(look, {at.x + 2, at.y}, row.first);
            painter.line(look, {at.x + kLinkIndent, at.y}, row.second);
            break;
        }
        case Row::Kind::gap:
            break;
    }
}

// The picture moves with the rows of the page; what leaves the page is cut off.
void EncyclopediaScreen::draw_picture(Surface& surface, const StopPicture::Shown* shown) const {
    const auto frame = turning_frame();
    const PixelImage& image = shown != nullptr ? shown->image : frame ? turning_->frames[*frame] : picture_.image;
    const std::int32_t up = static_cast<std::int32_t>(page_scroll_.first()) * kBookLine;
    const std::int32_t factor = shown != nullptr ? 1 : picture_.factor;  // the trial's are made in the right size
    render::Framebuffer8& s = surface.pixels();
    const std::span<std::uint8_t> out = s.pixels();
    const std::int32_t top = std::max(layout_.page.y, 0);
    const std::int32_t bottom = std::min(layout_.page.y + layout_.page.h, s.height());
    // Row by row into the frame buffer: a turning picture is drawn all the time.
    for (std::int32_t y = std::max(picture_.at.y - up, top); y < bottom; ++y) {
        const std::int32_t row = (y - picture_.at.y + up) / factor;
        if (row >= image.size.h) {
            break;
        }
        for (std::int32_t x = 0; x < image.size.w * factor; ++x) {
            const std::int16_t colour = image.at(x / factor, row);
            const std::int32_t column = picture_.at.x + x;
            if (colour != PixelImage::kClear && column >= 0 && column < s.width()) {
                out[static_cast<std::size_t>(y) * static_cast<std::size_t>(s.width()) +
                    static_cast<std::size_t>(column)] = static_cast<std::uint8_t>(colour);
            }
        }
    }
}

// The arrow of an entry: it grows out of the dark below its heading, or from the upper edge while that is out of sight,
// turns round a soft corner and ends in a full head. Without a group only its last part is there.
void EncyclopediaScreen::draw_arrow(NativePainter& painter, std::size_t entry, bool chosen) const {
    const auto line = entry_rect(entry);
    if (!line) {
        return;
    }
    constexpr std::int32_t kStem = 10;  // from the edge of the field
    constexpr std::int32_t kHead = 4;
    const std::span<const formats::Vga6> ramp = chosen ? std::span<const formats::Vga6>{book_look::kArrowOpen}
                                                       : std::span<const formats::Vga6>{book_look::kArrow};
    const std::int32_t x = line->x + kStem;
    const std::int32_t y = line->y + kBookRow / 2 - 1;
    const std::int32_t tip = layout_.list.x - 2;
    render::Framebuffer8& s = painter.surface().pixels();
    const std::uint8_t bright = painter.colour(ramp.back());
    const std::uint8_t soft = painter.colour(ramp.front());
    if (const int group = list_[row_of_[entry]].group; group >= 0) {
        const auto heading = heading_rect(group);
        const std::int32_t top = heading ? heading->y + kBookRow - 1 : layout_.list.y;
        const std::int32_t length = std::max(y - 1 - top, 1);
        for (std::int32_t at = top; at < y - 1; ++at) {
            const auto step = static_cast<std::size_t>((at - top) * static_cast<std::int32_t>(ramp.size()) / length);
            if (step > 0) {
                s.fill_rect({x - 1, at, 3, 1}, soft);
            }
            s.fill_rect({x, at, 1, 1}, painter.colour(ramp[step]));
        }
        s.fill_rect({x + 1, y - 1, 1, 1}, bright);
    }
    s.fill_rect({x + 2, y - 1, tip - kHead - x - 2, 3}, soft);
    s.fill_rect({x + 2, y, tip - kHead - x - 2, 1}, bright);
    for (std::int32_t d = 0; d < kHead; ++d) {
        s.fill_rect({tip - kHead + d, y - (kHead - 1) + d, 1, 2 * (kHead - d) - 1}, bright);
    }
}

// The switch: a small box, filled while it is on, and its words.
void EncyclopediaScreen::draw_mine(NativePainter& painter, const render::Rect& line) const {
    constexpr Bilingual kMine{"Only what you have", "Nur was du hast"};
    constexpr std::int32_t kBox = 7;
    const bool glowing = line.contains(pointed());
    if (glowing) {
        book_look::draw_glow(painter, line);
    }
    const TextLook& look = glowing ? book_look::kGlowing : mine_ ? book_look::kHave : book_look::kLabel;
    render::Framebuffer8& s = painter.surface().pixels();
    const render::Rect box{layout_.search.x, line.y + 4, kBox, kBox};
    s.fill_rect(box, painter.colour(look.body));
    s.fill_rect({box.x + 1, box.y + 1, kBox - 2, kBox - 2}, 0);
    if (mine_) {
        s.fill_rect({box.x + 2, box.y + 2, kBox - 4, kBox - 4}, painter.colour(look.body));
    }
    painter.text(look, {box.x + kBox + 5, line.y + 2}, kMine.in(language_));
}

// The button beside the picture with the usual signs: a square holds it, a triangle lets it go on.
void EncyclopediaScreen::draw_motion(NativePainter& painter) const {
    const auto place = motion_rect();
    if (!place) {
        return;
    }
    const bool glowing = place->contains(pointed());
    const TextLook& look = glowing ? book_look::kGlowing : book_look::kEntry;
    render::Framebuffer8& s = painter.surface().pixels();
    s.fill_rect(*place, painter.colour(look.body));
    s.fill_rect({place->x + 1, place->y + 1, place->w - 2, place->h - 2},
                glowing ? painter.colour(book_look::kBand) : std::uint8_t{0});
    constexpr std::array<std::int32_t, 7> kTriangle{1, 3, 5, 7, 5, 3, 1};
    for (std::size_t row = 0; row < kTriangle.size(); ++row) {
        const std::int32_t wide = moving_ ? 7 : kTriangle[row];
        s.fill_rect({place->x + 4, place->y + 3 + static_cast<std::int32_t>(row), wide, 1}, painter.colour(look.body));
    }
}

// The headings and entries in sight, then the arrows to the entry under the pointer and to the open one.
void EncyclopediaScreen::draw_list(NativePainter& painter) {
    const auto fitted = [&painter](const TextLook& look, std::string name, std::int32_t room) {
        if (painter.line_width(look, name) > room) {  // dots say that the name goes on (#1843)
            while (!name.empty() && painter.line_width(look, name + "...") > room) {
                name.pop_back();
            }
            name += "...";
        }
        return name;
    };
    const auto under = list_row_at(pointed());
    std::optional<std::size_t> open;
    for (std::size_t v = 0; v < layout_.list_rows && list_scroll_.first() + v < list_.size(); ++v) {
        const ListRow& row = list_[list_scroll_.first() + v];
        const std::int32_t y = layout_.list.y + static_cast<std::int32_t>(v) * kBookRow;
        if (row.mine) {
            draw_mine(painter, list_line(v));
            continue;
        }
        if (!row.entry) {
            const std::int32_t x = layout_.search.x;
            painter.line(book_look::kHeading, {x, y + 2},
                         fitted(book_look::kHeading, book_->groups.at(static_cast<std::size_t>(row.group)),
                                layout_.list.x + layout_.list.w - x));
            continue;
        }
        const std::size_t page = shown_[*row.entry];
        const bool glowing = under == row.entry;
        if (glowing) {
            const render::Rect whole = list_line(v);
            book_look::draw_glow(painter, {layout_.list.x - 2, y, whole.x + whole.w - layout_.list.x + 2, kBookRow});
        }
        if (page == page_) {
            open = row.entry;
        }
        const TextLook& look = glowing         ? book_look::kGlowing
                               : page == page_ ? book_look::kOpen
                                               : entry_look(book_->pages[page].state);
        painter.line(look, {layout_.list.x, y + 2}, fitted(look, book_->pages[page].name, layout_.list.w));
    }
    if (under && under != open) {
        draw_arrow(painter, *under, false);
    }
    if (open) {
        draw_arrow(painter, *open, true);
    }
}

// Draws the window.
void EncyclopediaScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    look_at_language();
    look_at_hides();
    look_at_motion();
    const MetalArt& art = *art_;
    surface.clear_clip();
    surface.set_palette(art.palette);
    const BookPage* page = page_ ? &book_->pages[*page_] : nullptr;
    if (stale_ && trial_on()) {  // the trial needs to know how large the picture is shown
        layout_rows(NativePainter(surface, art.palette, art.fonts.get()));
    }
    // The picture's colours come first: the painter looks for those of the window among all that are there.
    const StopPicture::Shown* const shown = trial_shown();
    if (shown != nullptr) {
        surface.apply(shown->palette);
    } else if (turning_) {
        surface.apply(turning_->palette);
    } else if (page != nullptr && page->palette) {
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
        layout_.search.x + painter.text(book_look::kDim, {layout_.search.x, layout_.search.y}, kFind.in(language_));
    query_at_ = {typed + 4, layout_.search.y};
    // The line of the field shows how much room there is.
    surface.pixels().fill_rect(
        {query_at_.x - 1, layout_.search.y + 11, layout_.search.x + layout_.search.w - query_at_.x + 1, 1},
        painter.colour(book_look::kNotYet.body));
    draw_typed_line(painter, book_look::kValue, {query_at_, layout_.search.x + layout_.search.w - query_at_.x}, query_,
                    edit_);
    // The chosen area is lit and has a line below its word, so that it is seen without its colour, too.
    for (std::size_t a = 0; a < kBookAreaCount; ++a) {
        const bool chosen = query_.empty() && a == static_cast<std::size_t>(area_);
        const render::Rect& place = layout_.areas[a];
        const bool glowing = area_at(pointed()) == static_cast<BookArea>(a);
        if (glowing) {
            book_look::draw_glow(painter, {place.x + 2, place.y - 1, place.w - 4, place.h + 2});
        }
        const TextLook& look = glowing ? book_look::kGlowing : chosen ? book_look::kOpen : book_look::kEntry;
        const std::int32_t width = painter.text(look, {place.x + place.w / 2, place.y + 2},
                                                book_area_word(static_cast<BookArea>(a), language_), TextPlace::centre);
        if (chosen) {
            surface.pixels().fill_rect({place.x + (place.w - width) / 2, place.y + place.h, width, 1},
                                       painter.colour(book_look::kAccent));
        }
    }
    draw_metal_rule(painter, art, layout_.panel, layout_.rule_y);
    const render::Rect field = layout_.panel.list();
    for (const render::Rect& column : {layout_.page, layout_.side}) {
        if (column.w > 0) {
            draw_upright_rule(painter, art, divider_of(column), layout_.rule_y + 3, field.y + field.h);
        }
    }
    draw_list(painter);
    if (shown_.empty()) {
        constexpr Bilingual kNone{"Nothing found.", "Nichts gefunden."};
        constexpr Bilingual kNotYet{"Nothing yet.", "Noch nichts."};  // everything of the area is hidden
        const std::int32_t below = list_.empty() ? 0 : kBookRow;      // the switch above it
        painter.text(book_look::kDim, {layout_.list.x, layout_.list.y + below + 2},
                     (query_.empty() ? kNotYet : kNone).in(language_));
    }
    draw_scroll_bar(surface, art.scroll, list_scroll_);

    draw_picture(surface, shown);
    draw_motion(painter);
    const auto link = link_at(pointed());
    for (std::size_t v = 0; v < layout_.page_rows; ++v) {
        const std::size_t i = page_scroll_.first() + v;
        const std::int32_t y = layout_.page.y + static_cast<std::int32_t>(v) * kBookLine;
        if (i < rows_.size()) {
            draw_row(painter, rows_[i], {layout_.page.x, y, layout_.page.w, kBookLine}, link == rows_[i].link);
        }
        if (i < side_.size()) {
            draw_row(painter, side_[i], {layout_.side.x, y, layout_.side.w, kBookLine}, link == side_[i].link);
        }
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
