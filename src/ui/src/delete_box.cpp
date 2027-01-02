// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The question before a save goes (delete_box.hpp).
#include "openmoo2/ui/delete_box.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "metal_list.hpp"
#include "openmoo2/core/log.hpp"
#include "save_rows.hpp"

namespace openmoo2::ui {
namespace {

using metal_list::kHint;
using metal_list::kLabel;

// From the corner of the dark field.
constexpr render::Rect kMapPlace{10, 8, 100, 76};
constexpr std::int32_t kTextLeft = 10, kBesideMap = 120;
constexpr std::int32_t kNameDown = 8, kLinesDown = 25, kLinePitch = 14, kQuestionGap = 3, kQuestionPitch = 13;
constexpr std::int32_t kSaveQuestionDown = 16, kSaveNameDown = 40, kSaveLineDown = 60;
constexpr std::int32_t kRuleDown = 89, kNoteDown = 95, kNotePitch = 12;
constexpr std::int32_t kCancelLeft = 21, kDeleteLeft = 185, kButtonWide = 151;
constexpr TextLook kSmall{.font = 1, .shade = {18, 9, 2}, .body = {63, 46, 18}, .hspace = 1};

std::size_t room_of(const MetalPanel& panel) noexcept {
    return static_cast<std::size_t>((panel.list().h - kNoteDown) / kNotePitch);
}

// In the middle of the screen, a piece higher for a longer note.
MetalPanel panel_for(std::size_t note_lines) {
    MetalPanel out{.at = {}, .extra = {kMetalPieceWidth, -3 * kMetalPieceHeight}};
    if (note_lines > room_of(out)) {
        out.extra.h += kMetalPieceHeight;
    }
    const render::Rect size = out.rect();
    out.at = {(kScreenSize.w - size.w) / 2, (kScreenSize.h - size.h) / 2};
    return out;
}

// Cut at the edge: a name can be long.
std::string cut(const NativePainter& painter, const TextLook& look, std::string text, std::int32_t room) {
    while (!text.empty() && painter.line_width(look, text) > room) {
        text.pop_back();
    }
    return text;
}

}  // namespace

DeleteBoxScreen::DeleteBoxScreen(std::shared_ptr<const LoadArt> art, DeleteQuestion question,
                                 std::function<Transition()> yes, Language language)
    : art_(std::move(art)),
      question_(std::move(question)),
      yes_(std::move(yes)),
      language_(language),
      panel_(panel_for(note_lines().size())),
      buttons_({panel_.button(kCancelLeft + kButtonWide / 2, kButtonWide),
                panel_.button(kDeleteLeft + kButtonWide / 2, kButtonWide)}) {}

std::vector<std::string> DeleteBoxScreen::note_lines() const {
    if (!art_ || !art_->metal) {
        return {};
    }
    Surface surface;
    const NativePainter painter(surface, art_->metal->palette, art_->metal->fonts.get());
    return painter.wrap(kHint, question_.note, kLoadPanel.list().w - 2 * kTextLeft);
}

std::size_t DeleteBoxScreen::note_room() const noexcept {
    return room_of(panel_);
}

Transition DeleteBoxScreen::answer(bool yes) {
    OPENMOO2_LOG_DEBUG("ui", "delete box: answered {}", yes);
    if (yes && yes_) {
        Transition next = yes_();
        if (next.kind == Transition::Kind::push && next.next) {
            return Transition::replace(std::move(next.next));
        }
    }
    return Transition::pop();
}

Transition DeleteBoxScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return e.key == Key::escape && !e.repeat ? answer(false) : Transition::stay();
    }
    const bool held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return answer(*clicked == 1);
    }
    if (held || buttons_.active() || e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    const bool outside = !panel_.rect().contains(e.pos);
    const bool leaves = e.button == MouseButton::right || (e.button == MouseButton::left && outside);
    return leaves ? answer(false) : Transition::stay();
}

ClickSound DeleteBoxScreen::click_sound(render::Point at) const {
    if (buttons_.at(at)) {
        return ClickSound::button;
    }
    return panel_.rect().contains(at) ? ClickSound::none : ClickSound::field;
}

MarkFields DeleteBoxScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    out.add_button(buttons_.rect(0));
    out.add_button(buttons_.rect(1));
    return out;
}

void DeleteBoxScreen::draw(Surface& surface) {
    if (!art_ || !art_->metal) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_->metal;
    NativePainter painter(surface, art.palette, art.fonts.get());
    constexpr Bilingual kGame{"Delete playthrough", "Partie löschen"}, kSave{"Delete save", "Spielstand löschen"};
    draw_metal_panel(painter, art, panel_, (question_.game ? kGame : kSave).in(language_), 0);
    const render::Rect list = panel_.list();
    const std::int32_t middle = list.x + list.w / 2;
    const TextLook& lit = save_rows::lit_name();
    if (question_.game) {
        if (!question_.stars.empty()) {
            save_rows::draw_small_map(painter, {list.x + kMapPlace.x, list.y + kMapPlace.y, kMapPlace.w, kMapPlace.h},
                                      question_.stars, true);
        }
        const std::int32_t left = list.x + kBesideMap, room = list.w - kBesideMap - kTextLeft;
        painter.line(lit, {left, list.y + kNameDown}, cut(painter, lit, question_.name, room));
        std::int32_t y = list.y + kLinesDown;
        for (const std::string& line : question_.lines) {
            painter.line(kSmall, {left, y}, cut(painter, kSmall, line, room));
            y += kLinePitch;
        }
        y += kQuestionGap;
        for (const std::string& line : painter.wrap(kLabel, question_.question, room)) {
            painter.line(kLabel, {left, y}, line);
            y += kQuestionPitch;
        }
    } else {
        const auto centred = [&](const TextLook& look, std::int32_t down, const std::string& text) {
            const std::string shown = cut(painter, look, text, list.w - 2 * kTextLeft);
            painter.line(look, {middle - painter.line_width(look, shown) / 2, list.y + down}, shown);
        };
        painter.text(kLabel, {middle, list.y + kSaveQuestionDown}, question_.question, TextPlace::centre);
        centred(lit, kSaveNameDown, question_.name);
        std::int32_t down = kSaveLineDown;
        for (const std::string& line : question_.lines) {
            centred(kSmall, down, line);
            down += kLinePitch;
        }
    }
    draw_metal_rule(painter, art, panel_, list.y + kRuleDown);
    const std::vector<std::string> note = note_lines();
    // In the middle of the room below the bar.
    const std::int32_t spare = list.h - kNoteDown - static_cast<std::int32_t>(note.size()) * kNotePitch;
    std::int32_t y = list.y + kNoteDown + std::max(spare / 2, 0);
    for (const std::string& line : note) {
        painter.line(kHint, {middle - painter.line_width(kHint, line) / 2, y}, line);
        y += kNotePitch;
    }
    constexpr std::array<Bilingual, 2> kWords{{{"Cancel", "Abbrechen"}, {"Delete", "Löschen"}}};
    for (std::size_t b = 0; b < kWords.size(); ++b) {
        draw_socket(painter, art, buttons_.rect(b));
        draw_button(painter, art.button, buttons_.rect(b), kWords.at(b).in(language_), buttons_.held() == b, true);
    }
}

}  // namespace openmoo2::ui
