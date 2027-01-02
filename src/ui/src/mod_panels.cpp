// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The panels of mods beside a screen: their place, their sheets, what a click does (mod_panels.hpp).
#include "openmoo2/ui/mod_panels.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "book_look.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::int32_t kWhoseRoom = 18;  // the button that folds the panel away stands behind the words
constexpr std::int32_t rule_down(bool large) noexcept {
    return mod_page_pitch(large) + 2;
}
constexpr std::int32_t kBelowRule = 8;  // to the first line of a block
constexpr std::int32_t kPartGap = 6;    // between two parts; the page has a whole line there
constexpr std::int32_t kBetween = 20;   // between two panels
constexpr std::int32_t kTop = 10;
constexpr std::int32_t kFooter = 20;
constexpr std::int32_t kOverX = 14;       // the panel over the picture stands beside its tab
constexpr std::int32_t kOverMargin = 24;  // and so far from the upper and lower edge at least
constexpr render::Size kButton{16, 16};
constexpr render::Size kGoalsButton{130, kMetalButtonHeight};
constexpr std::int32_t kGoalsFooter = 44;  // the button with its socket, and air above it
constexpr std::int32_t kBelowButtons = 4;

// Ground and edges, as the field of the metal dialogs.
constexpr formats::Vga6 kGround{6, 6, 8}, kEdgeLight{31, 31, 34}, kEdgeDark{13, 13, 16}, kArrow{34, 50, 24};
constexpr render::Rect kFieldTile{60, 60, 64, 64};  // plain dark field in the picture of the dialog

// A small triangle in a box of 8 dots, to the left or to the right.
void draw_arrow(NativePainter& painter, render::Point middle, bool right) {
    constexpr std::int32_t kHalf = 4;
    const std::uint8_t colour = painter.colour(kArrow);
    for (std::int32_t n = 0; n < kHalf; ++n) {
        const std::int32_t x = right ? middle.x + 1 - n : middle.x - 2 + n;
        painter.surface().pixels().fill_rect({x, middle.y - n, 1, 2 * n + 1}, colour);
    }
}

void draw_frame(NativePainter& painter, const render::Rect& box) {
    render::Framebuffer8& s = painter.surface().pixels();
    const std::uint8_t light = painter.colour(kEdgeLight), dark = painter.colour(kEdgeDark);
    s.fill_rect({box.x, box.y, box.w, 1}, light);
    s.fill_rect({box.x, box.y, 1, box.h}, light);
    s.fill_rect({box.x, box.y + box.h - 1, box.w, 1}, dark);
    s.fill_rect({box.x + box.w - 1, box.y, 1, box.h}, dark);
}

}  // namespace

std::optional<std::size_t> mod_panel_screen(std::string_view screen) noexcept {
    const auto at = std::ranges::find(kModPanelScreens, screen, &ModPanelScreen::screen);
    return at == kModPanelScreens.end() ? std::nullopt
                                        : std::optional{static_cast<std::size_t>(at - kModPanelScreens.begin())};
}

// A small plate with a green light in it, in the colours of the tab.
void draw_mod_sign(Surface& picture, std::int32_t factor, const MetalArt& art) {
    draw_over(picture, BoxScale::over(picture.pixels().size(), factor), [&art](Surface& boxes) {
        boxes.clear_clip();
        const NativePainter painter(boxes, art.palette, art.fonts.get());
        render::Framebuffer8& s = boxes.pixels();
        const render::Rect& t = kModSign;
        s.fill_rect(t, painter.colour(kEdgeLight));
        s.fill_rect({t.x, t.y + 1, t.w - 1, t.h - 2}, painter.colour(kGround));
        constexpr std::int32_t kHalf = 3;
        for (std::int32_t n = -kHalf; n <= kHalf; ++n) {  // a diamond
            const std::int32_t w = kHalf - (n < 0 ? -n : n);
            s.fill_rect({t.x + kHalf - w, t.y + t.h / 2 + n, 2 * w + 1, 1}, painter.colour(kArrow));
        }
    });
}

std::int32_t mod_panel_strip(render::Size stage, std::int32_t factor) noexcept {
    const std::int32_t strip = kModPanelWidth * std::max(factor, 1);
    const std::int32_t rest = stage.w - strip;
    return rest >= kScreenSize.w && rest * 3 >= stage.h * 4 ? strip : 0;
}

