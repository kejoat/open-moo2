// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/key_page_screen.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <string>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/key_map.hpp"

namespace openmoo2::ui {
namespace {

// The frame of the settings dialog, so both pages look alike.
// Places in the panel and text colours.
constexpr MetalPanel kPanel = kPagePanel;
constexpr std::array<std::int32_t, 2> kCellLeft{212, 304};
constexpr std::int32_t kCellWidth = 88;
constexpr std::int32_t kScrollLeft = kPageScrollLeft;
constexpr std::int32_t kTextDown = 4;
constexpr std::int32_t kRuleDown = kMetalFirstRow + static_cast<std::int32_t>(kKeyPageLines) * kMetalRowPitch + 4;
constexpr std::int32_t kNoteDown = kRuleDown + 6;
constexpr std::int32_t kNoteLeft = 32;
constexpr std::int32_t kNoteWidth = kPageTextWidth;
constexpr std::int32_t kNotePitch = 13;
constexpr std::size_t kNoteLines = 3;

constexpr TextLook kLabel{.font = 2, .shade = {0, 14, 0}, .body = {30, 54, 24}};
constexpr TextLook kKey{.font = 2, .shade = {22, 22, 25}, .body = {50, 50, 54}};
constexpr TextLook kTwice{.font = 2, .shade = {26, 0, 0}, .body = {62, 20, 14}};
constexpr TextLook kNote{.font = 2, .shade = {0, 14, 0}, .body = {18, 36, 14}};

}  // namespace

render::Rect key_page_line_rect(std::size_t visible_line) noexcept {
    const render::Rect list = kPanel.list();
    return {list.x, kPanel.at.y + kMetalFirstRow + static_cast<std::int32_t>(visible_line) * kMetalRowPitch,
            kPanel.at.x + kScrollLeft - 2 - list.x, kMetalRowPitch};
}

render::Rect key_page_cell_rect(std::size_t visible_line, std::size_t slot) noexcept {
    const render::Rect line = key_page_line_rect(visible_line);
    return {kPanel.at.x + kCellLeft[std::min<std::size_t>(slot, 1)], line.y, kCellWidth, line.h};
}

std::string key_cell_text(const KeyChord& chord, Language language) {
    if (language == Language::german && chord.shift && chord.kind == KeyChord::Kind::space) {
        return "Umsch+Leer";  // the whole word would run into the next key (#2577)
    }
    std::string text = shown_key(chord, language);
    constexpr std::string_view kLong = "Umschalt";
    if (text.starts_with(kLong)) {
        text.replace(0, kLong.size(), "Umsch");
    }
    return text;
}

// The page of the key bindings; `handler` gets every change.
KeyPageScreen::KeyPageScreen(std::shared_ptr<const MetalArt> art, const KeyBindings& bindings, Language language,
                             Handler handler)
    : art_(std::move(art)),
      bindings_(bindings),
      opened_(bindings),
      language_(language),
      handler_(std::move(handler)),
      scroller_({kPanel.at.x + kScrollLeft, kPanel.list().y + 2, kScrollBarWidth,
                 kRuleDown - 2 - (kPanel.list().y - kPanel.at.y)},
                kKeyPageLines),
      buttons_(page_button_rects(kPanel)) {
    scroller_.set_total(kKeyActions.size());
    OPENMOO2_LOG_DEBUG("ui", "key page: opened");
    buttons_.enable(static_cast<std::size_t>(PageButton::standard), !(bindings_ == KeyBindings{}));
}

std::string_view KeyPageScreen::name() const noexcept {
    return kKeyPageName;
}

// The action row or key cell under a point.
std::optional<std::size_t> KeyPageScreen::row_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < kKeyPageLines; ++v) {
        if (key_page_line_rect(v).contains(at) && scroller_.first() + v < kKeyActions.size()) {
            return scroller_.first() + v;
        }
    }
    return std::nullopt;
}

std::optional<std::pair<std::size_t, std::size_t>> KeyPageScreen::cell_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < kKeyPageLines; ++v) {
        for (std::size_t slot = 0; slot < 2; ++slot) {
            if (key_page_cell_rect(v, slot).contains(at) && scroller_.first() + v < kKeyActions.size()) {
                return std::pair{scroller_.first() + v, slot};
            }
        }
    }
    return std::nullopt;
}

// Who else uses the key of a cell: other actions, then the screens that have the letter themselves.
std::vector<std::string_view> KeyPageScreen::rivals(std::size_t action, std::size_t slot) const {
    std::vector<std::string_view> out;
    for (const std::size_t other : key_conflicts(bindings_, action, slot)) {
        out.push_back(language_ == Language::german ? kKeyActions[other].german : kKeyActions[other].english);
    }
    std::ranges::copy(hidden_letters(bindings_, action, slot, language_), std::back_inserter(out));
    return out;
}

