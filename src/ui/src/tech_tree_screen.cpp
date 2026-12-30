// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tech_tree_screen.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

#include "book_look.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/book_buttons.hpp"

namespace openmoo2::ui {
namespace {

// Places and text colours of the technology tree.
constexpr std::int32_t kMargin = 8;
constexpr std::int32_t kPanelTop = 4;
constexpr std::int32_t kColumnWish = 176;  // a branch needs about this much
constexpr std::int32_t kWheelStep = 3;

constexpr TextLook look_of(formats::Vga6 body, formats::Vga6 shade) {
    return {.font = 2, .shade = shade, .body = body, .outline = 4, .shade_outline = shade, .hspace = 1};
}
constexpr TextLook kField = look_of({52, 52, 55}, {20, 20, 22});
// What the empire has is the brightest green, what it does not have the darkest one that is still easy to read.
constexpr TextLook kKnown = look_of({46, 57, 34}, {0, 14, 0});
constexpr TextLook kRunning = look_of({61, 56, 37}, {27, 22, 1});
constexpr TextLook kMissing = look_of({18, 36, 14}, {0, 14, 0});
// The line under the pointer: the brightest letters on a soft band, because known ones are as bright without it. Their
// edge is dark: a bright one made the names hard to read (#2627).
constexpr TextLook kPointed = kKnown;
constexpr formats::Vga6 kBand{1, 14, 1};

// The buttons that are asked for by their number; the order is that of button_places().
constexpr std::size_t kLeft = 1;
constexpr std::size_t kRight = 3;
constexpr std::size_t kClose = 4;
std::vector<render::Rect> button_places(const TreeLayout& l) {
    return {l.back, l.left, l.pages, l.right, l.close};
}

// Look and mark of a line by its state.
struct Style {
    const TextLook* look;
    std::string_view mark;  // says the state without its colour
};
Style style_of(TreeLineKind kind) noexcept {
    switch (kind) {
        case TreeLineKind::field:
            return {&kField, ""};
        case TreeLineKind::cost:
            return {&book_look::kDim, ""};
        case TreeLineKind::known:
            return {&kKnown, "+"};
        case TreeLineKind::researching:
            return {&kRunning, ">"};
        case TreeLineKind::passed_over:
            return {&book_look::kFaint, "x"};
        case TreeLineKind::never:
            return {&book_look::kFaint, "/"};
        case TreeLineKind::locked:
            return {&book_look::kFaint, "*"};
        default:
            return {&kMissing, "-"};
    }
}

}  // namespace

// The panel, columns, rows and buttons for a canvas.
TreeLayout tree_layout(render::Size canvas, std::size_t branches) noexcept {
    TreeLayout l;
    l.panel = {{kMargin, kPanelTop},
               {canvas.w - 2 * kMargin - kMetalPanelSize.w, canvas.h - 2 * kPanelTop - kMetalPanelSize.h}};
    const render::Rect field = l.panel.list();
    const std::int32_t inner = field.w - 16 - kScrollBarWidth;
    l.columns =
        std::clamp<std::size_t>(static_cast<std::size_t>(inner / kColumnWish), 1, std::max<std::size_t>(branches, 1));
    l.column_width = inner / static_cast<std::int32_t>(l.columns);
    l.headings = {field.x + 8, field.y + 6, inner, kTreeLine};
    const std::int32_t top = l.headings.y + kTreeLine + 12;
    l.rows = static_cast<std::size_t>((field.y + field.h - 22 - top) / kTreeLine);
    l.body = {l.headings.x, top, inner, static_cast<std::int32_t>(l.rows) * kTreeLine};
    l.bar = {field.x + field.w - kScrollBarWidth - 4, top, kScrollBarWidth, l.body.h};
    l.legend = {l.headings.x, field.y + field.h - 16, field.w - 16, kTreeLine};
    const BookButtons buttons = book_buttons(l.panel);
    l.back = buttons.back;
    l.left = buttons.previous;
    l.pages = buttons.centre;
    l.right = buttons.next;
    l.close = buttons.close;
    return l;
}

// Opens at the branch in research and its first step still to do.
TechTreeScreen::TechTreeScreen(std::shared_ptr<const MetalArt> art, std::vector<TreeBranch> branches, Language language,
                               std::function<Transition(std::size_t)> open_page, std::shared_ptr<bool> close_all,
                               std::function<bool()> goes_round)
    : art_(std::move(art)),
      branches_(std::move(branches)),
      language_(language),
      shown_language_(language),
      open_page_(std::move(open_page)),
      closing_(std::move(close_all)),
      goes_round_(std::move(goes_round)),
      layout_(tree_layout(kScreenSize, branches_.size())),
      buttons_(button_places(layout_)),
      scroll_(layout_.bar, layout_.rows) {
    OPENMOO2_LOG_DEBUG("ui", "technology tree: opened with {} branches", branches_.size());
    measure();
    round_ = this->goes_round();
    // The branch of the running project is in sight, and the first step still to do.
    const auto running = std::ranges::find_if(branches_, [](const TreeBranch& b) {
        return std::ranges::any_of(b.lines, [](const TreeLine& t) { return t.kind == TreeLineKind::researching; });
    });
    const std::size_t branch = running == branches_.end() ? 0 : static_cast<std::size_t>(running - branches_.begin());
    show_from(round_ ? branch - std::min(branch, layout_.columns / 2) : branch);
    std::optional<std::size_t> row;
    for (std::size_t c = 0; c < layout_.columns && first_ + c < branches_.size(); ++c) {
        const std::vector<TreeLine>& lines = branches_[first_ + c].lines;
        const auto found = std::ranges::find_if(lines, &TreeLine::unfinished);
        if (found != lines.end()) {
            const auto at = static_cast<std::size_t>(found - lines.begin());
            row = row ? std::min(*row, at) : at;
        }
    }
    scroll_.scroll_to(row.value_or(0));
}

// The scroll bar covers the longest branch.
void TechTreeScreen::measure() {
    std::size_t most = 0;
    for (const TreeBranch& b : branches_) {
        most = std::max(most, b.lines.size());
    }
    scroll_.set_total(most);
}

// Another language or another choice of what is hidden since the last look: the lines again.
void TechTreeScreen::look_at_language() {
    const BookHide hide = hides_ ? hides_() : BookHide::nothing;
    if (shown_language_ == language_ && hide_ == hide) {
        return;
    }
    shown_language_ = language_;
    hide_ = hide;
    if (auto again = source_ ? source_() : std::vector<TreeBranch>{}; again.size() == branches_.size()) {
        OPENMOO2_LOG_DEBUG("ui", "technology tree: the lines again, hides {}", static_cast<int>(hide_));
        branches_ = std::move(again);
        measure();
    }
}

// A page opened from here that was closed with Close: the tree goes with it.
Transition TechTreeScreen::tick() {
    return *closing_ ? Transition::pop() : Transition::stay();
}

// Whole pages: the last one begins where a page begins and may show fewer branches.
std::size_t TechTreeScreen::last_first() const {
    if (branches_.size() <= layout_.columns) {
        return 0;
    }
    return round_ ? branches_.size() - layout_.columns : (branches_.size() - 1) / layout_.columns * layout_.columns;
}

void TechTreeScreen::show_from(std::size_t branch) {
    kept_ = std::min(branch, branches_.empty() ? 0 : branches_.size() - 1);
    first_ = std::min(round_ ? branch : branch / layout_.columns * layout_.columns, last_first());
    buttons_.enable(kLeft, first_ > 0);
    buttons_.enable(kRight, first_ < last_first());
    OPENMOO2_LOG_DEBUG("ui", "technology tree: branches from {}", first_);
}

void TechTreeScreen::bring_in(std::size_t branch) {
    if (branch < first_) {
        show_from(branch);
    } else if (branch >= first_ + layout_.columns) {
        show_from(round_ ? branch + 1 - layout_.columns : branch);
    }
}

void TechTreeScreen::turn(bool forward) {
    const std::size_t step = round_ ? 1 : layout_.columns;
    show_from(forward ? first_ + step : first_ - std::min(first_, step));
    // Every page keeps the row, but a turned one shows of each branch as much as has room (#2542).
    std::size_t row = scroll_.first();
    for (std::size_t b = first_; b < std::min(first_ + layout_.columns, branches_.size()); ++b) {
        const std::size_t lines = branches_[b].lines.size();
        if (lines > 0) {
            row = std::min(row, lines - std::min(lines, layout_.rows));
        }
    }
    scroll_.scroll_to(row);
}

// The player has changed the option while the tree is open: the same branches, from the beginning of their page.
void TechTreeScreen::look_at_option() {
    if (round_ != goes_round()) {
        round_ = !round_;
        show_from(round_ ? first_ : kept_);
    }
}

// A new canvas size lays the tree out again.
void TechTreeScreen::canvas_changed() {
    const std::size_t row = scroll_.first();
    layout_ = tree_layout(frame_size(), branches_.size());
    buttons_ = ButtonRow{button_places(layout_)};
    scroll_ = ListScroller{layout_.bar, layout_.rows};
    measure();
    scroll_.scroll_to(row);
    show_from(round_ ? first_ : kept_);
}

// The line under a point.
const TreeLine* TechTreeScreen::line_at(render::Point at) const noexcept {
    if (!layout_.body.contains(at) || layout_.column_width <= 0) {
        return nullptr;
    }
    // The width does not always divide by the columns: the pixels left over belong to no branch (#2297).
    const auto column = static_cast<std::size_t>((at.x - layout_.body.x) / layout_.column_width);
    if (column >= layout_.columns) {
        return nullptr;
    }
    const std::size_t b = first_ + column;
    const std::size_t i = scroll_.first() + static_cast<std::size_t>((at.y - layout_.body.y) / kTreeLine);
    return b < branches_.size() && i < branches_[b].lines.size() ? &branches_[b].lines[i] : nullptr;
}

// Keys, buttons, wheel and scroll bar, then a click on a line with a page.
Transition TechTreeScreen::handle(const InputEvent& e) {
    look_at_language();
    look_at_option();
    if (e.type != InputEvent::Type::key_down) {
        mouse_ = e.pos;
    }
    if (e.type == InputEvent::Type::key_down) {
        const auto page = static_cast<std::int32_t>(layout_.rows) - 1;
        switch (e.key) {
            case Key::escape:
            case Key::tab:
            case Key::backspace:
                return Transition::pop();
            case Key::left:
                turn(false);
                break;
            case Key::right:
                turn(true);
                break;
            case Key::up:
                scroll_.scroll_by(-1);
                break;
            case Key::down:
                scroll_.scroll_by(1);
                break;
            case Key::page_up:
                scroll_.scroll_by(-page);
                break;
            case Key::page_down:
                scroll_.scroll_by(page);
                break;
            case Key::home:
                scroll_.scroll_to(0);
                break;
            case Key::end:
                scroll_.scroll_by(1000);
                break;
            default:
                break;
        }
        return Transition::stay();
    }
    const bool held = buttons_.active();
    if (const auto button = buttons_.handle(e)) {
        if (*button != kLeft && *button != kRight) {  // Back and Pages lead to the page the tree was opened from
            OPENMOO2_LOG_DEBUG("ui", "technology tree: closed by a button, all pages {}", *button == kClose);
            *closing_ = *button == kClose;
            return Transition::pop();
        }
        turn(*button == kRight);
        return Transition::stay();
    }
    if (held || buttons_.active()) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_wheel) {
        scroll_.scroll_by(e.wheel > 0 ? -kWheelStep : kWheelStep);
        return Transition::stay();
    }
    if (scroll_.handle(e)) {
        return Transition::stay();
    }
    if (e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    if (e.button == MouseButton::right) {
        OPENMOO2_LOG_DEBUG("ui", "technology tree: closed by right click");
        return Transition::pop();
    }
    if (e.button == MouseButton::left && open_page_) {
        if (const TreeLine* line = line_at(e.pos); line != nullptr && line->page) {
            OPENMOO2_LOG_DEBUG("ui", "technology tree: page {} opened", *line->page);
            return open_page_(*line->page);
        }
    }
    return Transition::stay();
}

namespace {
constexpr std::int64_t kLinesPerBranch = 10'000;  // names of the lines: the branch times this and the line
}

MarkFields TechTreeScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::green;
    out.begin_area();
    bool unfinished = false;
    for (std::size_t b = first_; b < std::min(first_ + layout_.columns, branches_.size()) && open_page_; ++b) {
        const std::vector<TreeLine>& lines = branches_[b].lines;
        for (std::size_t i = scroll_.first(); i < std::min(scroll_.first() + layout_.rows, lines.size()); ++i) {
            if (!lines[i].page) {
                continue;
            }
            // It begins at what is in research, else at the first step still to do.
            if (lines[i].kind == TreeLineKind::researching || (lines[i].unfinished && !unfinished)) {
                out.areas.back().first = out.places.size();
                unfinished = true;
            }
            const render::Rect line{layout_.body.x + static_cast<std::int32_t>(b - first_) * layout_.column_width,
                                    layout_.body.y + static_cast<std::int32_t>(i - scroll_.first()) * kTreeLine,
                                    layout_.column_width - 6, kTreeLine};
            constexpr std::int32_t kLettersUp = 2;  // they stand at the head of their lines
            out.add_line(line, static_cast<std::int64_t>(b) * kLinesPerBranch + static_cast<std::int64_t>(i),
                         kLettersUp);
        }
    }
    if (out.places.empty()) {  // no such line in sight: the area stays, and an arrow leads to one
        out.add_button({layout_.body.x + layout_.body.w / 2, layout_.body.y + layout_.body.h / 2, 1, 1});
    }
    out.list = layout_.body;
    out.lines = static_cast<std::int32_t>(layout_.rows);
    // < and > stay places at the end of the tree, where they do nothing: the mark must not jump away.
    out.begin_area();
    for (std::size_t b = 0; b < buttons_.count(); ++b) {
        // Grey plates with a dark word, which the green light of the lines would colour (#2546).
        out.parts.push_back({.place = out.places.size(), .area = buttons_.rect(b), .light = MarkLight::metal});
        if (b == kLeft || b == kRight) {
            out.add_step(buttons_.rect(b));
        } else {
            out.add_button(buttons_.rect(b));
        }
    }
    out.first = out.areas.front().first;
    return out;
}