ModPanelBlock mod_panel_block(const ModPage& page, const LookWidth& measure, std::int32_t height) {
    const std::int32_t pitch = mod_page_pitch(page.large);
    std::int32_t y = rule_down(page.large) + kBelowRule;
    ModPanelBlock out{.whose = page.whose, .head = {.kind = ModPageRow::Kind::text, .large = page.large}, .height = y};
    TextLook head = book_look::kOpen;
    head.font = page.large ? std::max<std::size_t>(head.font, 3) : head.font;
    out.head.pieces.push_back(text_in_room(page.whose, head, kModPanelText - kWhoseRoom, measure));
    for (ModPageRow& row : mod_page_rows(page, kModPanelText, measure)) {
        if (row.kind == ModPageRow::Kind::rest) {
            continue;  // the buttons are as high as they are
        }
        if (row.kind == ModPageRow::Kind::gap) {
            y = out.lines.empty() ? y : out.height + kPartGap;  // one gap, however many parts have no line
            continue;
        }
        if (height > 0 && row.kind == ModPageRow::Kind::heading && !out.lines.empty() &&
            out.lines.back().row.kind != ModPageRow::Kind::heading) {
            y += kPartGap;  // the goals under it belong together
        }
        const bool full = height > 0 ? y + pitch > height : out.lines.size() == kModPanelLines;
        if (full && !out.lines.empty()) {  // one more than there is room for
            ModPageRow more{.kind = ModPageRow::Kind::text, .large = page.large};
            more.pieces.push_back({.x = 0, .text = "..."});
            out.lines.back().row = std::move(more);
            break;
        }
        const bool buttons = row.kind == ModPageRow::Kind::buttons;
        out.lines.push_back({.y = y, .row = std::move(row)});
        y += buttons ? kModPageButtonHeight + kBelowButtons : pitch;
        out.height = y;
    }
    return out;
}

std::vector<std::vector<std::size_t>> mod_panel_sheets(const std::vector<ModPanelBlock>& blocks, std::int32_t height) {
    std::vector<std::vector<std::size_t>> out;
    std::int32_t taken = 0;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        const std::int32_t more = blocks[i].height + (taken > 0 ? kBetween : 0);
        if (out.empty() || taken + more > height) {
            out.emplace_back();
            taken = blocks[i].height;
        } else {
            taken += more;
        }
        out.back().push_back(i);
    }
    return out;
}

void ModPanels::set_art(std::shared_ptr<const MetalArt> art) {
    if (art != art_) {
        art_ = std::move(art);
        stale_ = dirty_ = true;
    }
}

void ModPanels::close() noexcept {
    (strip_room_ > 0 ? folded_ : over_) = strip_room_ > 0;
    sheet_ = 0;
    dirty_ = true;
}

void ModPanels::set_goals(std::string button) {
    if (button != goals_button_) {
        goals_button_ = std::move(button);
        held_.reset();
        goals_click_ = false;
        stale_ = dirty_ = true;
    }
}

void ModPanels::look(std::string_view screen, bool on, bool free, render::Size stage, std::int32_t factor) {
    const auto place = mod_panel_screen(screen);
    on = on && place.has_value() && art_ != nullptr && (!goals() || mod_panel_strip(stage, factor) > 0);
    if (screen != screen_) {  // another screen begins without a panel over its picture
        screen_ = screen;
        over_ = false;
        sheet_ = 0;
        held_.reset();
        chosen_.reset();
    }
    dirty_ = dirty_ || on != on_ || free != free_;
    if (!free) {
        held_.reset();
        held_button_.reset();
        chosen_.reset();  // an Enter behind a box must not press it once more
    }
    on_ = on;
    free_ = free;
    if (!on) {  // nothing of it costs anything then
        strip_ = strip_room_ = 0;
        pages_.clear();
        blocks_.clear();
        sheets_.clear();
        number_ = 0;
        return;
    }
    tab_y_ = kModPanelScreens[*place].tab_y;
    factor = std::max(factor, 1);
    if (stage != stage_ || factor != factor_) {
        stage_ = stage;
        factor_ = factor;
        stale_ = dirty_ = true;
    }
    strip_room_ = mod_panel_strip(stage, factor);
    strip_ = open() && strip_room_ > 0 ? strip_room_ : 0;
}