// The line below the list: what to do, or who else uses the pointed key.
std::string KeyPageScreen::note() const {
    const bool de = language_ == Language::german;
    if (waiting_) {
        if (refused_) {
            return de ? "Diese Taste kann nicht belegt werden. Andere Taste drücken, Esc bricht ab."
                      : "This key cannot be chosen. Press another one, Esc cancels.";
        }
        return de ? "Neue Taste drücken. Entf: keine Taste, Esc: abbrechen."
                  : "Press the new key. Delete: no key, Esc: cancel.";
    }
    if (focus_) {
        const std::vector<std::string_view> others = rivals(focus_->first, focus_->second);
        if (!others.empty()) {
            std::string out = de ? "Doppelt belegt, auch: " : "Used twice, also by: ";
            for (std::size_t k = 0; k < others.size(); ++k) {
                out += std::string{k == 0 ? "" : ", "} + std::string{others[k]};
            }
            return out;
        }
    }
    return de ? "Taste anklicken, dann die neue drücken. Rechtsklick: wieder die Standardtaste."
              : "Click a key, then press the new one. Right click: back to the default key.";
}

// Tells the handler the new bindings.
void KeyPageScreen::changed() {
    buttons_.enable(static_cast<std::size_t>(PageButton::standard), !(bindings_ == KeyBindings{}));
    if (handler_) {
        handler_(bindings_);
    }
}

// Binds the key to the waiting cell.
void KeyPageScreen::choose(const KeyChord& chord) {
    OPENMOO2_LOG_DEBUG("ui", "key page: key {} of action {} changed", waiting_->second, waiting_->first);
    bindings_.keys[waiting_->first][waiting_->second] = chord;
    waiting_.reset();
    refused_ = false;
    changed();
}

// Back to the action's own keys.
void KeyPageScreen::reset_action(std::size_t action) {
    if (bindings_.keys[action] != kKeyActions[action].keys) {
        bindings_.keys[action] = kKeyActions[action].keys;
        changed();
        OPENMOO2_LOG_DEBUG("ui", "key page: action {} back to its own keys", action);
    }
}

// The list was scrolled under the mark: it goes to the nearest line in sight.
void KeyPageScreen::focus_in_sight() {
    if (focus_) {
        focus_->first = scroller_.nearest_seen(focus_->first);
    }
}

// While a cell waits, the next key is bound; else arrows move and Enter starts.
Transition KeyPageScreen::key(const InputEvent& e) {
    if (waiting_) {
        if (e.key == Key::escape) {
            waiting_.reset();
            refused_ = false;
        } else if (e.key == Key::del || e.key == Key::backspace) {
            choose({});
        } else {
            // Only what a settings line can hold, without Ctrl and Alt.
            const KeyChord chord = chord_of(e);
            const auto read = parse_key_chord(key_chord_name(chord));
            refused_ = chord.none() || e.ctrl || e.alt || !read || !(*read == chord);
            OPENMOO2_LOG_DEBUG("ui", "key page: key pressed for a binding, refused {}", refused_);
            if (!refused_) {
                choose(chord);
            }
        }
        return Transition::stay();
    }
    constexpr auto kPage = static_cast<std::int32_t>(kKeyPageLines) - 1;
    const auto move = [&](int rows, int slots) {
        const auto last = static_cast<int>(kKeyActions.size()) - 1;
        const int row =
            focus_ ? std::clamp(static_cast<int>(focus_->first) + rows, 0, last) : static_cast<int>(scroller_.first());
        const int slot = focus_ ? std::clamp(static_cast<int>(focus_->second) + slots, 0, 1) : 0;
        focus_ = std::pair{static_cast<std::size_t>(row), static_cast<std::size_t>(slot)};
        scroller_.show(focus_->first);
    };
    switch (e.key) {
        case Key::escape:
            return cancel();
        case Key::character:
            if (const auto button = page_button_of_key(e, language_)) {
                return press(*button);
            }
            break;
        case Key::up:
            move(-1, 0);
            break;
        case Key::down:
            move(1, 0);
            break;
        case Key::left:
            move(0, -1);
            break;
        case Key::right:
            move(0, 1);
            break;
        case Key::enter:
        case Key::space:
            waiting_ = focus_;
            if (!focus_) {
                move(0, 0);  // nothing is marked yet: the first line in sight
            }
            break;
        case Key::del:
            if (focus_) {
                reset_action(focus_->first);
            }
            break;
        case Key::page_up:
            scroller_.scroll_by(-kPage);
            focus_in_sight();
            break;
        case Key::page_down:
            scroller_.scroll_by(kPage);
            focus_in_sight();
            break;
        default:
            break;
    }
    return Transition::stay();
}

