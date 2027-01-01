// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's window SAVE (save_screen.hpp).
#include "openmoo2/ui/save_screen.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "metal_list.hpp"
#include "openmoo2/core/log.hpp"
#include "save_rows.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {
namespace {

using metal_list::kLabel;

constexpr std::array<Bilingual, 3> kWords{{{"Save", "Speichern"}, {"Delete", "Löschen"}, {"Cancel", "Abbrechen"}}};

}  // namespace

render::Rect save_button_rect(SaveButton button) noexcept {
    return save_rows::button_rect(static_cast<std::size_t>(button), kWords.size());
}

SaveScreen::SaveScreen(std::shared_ptr<const LoadArt> art, std::unique_ptr<SaveHost> host, Language language)
    : art_(std::move(art)),
      host_(std::move(host)),
      language_(language),
      scroller_(save_rows::scroll_rect(), load_rows(LoadPage::saves).visible),
      buttons_({save_button_rect(SaveButton::save), save_button_rect(SaveButton::remove),
                save_button_rect(SaveButton::cancel)}) {
    refresh();
    // It begins on the slot used last.
    if (const auto last = std::ranges::find(slots_, true, &LoadLine::bright); last != slots_.end()) {
        chosen_ = static_cast<std::size_t>(last - slots_.begin());
        scroller_.show(*chosen_);
        refresh();
    }
}

// The slots as they are now; the lines in sight stay.
void SaveScreen::refresh() {
    slots_ = host_->slots();
    scroller_.set_total(slots_.size());
    if (chosen_ && *chosen_ >= slots_.size()) {  // one of the further slots was emptied
        chosen_.reset();
        naming_.reset();
    }
    buttons_.enable(static_cast<std::size_t>(SaveButton::save), chosen_.has_value());
    buttons_.enable(static_cast<std::size_t>(SaveButton::remove), chosen_ && slots_[*chosen_].can_go);
}

Transition SaveScreen::tick() {
    if (host_->saved()) {
        return Transition::pop();
    }
    if (host_->changed()) {
        refresh();
    }
    return Transition::stay();
}

// ---- input --------------------------------------------------------------------------------------------------------

// Whether the slot has no name to go on with: an empty one, and one with a damaged file, whose line only shows a mark
// (#597).
bool SaveScreen::nameless(std::size_t slot) const {
    const SaveRow::State state = slots_[slot].row.state;
    return state == SaveRow::State::empty || state == SaveRow::State::damaged;
}

void SaveScreen::start_naming(std::size_t slot) {
    chosen_ = slot;
    naming_ = Naming{.text = nameless(slot) ? std::string{} : slots_[slot].row.name};
    scroller_.show(slot);
    forget_mark();
    refresh();
    OPENMOO2_LOG_DEBUG("ui", "save window: the name of slot {} is typed", slot + 1);
}

Transition SaveScreen::save_chosen() {
    if (!chosen_) {
        return Transition::stay();
    }
    std::string name;  // empty = the app's default name
    if (naming_ ? naming_->touched || !nameless(*chosen_) : !nameless(*chosen_)) {
        name = naming_ ? naming_->text : slots_[*chosen_].row.name;
    }
    OPENMOO2_LOG_DEBUG("ui", "save window: saves to slot {}", *chosen_ + 1);
    naming_.reset();
    Transition next = host_->save(*chosen_, name);
    refresh();  // as it is on the disk now
    return next;
}

Transition SaveScreen::press(SaveButton button) {
    if (!buttons_.enabled(static_cast<std::size_t>(button))) {
        return Transition::stay();
    }
    switch (button) {
        case SaveButton::save:
            return save_chosen();
        case SaveButton::remove: {
            naming_.reset();  // the line shows again what the question names
            forget_mark();
            Transition box = host_->delete_slot(*chosen_);
            refresh();
            return box;
        }
        case SaveButton::cancel:
            break;
    }
    return Transition::pop();
}