void ModPanels::set_pages(std::vector<ModPage> pages, std::uint64_t number) {
    if (number == number_) {
        return;
    }
    number_ = number;
    pages_ = std::move(pages);
    held_button_.reset();
    if (chosen_ && (chosen_->page >= pages_.size() || chosen_->part >= pages_[chosen_->page].parts.size() ||
                    pages_[chosen_->page].parts[chosen_->part].kind != ModPagePart::Kind::button)) {
        chosen_.reset();
    }
    stale_ = dirty_ = true;
}

// The blocks in lines, and how many of them one sheet holds.
void ModPanels::lay_out() {
    if (!std::exchange(stale_, false) || !art_) {
        return;
    }
    Surface letters;  // only to measure them
    const NativePainter painter(letters, art_->palette, art_->fonts.get());
    const LookWidth measure = [&painter](const TextLook& look, std::string_view text) {
        return painter.width(look, text);
    };
    blocks_.clear();
    const std::int32_t height = goals() ? stage_.h / factor_ - 2 * kTop - kGoalsFooter : 0;
    for (const ModPage& page : pages_) {
        blocks_.push_back(mod_panel_block(page, measure, height));
    }
    const std::int32_t room = stage_.h / factor_ - 2 * kTop - (strip_room_ > 0 ? 0 : 2 * kOverMargin);
    sheets_ = mod_panel_sheets(blocks_, room);
    if (sheets_.size() > 1) {
        sheets_ = mod_panel_sheets(blocks_, room - kFooter);
    }
    sheet_ = sheets_.empty() ? 0 : std::min(sheet_, sheets_.size() - 1);
}

bool ModPanels::next() {
    if (!on_ || !free_) {
        return false;
    }
    chosen_.reset();  // its button may stand on the sheet that goes: Enter must not press what nobody sees
    lay_out();
    if (!open()) {
        (strip_room_ > 0 ? folded_ : over_) = strip_room_ <= 0;
        sheet_ = 0;
    } else if (sheet_ + 1 < sheets_.size()) {
        ++sheet_;
    } else {
        close();
    }
    dirty_ = true;
    return true;
}

// The next button of this sheet for the keys, round the end.
void ModPanels::choose_button() {
    lay_out();
    std::vector<PageButton> all;
    for (std::size_t i = 0; sheet_ < sheets_.size() && i < sheets_[sheet_].size(); ++i) {
        const std::size_t page = sheets_[sheet_][i];
        for (const ModPanelBlock::Line& line : blocks_[page].lines) {
            for (const ModPageRow::Button& b : line.row.buttons) {
                all.push_back({.page = page, .part = b.part});
            }
        }
    }
    const auto at = chosen_ ? std::ranges::find(all, *chosen_) : all.end();
    chosen_ =
        all.empty() ? std::nullopt : std::optional{at == all.end() || at + 1 == all.end() ? all.front() : *(at + 1)};
}

bool ModPanels::key(const InputEvent& e) {
    if (e.type != InputEvent::Type::key_down || !on_ || !free_) {
        return false;
    }
    if (e.key == Key::tab && e.shift && !e.ctrl && !e.alt && open()) {
        const auto before = chosen_;
        choose_button();
        dirty_ = true;
        return chosen_.has_value() || before.has_value();
    }
    if (chosen_ && open() && e.key == Key::enter) {
        if (!e.repeat && press_) {
            const PageButton pressed = *std::exchange(chosen_, std::nullopt);
            dirty_ = true;
            press_(pressed.page, pressed.part);
        }
        return true;
    }
    const bool had = std::exchange(chosen_, std::nullopt).has_value();
    dirty_ = dirty_ || had;
    if (e.key != Key::escape) {
        return false;
    }
    if (strip_room_ <= 0 && over_) {
        close();
        return true;
    }
    return had;
}

std::optional<render::Rect> ModPanels::tab() const noexcept {
    if (!on_ || !free_ || strip_ > 0) {
        return std::nullopt;
    }
    return render::Rect{0, tab_y_, kModPanelTab.w, kModPanelTab.h};
}