// The keys as they were when the page opened.
Transition KeyPageScreen::cancel() {
    OPENMOO2_LOG_DEBUG("ui", "key page: cancelled");
    waiting_.reset();
    if (!(bindings_ == opened_)) {
        bindings_ = opened_;
        changed();
    }
    return Transition::pop();
}

// What a button does; a letter does the same while no cell waits for a key.
Transition KeyPageScreen::press(PageButton button) {
    switch (button) {
        case PageButton::accept:
            return Transition::pop();
        case PageButton::standard:
            OPENMOO2_LOG_DEBUG("ui", "key page: all bindings reset");
            waiting_.reset();
            if (!(bindings_ == KeyBindings{})) {
                bindings_ = {};
                changed();
            }
            return Transition::stay();
        case PageButton::cancel:
            return cancel();
    }
    return Transition::stay();
}

// Buttons, scroll bar, hover, then clicks: cell, right click reset, beside the panel.
Transition KeyPageScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(kPageButtons[*clicked]);
    }
    if (button_held || buttons_.active()) {
        return Transition::stay();
    }
    if (scroller_.handle(e)) {
        if (!waiting_) {
            // With the wheel another cell is under the pointer now.
            if (const auto cell = cell_at(e.pos); cell && e.type == InputEvent::Type::mouse_wheel) {
                focus_ = cell;
            }
            focus_in_sight();
        } else {
            scroller_.show(waiting_->first);  // the next key goes to this cell: it stays in sight
        }
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_move) {
        if (const auto cell = cell_at(e.pos); cell && !waiting_) {
            focus_ = cell;
        }
        return Transition::stay();
    }
    if (e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    refused_ = false;
    if (e.button == MouseButton::right) {
        if (const auto row = row_at(e.pos)) {
            waiting_.reset();
            reset_action(*row);
            return Transition::stay();
        }
        return cancel();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (!kPanel.rect().contains(e.pos)) {
        return bindings_ == opened_ ? cancel() : Transition::stay();  // as every page: changes need a button
    }
    waiting_ = cell_at(e.pos);
    if (waiting_) {
        focus_ = waiting_;
    }
    return Transition::stay();
}

ClickSound KeyPageScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return buttons_.enabled(*b) ? ClickSound::button : ClickSound::none;
    }
    return cell_at(at) || (bindings_ == opened_ && !kPanel.rect().contains(at)) ? ClickSound::field : ClickSound::none;
}

// The line the keys stand on, and the key of the two, for the mark's light.
MarkFields KeyPageScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    if (focus_ && focus_->first >= scroller_.first() && focus_->first - scroller_.first() < scroller_.visible()) {
        const std::size_t seen = focus_->first - scroller_.first();
        out.lit_rows.push_back(metal_line(kPanel, key_page_line_rect(seen), &scroller_));
        out.chosen = key_page_cell_rect(seen, focus_->second);
    }
    return out;
}

void KeyPageScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_;
    const bool de = language_ == Language::german;
    NativePainter painter(surface, art.palette, art.fonts.get());
    draw_metal_panel(painter, art, kPanel, de ? "Tasten" : "Keys", 0);
    draw_metal_rule(painter, art, kPanel, kPanel.at.y + kRuleDown);
    for (std::size_t v = 0; v < kKeyPageLines && scroller_.first() + v < kKeyActions.size(); ++v) {
        const std::size_t i = scroller_.first() + v;
        const KeyAction& action = kKeyActions[i];
        const render::Rect r = key_page_line_rect(v);
        painter.text(kLabel, {kPanel.at.x + kKeyPageNameLeft, r.y + kTextDown}, de ? action.german : action.english);
        for (std::size_t slot = 0; slot < 2; ++slot) {
            const std::pair cell{i, slot};
            const bool twice = !rivals(i, slot).empty();
            std::string text = waiting_ == cell ? "?" : key_cell_text(bindings_.keys[i][slot], language_);
            if (twice) {
                text += " !";  // a sign, not only the colour
            }
            if (focus_ == cell) {
                text = "(" + text + ")";  // no square brackets: German fonts have umlauts on their codes
            }
            painter.text(twice ? kTwice : kKey, {key_page_cell_rect(v, slot).x, r.y + kTextDown}, text);
        }
    }
    draw_scroll_bar(surface, art.scroll, scroller_);
    const auto lines = painter.wrap(kNote, note(), kNoteWidth);
    for (std::size_t k = 0; k < lines.size() && k < kNoteLines; ++k) {
        painter.line(kNote,
                     {kPanel.at.x + kNoteLeft, kPanel.at.y + kNoteDown + static_cast<std::int32_t>(k) * kNotePitch},
                     lines[k]);
    }
    draw_page_buttons(painter, art, buttons_, language_);
}

}  // namespace openmoo2::ui
