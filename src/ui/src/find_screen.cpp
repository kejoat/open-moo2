// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/find_screen.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <tuple>
#include <utility>

#include "metal_list.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/text_input.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {
namespace {

// Places inside the find panel.
constexpr std::int32_t kWide = kFindPanel.extra.w;
constexpr std::int32_t kScrollLeft = 344 + (kWide - 106);
constexpr std::int32_t kListDown = 2 * kMetalRowPitch;  // below the input line
constexpr std::int32_t kRuleDown =
    kMetalFirstRow + kListDown + static_cast<std::int32_t>(kFindRowsVisible) * kMetalRowPitch + 5;
constexpr std::int32_t kKindX = 34, kNameX = 100, kDetailRight = kScrollLeft - 8;
constexpr std::int32_t kNameWidth = 200;

// The line the name is typed into.
FieldPlace query_place() noexcept {
    return {{kFindPanel.at.x + kNameX, kFindPanel.at.y + kMetalFirstRow + 4}, kDetailRight - kNameX};
}

}  // namespace

render::Rect FindScreen::search_field() noexcept {
    return query_place().field();
}

// The word for a kind of entry.
std::string_view find_kind_word(FindKind kind, Language language) noexcept {
    constexpr std::array<Bilingual, kFindKindCount> kWords{
        {{"Star", "Stern"}, {"Colony", "Kolonie"}, {"Fleet", "Flotte"}, {"Leader", "Anführer"}}};
    return kWords[static_cast<std::size_t>(kind)].in(language);
}

// Entries matching the words, best first: name start, inside the name, then the detail.
std::vector<std::size_t> find_matches(const std::vector<FindEntry>& entries, std::string_view query) {
    std::vector<std::pair<std::tuple<int, int, std::string>, std::size_t>> found;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const FindEntry& e = entries[i];
        const bool named = text_matches(e.name, query) || text_matches(e.also, query);
        if (!query.empty() && !named && !text_matches(e.detail, query)) {
            continue;
        }
        const bool first = text_starts_with(e.name, query) || text_starts_with(e.also, query);
        const int rank = query.empty() || first ? 0 : (named ? 1 : 2);
        found.push_back({{rank, static_cast<int>(e.kind), fold_for_search(e.name, false)}, i});
    }
    std::ranges::stable_sort(found, {}, [](const auto& f) -> const auto& { return f.first; });
    std::vector<std::size_t> out;
    out.reserve(found.size());
    for (const auto& f : found) {
        out.push_back(f.second);
    }
    return out;
}

// Places of a row, the scroll bar and CLOSE.
render::Rect find_row_rect(std::size_t visible_row) noexcept {
    const render::Rect list = kFindPanel.list();
    return {list.x,
            kFindPanel.at.y + kMetalFirstRow + kListDown + static_cast<std::int32_t>(visible_row) * kMetalRowPitch,
            kFindPanel.at.x + kScrollLeft - 2 - list.x, kMetalRowPitch};
}

render::Rect find_scroll_rect() noexcept {
    const render::Rect list = kFindPanel.list();
    return {kFindPanel.at.x + kScrollLeft, list.y + 2 + kListDown, kScrollBarWidth,
            kRuleDown - 2 - (list.y - kFindPanel.at.y) - kListDown};
}

render::Rect find_close_rect() noexcept {
    return kFindPanel.button(250, 144);
}

// The find-by-name window.
FindScreen::FindScreen(std::shared_ptr<const MetalArt> art, std::vector<FindEntry> entries, Language language,
                       std::string title, Pick pick)
    : art_(std::move(art)),
      entries_(std::move(entries)),
      language_(language),
      title_(std::move(title)),
      pick_(std::move(pick)),
      scroller_(find_scroll_rect(), kFindRowsVisible),
      buttons_({find_close_rect()}) {
    refilter();
}

// Searches again and starts at the top.
void FindScreen::refilter() {
    shown_ = find_matches(entries_, query_);
    scroller_.set_total(shown_.size());
    scroller_.scroll_to(0);
    focus_ = 0;
    OPENMOO2_LOG_TRACE("ui", "find: {} characters typed, {} of {} entries", query_.size(), shown_.size(),
                       entries_.size());
}

// Goes to the chosen entry.
Transition FindScreen::choose(std::size_t row) {
    if (row >= shown_.size() || !pick_) {
        return Transition::stay();
    }
    OPENMOO2_LOG_TRACE("ui", "find: entry {} of kind {} chosen", shown_[row],
                       static_cast<int>(entries_[shown_[row]].kind));
    Transition next = pick_(entries_[shown_[row]]);
    if (next.kind == Transition::Kind::push && next.next) {
        return Transition::replace(std::move(next.next));
    }
    return Transition::pop();
}

// The entry under a point.
std::optional<std::size_t> FindScreen::row_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < kFindRowsVisible; ++v) {
        const std::size_t i = scroller_.first() + v;
        if (i < shown_.size() && find_row_rect(v).contains(at)) {
            return i;
        }
    }
    return std::nullopt;
}