std::optional<render::Rect> ModPanels::body() const noexcept {
    if (!on_ || !open()) {
        return std::nullopt;
    }
    const std::int32_t height = stage_.h / factor_;
    if (strip_ > 0) {
        return render::Rect{0, 0, kModPanelWidth, height};
    }
    if (!free_ || sheets_.empty()) {
        return std::nullopt;
    }
    std::int32_t all = 2 * kTop + (sheets_.size() > 1 ? kFooter : 0);
    for (const std::size_t b : sheets_[sheet_]) {
        all += blocks_[b].height + (b == sheets_[sheet_].front() ? 0 : kBetween);
    }
    const std::int32_t most = std::max(height - kOverMargin - all, kOverMargin);
    return render::Rect{kOverX, std::clamp(tab_y_ + kModPanelTab.h / 2 - all / 2, kOverMargin, most), kModPanelWidth,
                        all};
}

render::Rect ModPanels::fold_button() const noexcept {
    const auto box = body();
    return box ? render::Rect{box->x + box->w - kModPanelPad / 2 - kButton.w, box->y + kTop - 3, kButton.w, kButton.h}
               : render::Rect{};
}

render::Rect ModPanels::more_button() const noexcept {
    const auto box = body();
    return box && sheets_.size() > 1
               ? render::Rect{box->x + kModPanelPad, box->y + box->h - kTop - kFooter + 4, kModPanelText, kFooter - 4}
               : render::Rect{};
}

render::Rect ModPanels::goals_button() const noexcept {
    const auto box = goals() && strip_ > 0 ? body() : std::nullopt;
    return box ? render::Rect{box->x + (box->w - kGoalsButton.w) / 2, box->y + box->h - kTop - 4 - kGoalsButton.h,
                              kGoalsButton.w, kGoalsButton.h}
               : render::Rect{};
}

// The button under a place in dots of the boxes.
std::optional<ModPanels::PageButton> ModPanels::button_at(render::Point at) const noexcept {
    const auto box = free_ && !stale_ ? body() : std::nullopt;
    if (!box || sheet_ >= sheets_.size()) {
        return std::nullopt;
    }
    std::int32_t y = box->y + kTop;
    for (const std::size_t b : sheets_[sheet_]) {
        for (const ModPanelBlock::Line& line : blocks_[b].lines) {
            if (const auto part = mod_page_button_at(line.row, {at.x - box->x - kModPanelPad, at.y - y - line.y})) {
                return PageButton{.page = b, .part = *part};
            }
        }
        y += blocks_[b].height + kBetween;
    }
    return std::nullopt;
}

std::optional<ModPanels::Part> ModPanels::part_at(render::Point at) const noexcept {
    if (goals_button().contains(at)) {
        return Part::goals;
    }
    if (fold_button().contains(at)) {
        return Part::fold;
    }
    if (more_button().contains(at)) {
        return Part::next;
    }
    if (const auto box = body(); box && box->contains(at)) {
        return button_at(at) ? Part::button : Part::body;
    }
    if (const auto t = tab(); t && t->contains(at)) {
        return Part::tab;
    }
    return std::nullopt;
}

render::Point ModPanels::in_dots(render::Point stage, render::Point picture) const noexcept {
    return strip_ > 0 ? render::Point{stage.x / factor_, stage.y / factor_}
                      : BoxScale::over(picture_, factor_).to_box(picture);
}