TextWidth SaveScreen::letters() const {
    // A name of the game in the codes of its fonts, unlike the Remake's own texts.
    const render::FontSet* fonts = art_ && art_->metal ? art_->metal->fonts.get() : nullptr;
    render::TextStyle style;
    style.font = kLabel.font;
    style.hspace = kLabel.hspace;
    return [fonts, style](std::string_view text) {
        return fonts == nullptr ? std::int32_t{0} : render::text_width(*fonts, style, text);
    };
}

render::Rect SaveScreen::name_field() const {
    const render::Point at = save_rows::name_at(*chosen_ - std::min(*chosen_, scroller_.first()));
    return {at.x - 4, load_row_rect(LoadPage::saves, *chosen_ - std::min(*chosen_, scroller_.first())).y,
            kSaveNameWidth + 8, load_row_rect(LoadPage::saves, 0).h};
}

// True when the event was the field's.
bool SaveScreen::edit_name(const InputEvent& e) {
    const TextWidth width = letters();
    if (e.type == InputEvent::Type::key_down) {
        const TextRule rule{.signs = text_tools() != nullptr ? text_tools()->names : TextSigns::game,
                            .room = [&width](const std::string& name, std::size_t at, std::string_view sign) {
                                return name.size() < kSaveNameKeys &&
                                       width(std::string{name}.insert(at, sign)) <= kSaveNameWidth;
                            }};
        const bool mine = naming_->edit.key(naming_->text, e, rule, text_tools()) != TextEdit::Did::nothing;
        naming_->touched = naming_->touched || mine;
        return mine;
    }
    const std::int32_t left = name_field().x + 4;
    return naming_->edit.mouse(e, name_field(), naming_->text,
                               [&](render::Point at) { return sign_at(naming_->text, at.x - left, width); });
}

// The mark has the arrows and Enter; here are the letters of the buttons, and all keys while a name is typed.
Transition SaveScreen::key(const InputEvent& e) {
    if (e.key == Key::escape) {
        return Transition::pop();
    }
    if (naming_) {
        if (e.key == Key::enter) {
            return save_chosen();
        }
        (void)edit_name(e);
        return Transition::stay();
    }
    if (e.key == Key::del) {
        return press(SaveButton::remove);
    }
    for (std::size_t b = 0; e.key == Key::character && e.character != 0 && !e.ctrl && !e.alt && b < kWords.size();
         ++b) {
        if (e.character == save_rows::key_of(kWords, b, language_)) {
            return press(static_cast<SaveButton>(b));
        }
    }
    return Transition::stay();
}

std::optional<std::size_t> SaveScreen::row_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < scroller_.visible(); ++v) {
        if (scroller_.first() + v < slots_.size() && load_row_rect(LoadPage::saves, v).contains(at)) {
            return scroller_.first() + v;
        }
    }
    return std::nullopt;
}

Transition SaveScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(static_cast<SaveButton>(*clicked));
    }
    const bool down = e.type == InputEvent::Type::mouse_down;
    if (button_held || buttons_.active() || (naming_ && edit_name(e)) || scroller_.handle(e) || !down) {
        return Transition::stay();
    }
    if (e.button == MouseButton::right) {
        return Transition::pop();
    }
    if (const auto row = e.button == MouseButton::left ? row_at(e.pos) : std::nullopt) {
        start_naming(*row);
    }
    return Transition::stay();
}

void SaveScreen::press_lost() {
    scroller_.let_go();
    buttons_.let_go();
    other_opens();
}

void SaveScreen::other_opens() {
    if (naming_) {
        naming_->edit.end_drag();
    }
}

ClickSound SaveScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return buttons_.enabled(*b) ? ClickSound::button : ClickSound::none;
    }
    return row_at(at) || (scroller_.scrolls() && scroller_.bar().contains(at)) ? ClickSound::field : ClickSound::none;
}