// Up and down to the next line with a page, left and right to the nearest one of the next branch: to the end of the
// tree, or round it if the player likes that.
bool TechTreeScreen::walk_mark(MarkStep step) {
    const MarkFields now = mark_fields();
    const std::int64_t name = marked_name().value_or(now.names.front());
    const auto at = now.named(name);
    if (!open_page_ || !at || now.area_of(*at) != 0) {
        return false;
    }
    const bool none = name < 0;  // nothing was in sight
    std::size_t branch = none ? first_ : static_cast<std::size_t>(name / kLinesPerBranch);
    const std::size_t row = none ? scroll_.first() : static_cast<std::size_t>(name % kLinesPerBranch);
    const std::size_t count = branches_.size();
    std::optional<std::size_t> to;
    if (step == MarkStep::up || step == MarkStep::down) {
        const std::vector<TreeLine>& lines = branches_[branch].lines;
        for (std::size_t n = 1; n < lines.size() && !to; ++n) {
            const std::size_t i = (row + (step == MarkStep::down ? n : lines.size() - n)) % lines.size();
            to = lines[i].page ? std::optional{i} : std::nullopt;
        }
    } else {
        for (std::size_t n = 1; n < count && !to; ++n) {
            if (!round_ && branch == (step == MarkStep::right ? count - 1 : 0)) {
                break;
            }
            branch = (branch + (step == MarkStep::right ? 1 : count - 1)) % count;
            const std::vector<TreeLine>& lines = branches_[branch].lines;
            const auto far = [row](std::size_t i) { return i > row ? i - row : row - i; };
            for (std::size_t i = 0; i < lines.size(); ++i) {
                to = lines[i].page && (!to || far(i) < far(*to)) ? std::optional{i} : to;
            }
        }
    }
    if (!to) {
        return true;  // nowhere to go
    }
    bring_in(branch);
    constexpr std::size_t kHeads = 2;  // the field and its cost above its first line
    scroll_.show(*to - std::min(*to, kHeads));
    scroll_.show(*to);
    set_marked(0, static_cast<std::int64_t>(branch) * kLinesPerBranch + static_cast<std::int64_t>(*to));
    return true;
}