bool ModPanels::mouse(const InputEvent& e, render::Point stage, render::Point picture) {
    if (e.type == InputEvent::Type::mouse_up && held_) {  // the release belongs to whom the press belonged
        const Part pressed = *std::exchange(held_, std::nullopt);
        const auto now = part_at(in_dots(stage, picture));
        const auto button = std::exchange(held_button_, std::nullopt);
        dirty_ = dirty_ || button.has_value() || pressed == Part::goals;
        if (on_ && free_ && now == pressed && e.button == MouseButton::left) {
            goals_click_ = goals_click_ || pressed == Part::goals;
            if (pressed == Part::button && button && button == button_at(in_dots(stage, picture)) && press_) {
                press_(button->page, button->part);
            }
            if (pressed == Part::fold || (pressed == Part::tab && over_)) {
                close();
            } else if (pressed == Part::next) {
                sheet_ = sheets_.empty() ? 0 : (sheet_ + 1) % sheets_.size();
                dirty_ = true;
            } else if (pressed == Part::tab) {
                next();
            }
        }
        return true;
    }
    if (e.type == InputEvent::Type::mouse_up) {
        other_press_ = false;
        return false;
    }
    if (!on_ || !free_ || other_press_) {
        other_press_ = other_press_ || e.type == InputEvent::Type::mouse_down;
        return false;
    }
    lay_out();
    const auto part = part_at(in_dots(stage, picture));
    if (e.type == InputEvent::Type::mouse_wheel) {  // it turns nothing under a panel, and no map from beside it
        return part.has_value();
    }
    if (e.type != InputEvent::Type::mouse_down) {  // a move: nothing below a panel hears of it
        return part.has_value() && strip_ == 0;
    }
    if (part) {
        held_ = *part;
        dirty_ = dirty_ || chosen_ || part == Part::button || (part == Part::goals && e.button == MouseButton::left);
        chosen_.reset();
        held_button_ = e.button == MouseButton::left ? button_at(in_dots(stage, picture)) : std::nullopt;
        return true;
    }
    if (strip_room_ == 0 && over_) {  // a click beside it closes it, as with a box
        close();
        held_ = Part::beside;
        return true;
    }
    dirty_ = dirty_ || chosen_;
    chosen_.reset();  // he has turned to the map: a later Enter is meant for it
    other_press_ = true;
    return false;
}

bool ModPanels::covers(render::Point stage, render::Point picture) const noexcept {
    return on_ && free_ && part_at(in_dots(stage, picture)).has_value();
}

std::optional<ClickSound> ModPanels::sound(const InputEvent& e, render::Point stage,
                                           render::Point picture) const noexcept {
    if (e.type == InputEvent::Type::mouse_up) {
        return held_ ? std::optional{ClickSound::none} : std::nullopt;
    }
    if (e.type != InputEvent::Type::mouse_down || !on_ || !free_ || other_press_) {
        return std::nullopt;
    }
    const auto part = part_at(in_dots(stage, picture));
    if (!part && (strip_room_ > 0 || !over_)) {
        return std::nullopt;
    }
    return e.button != MouseButton::left || part == Part::body ? ClickSound::none
           : part == Part::goals || part == Part::button       ? ClickSound::button
                                                               : ClickSound::field;
}

std::string ModPanels::tooltip(render::Point stage, render::Point picture) const {
    const auto box = free_ && !stale_ ? body() : std::nullopt;
    if (!box || sheet_ >= sheets_.size()) {
        return {};
    }
    const render::Point at = in_dots(stage, picture);
    const std::int32_t x = at.x - box->x - kModPanelPad;
    std::int32_t y = box->y + kTop;
    for (const std::size_t b : sheets_[sheet_]) {
        if (const auto whole = whole_text_at(blocks_[b].head, {x, at.y - y}); !whole.empty()) {
            return std::string{whole};
        }
        for (const ModPanelBlock::Line& line : blocks_[b].lines) {
            if (const auto whole = whole_text_at(line.row, {x, at.y - y - line.y}); !whole.empty()) {
                return std::string{whole};
            }
        }
        y += blocks_[b].height + kBetween;
    }
    return {};
}

void ModPanels::press_lost() noexcept {
    dirty_ = dirty_ || held_ == Part::goals;
    held_.reset();
    dirty_ = dirty_ || held_button_;
    held_button_.reset();
    other_press_ = false;
}