MarkFields SaveScreen::mark_fields() const {
    MarkFields out;
    if (naming_) {  // the keys are the field's
        return out;
    }
    out.light = MarkLight::orange;
    for (std::size_t v = 0; v < scroller_.visible() && scroller_.first() + v < slots_.size(); ++v) {
        const std::size_t slot = scroller_.first() + v;
        if (slot == chosen_) {
            out.first = out.places.size();
        }
        const render::Rect row = load_row_rect(LoadPage::saves, v);
        out.add(row, static_cast<std::int64_t>(slot));
        out.lit_rows.push_back(metal_line(kLoadPanel, row, &scroller_));
    }
    if (!out.places.empty()) {
        const render::Rect top = load_row_rect(LoadPage::saves, 0);
        const LoadRows rows = load_rows(LoadPage::saves);
        out.lines = static_cast<std::int32_t>(rows.visible);
        out.list = render::Rect{top.x, top.y, top.w, out.lines * rows.pitch};
    }
    for (std::size_t b = 0; b < buttons_.count(); ++b) {
        if (buttons_.enabled(b)) {
            out.add_button(buttons_.rect(b));
        }
    }
    return out;
}

std::int32_t SaveScreen::scroll_list(std::int32_t lines) {
    const auto before = static_cast<std::int32_t>(scroller_.first());
    scroller_.scroll_by(lines);
    return static_cast<std::int32_t>(scroller_.first()) - before;
}

bool SaveScreen::show_entry(std::int64_t name) {
    if (name < 0 || static_cast<std::size_t>(name) >= slots_.size()) {
        return false;
    }
    scroller_.show(static_cast<std::size_t>(name));
    return true;
}

// ---- drawing ------------------------------------------------------------------------------------------------------

// The name that is typed: what is marked on dark blue, the cursor as the line under its place.
void SaveScreen::draw_name(NativePainter& painter, std::size_t visible_row) const {
    const TextLook& look = save_rows::lit_name();
    const render::Point at = save_rows::name_at(visible_row);
    const std::string_view text = naming_->text;
    const auto left_of = [&](std::size_t place) { return painter.line_width(look, text.substr(0, place)); };
    if (const auto [from, to] = naming_->edit.marked(text); from != to) {
        painter.surface().pixels().fill_rect({at.x + left_of(from) - 1, at.y - 2, left_of(to) - left_of(from) + 1, 12},
                                             painter.colour(kMarkColour));
    }
    painter.line(look, {at.x + left_of(naming_->edit.cursor(text)), at.y + 1}, "_");
    painter.line(look, at, text);
}

void SaveScreen::draw(Surface& surface) {
    if (!art_ || !art_->metal) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_->metal;
    NativePainter painter(surface, art.palette, art.fonts.get());
    constexpr Bilingual kTitle{"Save Game", "Spiel speichern"};
    draw_metal_panel(painter, art, kLoadPanel, kTitle.in(language_), 0);
    save_rows::draw_rules(painter, art, LoadPage::saves);
    for (std::size_t v = 0; v < scroller_.visible() && scroller_.first() + v < slots_.size(); ++v) {
        const std::size_t slot = scroller_.first() + v;
        LoadLine line = slots_[slot];
        line.bright = slot == chosen_;
        const bool typed = naming_ && slot == chosen_;
        save_rows::draw_save(painter, *art_, v, line, false, !typed);
        if (typed) {
            draw_name(painter, v);
        }
    }
    constexpr Bilingual kTyping{"Type a name, then press Enter or SAVE.",
                                "Gib einen Namen ein, dann Enter oder SPEICHERN."};
    constexpr Bilingual kChoose{"Choose the slot for this game.", "Wähle den Platz für dieses Spiel."};
    save_rows::draw_note(painter, {}, (naming_ ? kTyping : kChoose).in(language_));
    draw_scroll_bar(surface, art.scroll, scroller_);
    for (std::size_t b = 0; b < kWords.size(); ++b) {
        draw_socket(painter, art, buttons_.rect(b));
        draw_button(painter, art.button, buttons_.rect(b), kWords.at(b).in(language_), buttons_.held() == b,
                    buttons_.enabled(b));
    }
}

}  // namespace openmoo2::ui
