// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's window SAVE (save_screen.hpp).
#include "openmoo2/ui/save_screen.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "metal_list.hpp"
#include "openmoo2/core/log.hpp"
#include "save_rows.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {
namespace {

using metal_list::kLabel;

// In the order of SaveButton.
constexpr std::array<Bilingual, 3> kWords{{{"Save", "Speichern"}, {"Cancel", "Abbrechen"}, {"Delete", "Löschen"}}};
constexpr std::int32_t kLeft = 21, kRight = 185, kHalf = 151;  // places and width of the buttons

}  // namespace

render::Rect save_button_rect(SaveButton button) noexcept {
    const std::int32_t left = button == SaveButton::save ? kLeft : kRight;
    return kLoadPanel.button(left + kHalf / 2, kHalf, button == SaveButton::remove ? 0 : 1);
}

SaveScreen::SaveScreen(std::shared_ptr<const LoadArt> art, std::unique_ptr<SaveHost> host, Language language)
    : art_(std::move(art)),
      host_(std::move(host)),
      language_(language),
      scroller_(save_rows::scroll_rect(), load_rows(LoadPage::saves).visible),
      buttons_({save_button_rect(SaveButton::save), save_button_rect(SaveButton::cancel),
                save_button_rect(SaveButton::remove)}) {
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
    follow_mark();
    return Transition::stay();
}

// The slot the keys have gone to is the chosen one. Before everything else that may act on it: an arrow and the next
// key can come within one tick.
void SaveScreen::follow_mark() {
    if (marked_name() == mark_before_) {
        return;
    }
    mark_before_ = marked_name();
    if (!naming_ && mark_before_ && *mark_before_ >= 0 && static_cast<std::size_t>(*mark_before_) < slots_.size()) {
        chosen_ = static_cast<std::size_t>(*mark_before_);
        refresh();
    }
}

// ---- input --------------------------------------------------------------------------------------------------------

// Whether the slot has no name to go on with: an empty one, one with a damaged file, whose line only shows a mark
// (#597), and one that is called after one of several people.
bool SaveScreen::nameless(std::size_t slot) const {
    return !slots_[slot].name;
}

void SaveScreen::start_naming(std::size_t slot) {
    chosen_ = slot;
    naming_ = Naming{.text = slots_[slot].name.value_or(std::string{})};
    scroller_.show(slot);
    scroller_.let_go();  // the list stands still while a name is typed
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
        name = naming_ ? naming_->text : *slots_[*chosen_].name;
    }
    OPENMOO2_LOG_DEBUG("ui", "save window: saves to slot {}", *chosen_ + 1);
    Transition next = host_->save(*chosen_, name);
    if (next.kind ==
        Transition::Kind::pop) {  // else a box says what is wrong, and the typed name stays for another try
        naming_.reset();
    }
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
    return {at.x - 3, at.y + 1, kSaveNameWidth + 8, 17};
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
    const FieldPlace place{{name_field().x + 3, name_field().y + 4}, kSaveNameWidth};
    return naming_->edit.mouse(e, name_field(), naming_->text, [&](render::Point at) {
        return typed_line_at(place, naming_->text, naming_->edit, width, at);
    });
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
    if (e.repeat) {
        return Transition::stay();  // a key that is held asks nothing twice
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
    follow_mark();
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(static_cast<SaveButton>(*clicked));
    }
    const bool down = e.type == InputEvent::Type::mouse_down;
    if (button_held || buttons_.active() || (naming_ ? edit_name(e) : scroller_.handle(e)) || !down) {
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
    return row_at(at) || (!naming_ && scroller_.scrolls() && scroller_.bar().contains(at)) ? ClickSound::field
                                                                                           : ClickSound::none;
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
        if (slot == chosen_) {  // it is lit already (light_line)
            LitPart& none = out.parts.emplace_back();
            none.place = out.places.size();
        }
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
    if (naming_) {
        return 0;
    }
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

// The name that is typed: what is marked on dark blue, the cursor as the line under its place. Of a name that is longer
// than the field, as the original can make them, the part with the cursor.
void SaveScreen::draw_name(NativePainter& painter) const {
    const TextLook& look = save_rows::lit_name();
    save_rows::draw_field(painter, name_field());
    const std::string_view text = naming_->text;
    const TextWidth width = [&](std::string_view piece) { return painter.line_width(look, piece); };
    const std::size_t cursor = naming_->edit.cursor(text);
    const LineView view = line_view(text, cursor, kSaveNameWidth, width);
    render::Point at{name_field().x + 3, name_field().y + 4};
    painter.line(look, at, view.lead);
    at.x += view.lead.empty() ? 0 : width(view.lead);
    const auto left_of = [&](std::size_t place) { return width(text.substr(view.from, place - view.from)); };
    const auto [from, to] = naming_->edit.marked(text);
    if (const std::size_t begin = std::max(from, view.from), end = std::min(to, view.to); begin < end) {
        painter.surface().pixels().fill_rect(
            {at.x + left_of(begin) - 1, at.y - 2, left_of(end) - left_of(begin) + 1, 12}, painter.colour(kMarkColour));
    }
    painter.line(look, {at.x + left_of(cursor), at.y + 1}, "_");
    painter.line(look, at, text.substr(view.from, view.to - view.from));
}

// Below the list: which slots are seen, and what is to do.
std::string SaveScreen::note() const {
    const bool german = language_ == Language::german;
    std::string out;
    if (scroller_.scrolls()) {
        out = std::format("{} {}-{} {} {}. ", german ? "Plätze" : "Slots", scroller_.first() + 1,
                          scroller_.first() + scroller_.visible(), german ? "von" : "of", slots_.size());
    }
    return out + (naming_ ? (german ? "Enter speichert." : "Enter saves.")
                          : (german ? "Wähle einen Platz." : "Choose a slot."));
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
        if (slot == chosen_) {
            save_rows::light_line(painter, metal_line(kLoadPanel, load_row_rect(LoadPage::saves, v), &scroller_));
        }
        save_rows::draw_save(painter, *art_, v, line, false, !typed);
        if (typed) {
            draw_name(painter);
        }
    }
    save_rows::draw_note(painter, {}, note());
    draw_scroll_bar(surface, art.scroll, scroller_);
    draw_socket_field(painter, art, load_slot_field(), chosen_ ? slots_[*chosen_].tag : std::string{});
    for (std::size_t b = 0; b < kWords.size(); ++b) {
        draw_socket(painter, art, buttons_.rect(b));
        draw_button(painter, art.button, buttons_.rect(b), kWords.at(b).in(language_), buttons_.held() == b,
                    buttons_.enabled(b));
    }
}

}  // namespace openmoo2::ui