// The ground, and the blocks of this sheet when their words may be seen.
void ModPanels::draw_panel(NativePainter& painter, const render::Rect& box, bool words) const {
    render::Framebuffer8& s = painter.surface().pixels();
    const PixelImage tile = cropped(art_->frame, kFieldTile);
    s.fill_rect(box, painter.colour(kGround));
    const render::ClipRect clip{box.x, box.y, box.x + box.w - 1, box.y + box.h - 1};
    for (std::int32_t y = box.y; y < box.y + box.h; y += kFieldTile.h) {
        for (std::int32_t x = box.x; x < box.x + box.w; x += kFieldTile.w) {
            painter.image(tile, {x, y}, &clip);
        }
    }
    draw_frame(painter, box);
    if (!words) {
        return;
    }
    const std::int32_t left = box.x + kModPanelPad;
    std::int32_t y = box.y + kTop;
    for (std::size_t i = 0; sheet_ < sheets_.size() && i < sheets_[sheet_].size(); ++i) {
        const std::size_t page = sheets_[sheet_][i];
        const ModPanelBlock& block = blocks_[page];
        const auto of_page = [page](const std::optional<PageButton>& b) {
            return b && b->page == page ? std::optional{b->part} : std::nullopt;
        };
        const ModPageButtons buttons{.art = &art_->button,
                                     .may_press = page < pages_.size() && pages_[page].may_press,
                                     .held = of_page(held_button_),
                                     .chosen = of_page(chosen_)};
        TextLook head = book_look::kOpen;
        head.font = block.head.large ? std::max<std::size_t>(head.font, 3) : head.font;
        painter.text(head, {left, y}, block.head.pieces.at(0).text);
        s.fill_rect({left, y + rule_down(block.head.large), kModPanelText, 1}, painter.colour(kEdgeLight));
        for (const ModPanelBlock::Line& line : block.lines) {
            draw_mod_page_row(painter, line.row, {left, y + line.y}, buttons);
        }
        y += block.height + kBetween;
    }
    if (const render::Rect button = goals_button(); !button.empty()) {
        draw_socket(painter, *art_, button);
        draw_button(painter, art_->button, button, goals_button_, held_ == Part::goals, true);
    }
    const render::Rect fold = fold_button();
    draw_arrow(painter, {fold.x + fold.w / 2, fold.y + fold.h / 2}, false);
    if (const render::Rect next = more_button(); !next.empty()) {
        painter.text(book_look::kLabel, {next.x, next.y + 2}, std::format("{} / {}", sheet_ + 1, sheets_.size()));
        draw_arrow(painter, {next.x + next.w - kWhoseRoom + kModPanelPad / 2 + kButton.w / 2, next.y + next.h / 2},
                   true);
    }
}

void ModPanels::draw_strip(render::Rgba32Image& stage, std::int32_t fade_level) {
    if (strip_ <= 0 || !art_ || stage.size != stage_) {
        return;
    }
    lay_out();
    const std::int32_t height = stage_.h / factor_;
    if (std::exchange(dirty_, false)) {
        ++drawings_;
        canvas_.set_size({kScreenSize.w, std::max(height, kScreenSize.h)});
        canvas_.set_palette(art_->palette);
        canvas_.clear_clip();
        NativePainter painter(canvas_, art_->palette, art_->fonts.get());
        draw_panel(painter, {0, 0, kModPanelWidth, height}, free_ || goals());
    }
    const formats::Palette palette = canvas_.rgb_palette(fade_level);
    for (std::int32_t y = 0; y < stage_.h; ++y) {
        std::uint8_t* to = stage.bytes.data() + static_cast<std::size_t>(y) * stage.pitch();
        const std::int32_t row = std::min(y / factor_, height - 1);
        for (std::int32_t x = 0; x < strip_; ++x, to += 4) {
            const auto& c = palette.colors[canvas_.pixels().at({x / factor_, row})];
            to[0] = c.r;
            to[1] = c.g;
            to[2] = c.b;
        }
    }
}

void ModPanels::draw_over_picture(Surface& picture) {
    if (!on_ || !free_ || strip_ > 0 || !art_) {
        return;
    }
    lay_out();
    picture_ = picture.pixels().size();
    draw_over(picture, BoxScale::over(picture.pixels().size(), factor_), [this](Surface& boxes) {
        boxes.clear_clip();
        NativePainter painter(boxes, art_->palette, art_->fonts.get());
        const render::Rect t = *tab();
        boxes.pixels().fill_rect(t, painter.colour(kEdgeLight));
        boxes.pixels().fill_rect({t.x, t.y + 1, t.w - 1, t.h - 2}, painter.colour(kGround));
        draw_arrow(painter, {t.x + t.w / 2, t.y + t.h / 2}, !over_);
        if (const auto box = body()) {
            draw_panel(painter, *box, true);
        }
    });
}

}  // namespace openmoo2::ui