// Arrows, paging, Enter and Escape; other keys type.
Transition FindScreen::key(const InputEvent& e) {
    constexpr auto kPage = static_cast<std::size_t>(kFindRowsVisible) - 1;
    const std::size_t last = shown_.empty() ? 0 : shown_.size() - 1;
    const bool marks = e.shift && (e.key == Key::home || e.key == Key::end);  // the letters, not the list
    switch (marks ? Key::other : e.key) {
        case Key::escape:
            OPENMOO2_LOG_DEBUG("ui", "find: closed by escape");
            return Transition::pop();
        case Key::enter:
            return choose(focus_);
        case Key::up:
            focus_ -= focus_ > 0 ? 1 : 0;
            break;
        case Key::down:
            focus_ = std::min(focus_ + 1, last);
            break;
        case Key::page_up:
            focus_ -= std::min(focus_, kPage);
            break;
        case Key::page_down:
            focus_ = std::min(focus_ + kPage, last);
            break;
        case Key::home:
            focus_ = 0;
            break;
        case Key::end:
            focus_ = last;
            break;
        default:
            if (edit_.key(query_, e, own_text_rule(text_tools(), kFindNameMax), text_tools()) ==
                TextEdit::Did::changed) {
                refilter();
            }
            return Transition::stay();
    }
    scroller_.show(focus_);
    return Transition::stay();
}

// CLOSE, a right click or a click outside closes; a row goes there.
Transition FindScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    if (edit_.mouse(e, query_place().field(), query_, [this](render::Point at) {
            return typed_line_at(query_place(), query_, edit_,
                                 look_width(art_ ? art_->fonts.get() : nullptr, metal_list::kLit), at);
        })) {
        return Transition::stay();
    }
    const bool held = buttons_.active();
    if (buttons_.handle(e)) {
        OPENMOO2_LOG_DEBUG("ui", "find: closed by its button");
        return Transition::pop();
    }
    if (held || buttons_.active()) {
        return Transition::stay();
    }
    if (scroller_.handle(e)) {
        // Enter goes to the marked entry, so it is always one that is seen.
        const auto under = e.type == InputEvent::Type::mouse_wheel ? row_at(e.pos) : std::nullopt;
        focus_ = under.value_or(scroller_.nearest_seen(focus_));
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_move) {
        focus_ = row_at(e.pos).value_or(focus_);
        return Transition::stay();
    }
    if (e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    if (e.button == MouseButton::right || (e.button == MouseButton::left && !kFindPanel.rect().contains(e.pos))) {
        OPENMOO2_LOG_DEBUG("ui", "find: closed by a click");
        return Transition::pop();
    }
    if (e.button == MouseButton::left) {
        if (const auto row = row_at(e.pos)) {
            return choose(*row);
        }
    }
    return Transition::stay();
}

// Which sound a click there makes.
ClickSound FindScreen::click_sound(render::Point at) const {
    if (buttons_.at(at)) {
        return ClickSound::button;
    }
    return row_at(at) || !kFindPanel.rect().contains(at) ? ClickSound::field : ClickSound::none;
}

// The line the keys stand on, for the mark's light.
MarkFields FindScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    if (focus_ < shown_.size() && focus_ >= scroller_.first() && focus_ - scroller_.first() < scroller_.visible()) {
        out.chosen = metal_line(kFindPanel, find_row_rect(focus_ - scroller_.first()), &scroller_);
    }
    return out;
}

// Draws the panel with the matching rows.
void FindScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_;
    NativePainter painter(surface, art.palette, art.fonts.get());
    const MetalPanel& panel = kFindPanel;
    draw_metal_panel(painter, art, panel, title_, 0);
    draw_metal_rule(painter, art, panel, panel.at.y + kRuleDown);
    const std::int32_t line = panel.at.y + kMetalFirstRow + 4;
    constexpr Bilingual kName{"Name:", "Name:"};
    painter.text(metal_list::kLabel, {panel.at.x + kKindX, line}, kName.in(language_));
    draw_typed_line(painter, metal_list::kLit, query_place(), query_, edit_);
    draw_metal_rule(painter, art, panel, panel.at.y + kMetalFirstRow + kMetalRowPitch + 6);

    for (std::size_t v = 0; v < kFindRowsVisible; ++v) {
        const std::size_t i = scroller_.first() + v;
        if (i >= shown_.size()) {
            break;
        }
        const FindEntry& e = entries_[shown_[i]];
        const std::int32_t y = find_row_rect(v).y + 4;
        const TextLook& look = i == focus_ ? metal_list::kLit : metal_list::kLabel;
        painter.text(metal_list::kDim, {panel.at.x + kKindX, y}, find_kind_word(e.kind, language_));
        const std::string name = shortened(painter, look, e.name, kNameWidth);
        painter.text(look, {panel.at.x + kNameX, y}, name);
        const std::int32_t room = kDetailRight - kNameX - painter.width(look, name) - 12;
        if (!e.detail.empty() && room > 30) {
            painter.text(look, {panel.at.x + kDetailRight, y}, shortened(painter, look, e.detail, room),
                         TextPlace::right);
        }
    }
    if (shown_.empty()) {
        constexpr Bilingual kNone{"Nothing found with this name.", "Nichts mit diesem Namen gefunden."};
        painter.text(metal_list::kLabel, {panel.at.x + kNameX, find_row_rect(0).y + 4}, kNone.in(language_));
    }
    draw_scroll_bar(surface, art.scroll, scroller_);
    constexpr Bilingual kHint{"Type a name; Enter or a click goes there.", "Namen tippen; Enter oder Klick führt hin."};
    painter.text(metal_list::kHint, {panel.at.x + 32, panel.at.y + kRuleDown + 8}, kHint.in(language_));
    constexpr Bilingual kClose{"Close", "Schließen"};
    draw_socket(painter, art, buttons_.rect(0));
    draw_button(painter, art.button, buttons_.rect(0), kClose.in(language_), buttons_.held() == 0, true);
}

}  // namespace openmoo2::ui