std::int32_t TechTreeScreen::scroll_list(std::int32_t lines) {
    const auto before = static_cast<std::int32_t>(scroll_.first());
    scroll_.scroll_by(lines);
    return static_cast<std::int32_t>(scroll_.first()) - before;
}

ClickSound TechTreeScreen::click_sound(render::Point at) const {
    if (buttons_.at(at)) {
        return ClickSound::button;
    }
    const TreeLine* line = line_at(at);
    return line != nullptr && line->page ? ClickSound::field : ClickSound::none;
}

void TechTreeScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    look_at_language();
    look_at_option();
    const MetalArt& art = *art_;
    surface.clear_clip();
    surface.set_palette(art.palette);
    surface.fill(0);
    NativePainter painter(surface, art.palette, art.fonts.get());
    constexpr Bilingual kHead{"Technology tree", "Forschungsbaum"};
    draw_metal_panel(painter, art, layout_.panel, kHead.in(language_), 0);
    draw_metal_rule(painter, art, layout_.panel, layout_.body.y - 9);
    const auto fitted = [&](const TextLook& look, std::string text, std::int32_t width) {
        while (!text.empty() && painter.line_width(look, text) > width) {
            text.pop_back();
        }
        return text;
    };
    for (std::size_t c = 0; c < layout_.columns && first_ + c < branches_.size(); ++c) {
        const TreeBranch& branch = branches_[first_ + c];
        const std::int32_t x = layout_.body.x + static_cast<std::int32_t>(c) * layout_.column_width;
        painter.line(kField, {x, layout_.headings.y}, fitted(kField, branch.heading, layout_.column_width - 6));
        for (std::size_t v = 0; v < layout_.rows; ++v) {
            const std::size_t i = scroll_.first() + v;
            if (i >= branch.lines.size()) {
                break;
            }
            const TreeLine& line = branch.lines[i];
            if (line.kind == TreeLineKind::gap) {
                continue;
            }
            const Style style = style_of(line.kind);
            const std::int32_t y = layout_.body.y + static_cast<std::int32_t>(v) * kTreeLine;
            const std::int32_t indent = line.kind == TreeLineKind::field ? 0 : 12;
            // The line under the pointer glows if it leads to a page; its sign still says the state.
            const bool held = buttons_.active() || scroll_.dragging() || scroll_.pressed_arrow();
            const bool glowing = !held && open_page_ && line.page && line_at(mouse_) == &line;
            if (glowing) {
                surface.pixels().fill_rect({x - 2, y - 1, layout_.column_width - 4, kTreeLine}, painter.colour(kBand));
            }
            if (!style.mark.empty()) {
                painter.text(glowing ? kPointed : *style.look, {x + 2, y}, style.mark);
            }
            painter.line(glowing ? kPointed : *style.look, {x + indent, y},
                         fitted(*style.look, line.text, layout_.column_width - indent - 6));
        }
    }
    draw_scroll_bar(surface, art.scroll, scroll_);
    constexpr std::array<std::pair<TreeLineKind, Bilingual>, 6> kLegend{
        {{TreeLineKind::known, {"known", "bekannt"}},
         {TreeLineKind::researching, {"in research", "in Forschung"}},
         {TreeLineKind::open, {"open", "offen"}},
         {TreeLineKind::passed_over, {"passed over", "übergangen"}},
         {TreeLineKind::never, {"not for your empire", "nicht für dein Reich"}},
         {TreeLineKind::locked, {"locked", "gesperrt"}}}};
    // Only a campaign locks something; without one the row has its five words.
    const bool locks = std::ranges::any_of(branches_, [](const TreeBranch& b) {
        return std::ranges::find(b.lines, TreeLineKind::locked, &TreeLine::kind) != b.lines.end();
    });
    std::int32_t x = layout_.legend.x;
    for (const auto& [kind, word] : kLegend) {
        if (kind == TreeLineKind::locked && !locks) {
            continue;
        }
        const Style style = style_of(kind);
        painter.text(*style.look, {x, layout_.legend.y}, style.mark);
        x += 12;
        x += painter.text(*style.look, {x, layout_.legend.y}, word.in(language_)) + 18;
    }
    constexpr std::array<Bilingual, 5> kButtons{
        {{"Back", "Zurück"}, {"<", "<"}, {"Pages", "Seiten"}, {">", ">"}, {"Close", "Schließen"}}};
    for (std::size_t b = 0; b < kButtons.size(); ++b) {
        draw_socket(painter, art, buttons_.rect(b));
        draw_button(painter, art.button, buttons_.rect(b), kButtons[b].in(language_), buttons_.held() == b,
                    buttons_.enabled(b));
    }
}

}  // namespace openmoo2::ui
