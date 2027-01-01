// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/settings_screen.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <string_view>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/colour_finder.hpp"

namespace openmoo2::ui {
namespace {

constexpr int kVolumeStep = 10;
constexpr std::int32_t kValueRight =
    kPageScrollLeft - 8;  // right edge of values and volume bars, from the panel's left
constexpr std::int32_t kScrollLeft = kPageScrollLeft;
constexpr std::int32_t kValueEdge = 8;  // so far left of a volume bar the pointer already counts for it
constexpr std::int32_t kTextDown = 4;   // from a line's top to its text
constexpr std::int32_t kFullRuleDown =
    kMetalFirstRow + static_cast<std::int32_t>(SettingsLayout::kMostLines) * kMetalRowPitch + 5;
constexpr std::int32_t kHelpBelowRule = 6;
constexpr std::int32_t kHelpLeft = 32;
constexpr std::int32_t kHelpWidth = kPageTextWidth;
constexpr std::int32_t kHelpPitch = 13;
constexpr std::size_t kHelpLines = 3;
constexpr MetalPanel kFullPanel = kPagePanel;
constexpr std::int32_t kMostPieces = 3;     // pieces of the side pipes a short page can do without
constexpr std::int32_t kButtonWidth = 120;  // of the only button of a dialog that leads on

// The texts of the dialog in the original's colours: orange labels, grey headings, green explanations.
constexpr TextLook kLabel{.font = 2,
                          .shade = {15, 5, 0},
                          .body = {63, 34, 0},
                          .outline = 4,
                          .shade_outline = formats::Vga6{15, 5, 0},
                          .hspace = 1};
constexpr TextLook kHeading{.font = 3, .shade = {22, 22, 25}, .body = {41, 41, 44}, .outline = 4};
constexpr TextLook kHelp{.font = 2, .shade = {0, 14, 0}, .body = {18, 36, 14}};

// A row that cannot be changed now, as the original darkens what cannot be pressed.
constexpr TextLook kDimLabel{.font = 2,
                             .shade = {8, 3, 0},
                             .body = {34, 18, 0},
                             .outline = 4,
                             .shade_outline = formats::Vga6{8, 3, 0},
                             .hspace = 1};

}  // namespace

// ---- lines and places -------------------------------------------------------------------------------------------

std::vector<SettingsLine> settings_lines(std::span<const SettingRow> rows) {
    std::vector<SettingsLine> lines;
    std::string_view last;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].there && !rows[i].there()) {
            continue;
        }
        const Bilingual& heading = rows[i].heading;
        if (!heading.en.empty() && heading.en != last) {
            lines.push_back({heading, i});
        }
        last = heading.en;
        lines.push_back({std::nullopt, i});
    }
    return lines;
}

// Takes out as many pieces as leave room for all lines; the middle of the dialog stays where it is.
SettingsLayout::SettingsLayout(std::size_t lines) noexcept : panel_(kFullPanel) {
    constexpr auto kFullRows = static_cast<std::int32_t>(kMostLines) * kMetalRowPitch;
    for (std::int32_t pieces = kMostPieces; pieces > 0; --pieces) {
        const auto fits = static_cast<std::size_t>((kFullRows - pieces * kMetalPieceHeight) / kMetalRowPitch);
        if (lines <= fits) {
            panel_.extra.h -= pieces * kMetalPieceHeight;
            panel_.at.y += pieces * kMetalPieceHeight / 2;
            visible_ = fits;
            return;
        }
    }
}

std::int32_t SettingsLayout::rule_down() const noexcept {
    return kFullRuleDown + panel_.extra.h - kFullPanel.extra.h;
}

render::Rect SettingsLayout::line(std::size_t visible_line) const noexcept {
    const render::Rect list = panel_.list();
    return {list.x, panel_.at.y + kMetalFirstRow + static_cast<std::int32_t>(visible_line) * kMetalRowPitch,
            panel_.at.x + kScrollLeft - 2 - list.x, kMetalRowPitch};
}

render::Rect SettingsLayout::volume(std::size_t visible_line) const noexcept {
    return {panel_.at.x + kValueRight - kVolumeBarSize.w, line(visible_line).y + 3, kVolumeBarSize.w, kVolumeBarSize.h};
}

render::Rect SettingsLayout::only_button() const noexcept {
    return panel_.button(panel_.rect().w / 2, kButtonWidth);
}

render::Rect SettingsLayout::scroll() const noexcept {
    const render::Rect list = panel_.list();
    return {panel_.at.x + kScrollLeft, list.y + 2, kScrollBarWidth, rule_down() - 2 - (list.y - panel_.at.y)};
}

// ---- the screen -------------------------------------------------------------------------------------------------

// The dialog of a page; `handler` gets every change, and once more on closing.
SettingsScreen::SettingsScreen(std::shared_ptr<const MetalArt> art, ComfortSettings initial, SettingsHandler handler,
                               SettingsList list)
    : art_(std::move(art)),
      values_(std::move(initial)),
      opened_(values_),
      handler_(std::move(handler)),
      list_(std::move(list)),
      lines_(settings_lines(list_.rows)),
      layout_(lines_.size()),
      scroller_(layout_.scroll(), layout_.visible()),
      buttons_(list_.menu ? std::vector{layout_.only_button()} : page_button_rects(layout_.panel())) {
    scroller_.set_total(lines_.size());
    OPENMOO2_LOG_DEBUG("ui", "settings: '{}' opened with {} rows", list_.title.en, list_.rows.size());
    tell_defaults();
}

bool SettingsScreen::shown(std::size_t row) const noexcept {
    return std::ranges::any_of(lines_, [row](const SettingsLine& line) { return !line.heading && line.row == row; });
}

// What the rows show may have changed outside, and with it which of them are there. The dialog keeps its height.
void SettingsScreen::refresh_rows() {
    if (refresh_) {
        refresh_(values_, list_.rows);
    }
    std::vector<SettingsLine> now = settings_lines(list_.rows);
    if (std::ranges::equal(now, lines_, {}, &SettingsLine::row, &SettingsLine::row)) {
        return;
    }
    lines_ = std::move(now);
    scroller_.set_total(lines_.size());
    if (focus_ && !shown(*focus_)) {
        focus_.reset();
    }
    tell_defaults();
}

void SettingsScreen::set_lock(Lock lock) {
    lock_ = std::move(lock);
    tell_defaults();
}

// The fresh values of this page's rows; the player's work and what a lock holds stay.
ComfortSettings SettingsScreen::defaults() const {
    const ComfortSettings fresh = default_comfort_settings();
    ComfortSettings out = values_;
    for (std::size_t i = 0; i < list_.rows.size(); ++i) {
        const SettingRow& row = list_.rows[i];
        if (row.standard || !shown(i) || locked(row)) {
            continue;
        }
        if (row.reset) {
            if (*row.reset) {
                (*row.reset)(out);
            }
        } else if (row.kind != SettingKind::action) {
            row.set(out, row.get(fresh));
        }
    }
    return out;
}

bool SettingsScreen::at_defaults() const {
    return defaults() == values_ && std::ranges::all_of(list_.rows, [this](const SettingRow& row) {
               return !row.standard || row.get(values_) == *row.standard || locked(row);
           });
}

std::vector<std::string> SettingsScreen::restored_rows() const {
    std::vector<std::string> keys;
    for (std::size_t i = 0; i < list_.rows.size(); ++i) {
        const SettingRow& row = list_.rows[i];
        const bool stays = !shown(i) || (row.reset && !*row.reset);
        if (!stays && !locked(row)) {
            keys.emplace_back(row.key);
        }
    }
    return keys;
}

void SettingsScreen::set_released(Released released, std::vector<std::string> typed) {
    released_ = std::move(released);
    typed_ = std::move(typed);
    tell_defaults();
}

// The button "Defaults" is dimmed when there is nothing to restore.
void SettingsScreen::tell_defaults() {
    if (!list_.menu) {
        const auto typed = [this](const std::string& key) { return std::ranges::find(typed_, key) != typed_.end(); };
        buttons_.enable(static_cast<std::size_t>(PageButton::standard),
                        !at_defaults() || (!typed_.empty() && std::ranges::any_of(restored_rows(), typed)));
    }
}

// Tells the app of a changed value.
void SettingsScreen::changed() {
    touched_ = true;
    tell_defaults();
    if (handler_) {
        OPENMOO2_LOG_DEBUG("ui", "settings: values changed");
        handler_(values_, false);
    }
}

void SettingsScreen::restore_defaults() {
    OPENMOO2_LOG_DEBUG("ui", "settings: defaults restored");
    values_ = defaults();
    values_ = defaults();  // once more: a default may have unlocked a row of this page (speakers, music from behind)
    for (const SettingRow& row : list_.rows) {
        if (row.standard && !locked(row) && row.get(values_) != *row.standard) {
            row.set(values_, *row.standard);
        }
    }
    if (released_) {
        released_(restored_rows());
    }
    typed_.clear();
    changed();
    refresh_rows();  // another sound device, now in use, may have brought a row back: it goes back with the same press
    if (ComfortSettings now = defaults(); !(now == values_)) {
        values_ = std::move(now);
        if (released_) {
            released_(restored_rows());
        }
        changed();
    }
}

// The app may say more about a row than its own help text; first of all why it cannot be changed.
Bilingual SettingsScreen::explanation(std::size_t row) const {
    if (const auto why = locked(list_.rows[row])) {
        return *why;
    }
    if (note_) {
        if (const auto said = note_(list_.rows[row])) {
            return *said;
        }
    }
    return list_.rows[row].help;
}

std::string SettingsScreen::explained(std::size_t row, KeyForm form) const {
    std::string out = with_keys(explanation(row).in(values_.language), values_.keys, values_.language, form);
    if (const auto more = remark_ && !locked(list_.rows[row]) ? remark_(list_.rows[row]) : std::nullopt) {
        out += " " + std::string{more->in(values_.language)};
    }
    return out;
}

// Closes and tells the app for the last time.
Transition SettingsScreen::close() {
    OPENMOO2_LOG_DEBUG("ui", "settings: closed");
    if (handler_) {
        handler_(values_, true);
    }
    return Transition::pop();
}

// Closes and takes back what was changed.
Transition SettingsScreen::cancel() {
    OPENMOO2_LOG_DEBUG("ui", "settings: cancelled, something changed: {}", touched_);
    if (touched_) {
        values_ = opened_;
        if (undo_) {
            undo_();
        } else if (handler_) {
            handler_(values_, false);
        }
    }
    return Transition::pop();
}

// What a button does; a letter does the same.
Transition SettingsScreen::press(PageButton button) {
    switch (button) {
        case PageButton::accept:
            return close();
        case PageButton::standard:
            if (buttons_.enabled(static_cast<std::size_t>(button))) {
                restore_defaults();
            }
            break;
        case PageButton::cancel:
            return cancel();
    }
    return Transition::stay();
}

// The line, visible line or setting row under a place.
const SettingsLine* SettingsScreen::line_at(std::size_t visible_line) const noexcept {
    const std::size_t i = scroller_.first() + visible_line;
    return visible_line < layout_.visible() && i < lines_.size() ? &lines_[i] : nullptr;
}

std::optional<std::size_t> SettingsScreen::visible_line(render::Point at) const noexcept {
    for (std::size_t v = 0; v < layout_.visible(); ++v) {
        if (layout_.line(v).contains(at)) {
            return v;
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> SettingsScreen::row_at(render::Point at) const noexcept {
    const auto v = visible_line(at);
    const SettingsLine* line = v ? line_at(*v) : nullptr;
    return line != nullptr && !line->heading ? std::optional{line->row} : std::nullopt;
}

// Volume from the pointer's place on the bar.
void SettingsScreen::set_volume(std::size_t row, std::int32_t pointer_x) {
    const render::Rect bar = layout_.volume(0);
    // Every segment stands for 10 %; left of the first one is silence.
    const int value =
        pointer_x < bar.x ? 0 : std::min(kVolumeMax, ((pointer_x - bar.x) * 10 / bar.w + 1) * kVolumeStep);
    if (list_.rows[row].get(values_) != value) {
        list_.rows[row].set(values_, value);
        OPENMOO2_LOG_DEBUG("ui", "settings: '{}' set to {}", list_.rows[row].label.en, value);
        changed();
    }
}

std::optional<std::size_t> SettingsScreen::value_at(render::Point at) const {
    const auto line = visible_line(at);
    const auto row = row_at(at);
    if (!row || locked(list_.rows[*row])) {
        return std::nullopt;
    }
    const SettingKind kind = list_.rows[*row].kind;
    // The column of the volume bars at least, so the field stays the same while short and long words change.
    std::int32_t left = layout_.volume(0).x - kValueEdge;
    left = *line < value_left_.size() ? std::min(left, value_left_[*line]) : left;
    return (kind == SettingKind::volume || kind == SettingKind::choice) && at.x >= left ? row : std::nullopt;
}

bool SettingsScreen::wheel_changes(const InputEvent& e) {
    if (!values_.comforts.wheel_settings || volume_drag_) {
        wheel_run_.reset();
        scroller_.handle(e);
        return false;
    }
    if (resting_ && rests_elsewhere_ && e.pos == *resting_) {
        return true;  // the page has moved under the pointer: as a click, it does not count
    }
    if (!wheel_run_ || wheel_run_->at != e.pos) {
        const auto row = value_at(e.pos);
        wheel_run_ = row ? std::optional{WheelRun{e.pos, row}} : std::nullopt;
    }
    if (!wheel_run_ || !wheel_run_->row) {
        const std::size_t before = scroller_.first();
        scroller_.handle(e);
        if (scroller_.first() != before) {
            wheel_run_ = WheelRun{e.pos, std::nullopt};
        }
        return false;
    }
    const SettingRow& row = list_.rows[*wheel_run_->row];
    focus_ = wheel_run_->row;
    if (locked(row) || wheel_waits_) {
        return true;
    }
    const int direction = (e.wheel > 0) != row.falls ? 1 : -1;
    const std::int32_t steps = row.window ? 1 : std::abs(e.wheel);
    bool other = false;
    for (std::int32_t i = 0; i < steps && step_setting(values_, row, direction); ++i) {
        other = true;
    }
    if (other) {
        wheel_waits_ = row.window;
        changed();
    }
    return true;
}

// Arrow keys move the marked row and keep it visible.
void SettingsScreen::move_focus(int direction) {
    if (list_.rows.empty()) {
        return;
    }
    int seen = 0;  // without a mark Down begins at the first row in sight
    for (std::size_t v = layout_.visible(); v-- > 0;) {
        const SettingsLine* line = line_at(v);
        seen = line != nullptr && !line->heading ? static_cast<int>(line->row) : seen;
    }
    const auto last = static_cast<int>(list_.rows.size()) - 1;
    int next = focus_ ? static_cast<int>(*focus_) + direction : (direction > 0 ? seen : last);
    while (next >= 0 && next <= last && !shown(static_cast<std::size_t>(next))) {
        next += direction;
    }
    if (next >= 0 && next <= last) {  // else the mark is at an end already
        focus_ = static_cast<std::size_t>(next);
    }
    if (!focus_) {
        return;
    }
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        if (!lines_[i].heading && lines_[i].row == *focus_) {
            if (i > 0 && lines_[i - 1].heading) {
                scroller_.show(i - 1);  // with the heading above it
            }
            scroller_.show(i);
        }
    }
}

// The list was scrolled under the mark: it goes to the nearest row in sight.
void SettingsScreen::focus_in_sight() {
    std::optional<std::size_t> nearest;
    for (std::size_t v = 0; focus_ && v < layout_.visible(); ++v) {
        const SettingsLine* line = line_at(v);
        if (line != nullptr && !line->heading && (!nearest || line->row <= *focus_)) {
            nearest = line->row;
        }
    }
    focus_ = nearest ? nearest : focus_;
}

// A row that does something on a click.
Transition SettingsScreen::act(std::size_t row) {
    if (!action_) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "settings: action '{}' asked", setting_action(list_.rows[row]));
    return action_(setting_action(list_.rows[row]));
}

// F1: what the keys do here.
Transition SettingsScreen::key_help() const {
    if (!art_ || !art_->help) {
        return Transition::stay();
    }
    constexpr Bilingual kTitle{"Keys", "Tasten"};
    constexpr Bilingual kText{
        "Up and Down choose a line, Left and Right change its value, Space switches it or opens its window. Page Up, "
        "Page Down, Home, End and the wheel scroll. A right click on a line shows its explanation in a box. Every "
        "change "
        "can be seen at once. Enter or A keeps the changes, Esc, F10 or C takes them all back, D sets this page to its "
        "default values.",
        "Hoch und Runter wählen eine Zeile, Links und Rechts ändern ihren Wert, die Leertaste schaltet um oder öffnet "
        "das Fenster. Bild auf, Bild ab, Pos1, Ende und das Mausrad blättern. Ein Rechtsklick auf eine Zeile zeigt "
        "ihre Erklärung. Jede Änderung ist sofort zu sehen. Enter oder U übernimmt die Änderungen, Esc, F10 oder A "
        "macht alle rückgängig, S setzt diese Seite auf den Standard."};
    return Transition::push(std::make_unique<HelpBoxScreen>(art_->help, std::string{kTitle.in(values_.language)},
                                                            std::string{kText.in(values_.language)}));
}

// Keys.
Transition SettingsScreen::key(const InputEvent& e) {
    const auto step = [&](int direction) {
        if (focus_ && !locked(list_.rows[*focus_]) && step_setting(values_, list_.rows[*focus_], direction)) {
            changed();
        }
    };
    const auto page = static_cast<std::int32_t>(layout_.visible()) - 1;
    switch (e.key) {
        case Key::enter:
            return list_.menu && focus_ ? act(*focus_) : close();
        case Key::escape:
            return cancel();
        case Key::character:
            if (const auto button = page_button_of_key(e, values_.language); button && !list_.menu) {
                return press(*button);
            }
            break;
        case Key::function:
            return e.number == 10 ? cancel() : e.number == 1 ? key_help() : Transition::stay();
        case Key::up:
            move_focus(-1);
            break;
        case Key::down:
            move_focus(1);
            break;
        case Key::left:
            step(-1);
            break;
        case Key::right:
            step(1);
            break;
        case Key::space:
            if (focus_ && list_.rows[*focus_].kind == SettingKind::action) {
                return act(*focus_);
            }
            step(0);
            break;
        case Key::page_up:
            scroller_.scroll_by(-page);
            focus_in_sight();
            break;
        case Key::page_down:
            scroller_.scroll_by(page);
            focus_in_sight();
            break;
        case Key::home:
            scroller_.scroll_to(0);
            focus_in_sight();
            break;
        case Key::end:
            scroller_.scroll_to(lines_.size());
            focus_in_sight();
            break;
        default:
            break;
    }
    return Transition::stay();
}

// Mouse and keys of the window.
void SettingsScreen::resized(std::optional<render::Point> own, render::Point at) {
    set_frame_shift(0, 0);
    const render::Point centred = in_frame(at);
    const bool on_page = own && layout_.panel().rect().contains(*own);
    if (on_page) {
        set_frame_shift(centred.x - own->x, centred.y - own->y);
    }
    resting_ = in_frame(at);
    if (wheel_run_) {
        wheel_run_->at = *resting_;  // the same line lies there again
    }
    rests_elsewhere_ = on_page && (row_at(*resting_) != row_at(*own) || buttons_.at(*resting_) != buttons_.at(*own));
    OPENMOO2_LOG_DEBUG("ui", "settings: another size, the pointer is at {},{} of the page{}", resting_->x, resting_->y,
                       rests_elsewhere_ ? ", on another line: a click does not count" : "");
}

Transition SettingsScreen::handle(const InputEvent& e) {
    refresh_rows();
    if (resting_ && (e.type == InputEvent::Type::mouse_move || e.type == InputEvent::Type::mouse_down)) {
        if (e.pos == *resting_ && (e.type == InputEvent::Type::mouse_move || rests_elsewhere_)) {
            return Transition::stay();
        }
        if (e.pos != *resting_) {
            resting_.reset();
        }
    }
    // A key or the other mouse button may open a box, which then gets the release: the drag ends here.
    if (e.type == InputEvent::Type::key_down || (e.type == InputEvent::Type::mouse_down && volume_drag_)) {
        volume_drag_.reset();
        scroller_.let_go();
    }
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    if (volume_drag_) {
        if (e.type == InputEvent::Type::mouse_move) {
            set_volume(*volume_drag_, e.pos.x);
            return Transition::stay();
        }
        if (e.type == InputEvent::Type::mouse_up) {
            volume_drag_.reset();
            return Transition::stay();
        }
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return list_.menu ? cancel() : press(kPageButtons[*clicked]);  // the only one of a menu is Return
    }
    if (button_held || buttons_.active()) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_wheel && e.wheel != 0) {
        if (!wheel_changes(e)) {
            focus_ = row_at(e.pos);  // another row is under the pointer now
            focus_in_sight();
        }
        return Transition::stay();
    }
    if (scroller_.handle(e)) {
        focus_in_sight();
        return Transition::stay();
    }
    // Over a row.
    const auto row = row_at(e.pos);
    if (e.type == InputEvent::Type::mouse_move) {
        if (row) {
            focus_ = row;
        }
        return Transition::stay();
    }
    if (e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    if (e.button == MouseButton::right) {
        if (!row) {
            return cancel();
        }
        if (art_ && art_->help) {
            const SettingRow& r = list_.rows[*row];
            OPENMOO2_LOG_DEBUG("ui", "settings: help box of row {}", *row);
            return Transition::push(std::make_unique<HelpBoxScreen>(
                art_->help, std::string{r.label.in(values_.language)}, explained(*row)));
        }
        return Transition::stay();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (!layout_.panel().rect().contains(e.pos)) {
        // A click beside the dialog leaves it, as in the original's menu. With something changed it does nothing: it
        // is too easily done to throw the changes away, or to keep them.
        return touched_ ? Transition::stay() : cancel();
    }
    if (row) {
        focus_ = row;
        if (locked(list_.rows[*row])) {
            return list_.rows[*row].kind == SettingKind::action ? act(*row) : Transition::stay();
        }
        if (list_.rows[*row].kind == SettingKind::volume) {
            if (e.pos.x >= layout_.volume(0).x - kValueEdge) {
                volume_drag_ = row;
                set_volume(*row, e.pos.x);
            }
        } else if (list_.rows[*row].kind == SettingKind::action) {
            return act(*row);
        } else if (step_setting(values_, list_.rows[*row], 0)) {
            changed();
        }
    }
    return Transition::stay();
}

// A volume bar takes the press itself.
std::vector<HeldButton> SettingsScreen::held_buttons() const {
    std::vector<HeldButton> out = held_list(buttons_, scroller_);
    // A volume's segments follow the button, so they see the press; the other rows count where it is let go.
    const HeldButton rest = out.back();
    out.pop_back();
    for (std::size_t v = 0; v < layout_.visible(); ++v) {
        const SettingsLine* line = line_at(v);
        if (line != nullptr && !line->heading && list_.rows[line->row].kind == SettingKind::volume &&
            !locked(list_.rows[line->row])) {
            const render::Rect bar = layout_.volume(v);
            const render::Rect row = layout_.line(v);
            out.push_back(
                {.field = {bar.x - kValueEdge, row.y, row.x + row.w - bar.x + kValueEdge, row.h}, .own = true});
        }
    }
    out.push_back(rest);
    return out;
}

ClickSound SettingsScreen::click_sound(render::Point at) const {
    if (resting_ && rests_elsewhere_ && at == *resting_) {
        return ClickSound::none;
    }
    if (const auto b = buttons_.at(at)) {
        return buttons_.enabled(*b) ? ClickSound::button : ClickSound::none;
    }
    const bool scrolls = scroller_.scrolls() && scroller_.bar().contains(at);
    const auto row = row_at(at);
    if (row && list_.rows[*row].kind != SettingKind::action && locked(list_.rows[*row])) {
        return ClickSound::none;
    }
    return scrolls || row || (!touched_ && !layout_.panel().rect().contains(at)) ? ClickSound::field : ClickSound::none;
}

// The line the keys stand on, for the mark's light.
MarkFields SettingsScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    const bool switches =
        std::ranges::any_of(list_.rows, [](const SettingRow& row) { return row.kind == SettingKind::on_off; });
    for (std::size_t v = 0; art_ && focus_ && v < layout_.visible(); ++v) {
        if (const SettingsLine* line = line_at(v); line != nullptr && !line->heading && line->row == *focus_) {
            out.chosen =
                metal_line(layout_.panel(), layout_.line(v), &scroller_, switches ? art_->column[0].size.w : 0);
        }
    }
    return out;
}

// The picture's right edge and middle lie at `right_middle`.
void SettingsScreen::draw_small_picture(Surface& surface, const render::PointerFilmPtr& film,
                                        render::Point right_middle) {
    if (!film || film->pictures.empty()) {
        return;
    }
    if (small_.of != film || small_.palette != surface.palette()) {
        constexpr std::int32_t kLine = 16;  // a line of the list: every sample is as high, whatever its size (#2981)
        small_ = {film, surface.palette(), kLine, {}};
        const render::Rgba32Image picture = render::pointer_in_size(film->pictures.front(), small_.side);
        // The nearest colour the screen below has: over the main menu violet and olive are grey (2026-12-30).
        const auto nearest = [&](const formats::Vga6& want) {
            const auto first = small_.palette.begin() + 1;  // colour 0 is the empty one of the original's pictures
            const auto best = std::ranges::min_element(
                first, small_.palette.end(), {}, [&want](const formats::Vga6& c) { return colour_distance(c, want); });
            return static_cast<std::int16_t>(best - small_.palette.begin());
        };
        for (std::size_t i = 0; i + 3 < picture.bytes.size(); i += 4) {
            const auto part = [&](std::size_t k) { return static_cast<std::uint8_t>(picture.bytes[i + k] >> 2U); };
            small_.dots.push_back(picture.bytes[i + 3] < 128 ? std::int16_t{-1} : nearest({part(0), part(1), part(2)}));
        }
    }
    for (std::size_t i = 0; i < small_.dots.size(); ++i) {
        const auto at = static_cast<std::int32_t>(i);
        if (small_.dots[i] >= 0) {
            surface.pixels().put(
                {right_middle.x - small_.side + at % small_.side, right_middle.y - small_.side / 2 + at / small_.side},
                static_cast<std::uint8_t>(small_.dots[i]));
        }
    }
}

// The dialog: rows, scroll bar, the marked row's help and the two buttons.
void SettingsScreen::draw(Surface& surface) {
    wheel_waits_ = false;
    if (!art_) {
        return;
    }
    refresh_rows();
    surface.clear_clip();
    const MetalArt& art = *art_;
    const Language lang = values_.language;
    NativePainter painter(surface, art.palette, art.fonts.get());
    const MetalPanel& panel = layout_.panel();
    const bool switches =
        std::ranges::any_of(list_.rows, [](const SettingRow& row) { return row.kind == SettingKind::on_off; });
    draw_metal_panel(painter, art, panel, list_.title.in(lang),
                     switches ? layout_.rule_down() - (panel.list().y - panel.at.y) : 0);
    draw_metal_rule(painter, art, panel, panel.at.y + layout_.rule_down());

    value_left_.assign(layout_.visible(), panel.at.x + kValueRight);
    for (std::size_t v = 0; v < layout_.visible(); ++v) {
        const SettingsLine* line = line_at(v);
        if (line == nullptr) {
            break;
        }
        const render::Rect r = layout_.line(v);
        const render::Point text_at{panel.at.x + kMetalLabelX, r.y + kTextDown};
        if (line->heading) {
            painter.text(kHeading, {text_at.x, r.y + 4}, line->heading->in(lang));
            continue;
        }
        const SettingRow& row = list_.rows[line->row];
        const TextLook& look = locked(row) ? kDimLabel : kLabel;
        painter.text(look, text_at, row.label.in(lang));
        switch (row.kind) {
            case SettingKind::on_off:
                draw_switch(painter, art, panel, r.y, row.get(values_) != 0);
                break;
            case SettingKind::volume: {
                const render::Rect bar = layout_.volume(v);
                draw_volume_bar(painter, art, {bar.x, bar.y}, row.get(values_));
                break;
            }
            case SettingKind::choice: {
                const std::int32_t wide = painter.text(look, {panel.at.x + kValueRight, text_at.y},
                                                       setting_choice_text(values_, row, lang), TextPlace::right);
                value_left_[v] -= wide;
                if (row.picture) {
                    constexpr std::int32_t kGap = 5;
                    draw_small_picture(surface, row.picture(row.get(values_)),
                                       {panel.at.x + kValueRight - wide - kGap, r.y + r.h / 2});
                    value_left_[v] -= kGap + small_.side;
                }
                break;
            }
            case SettingKind::action:
                if (row.value) {
                    painter.text(look, {panel.at.x + kValueRight, text_at.y}, row.value(lang), TextPlace::right);
                }
                break;
        }
    }
    draw_scroll_bar(surface, art.scroll, scroller_);

    {
        constexpr Bilingual kHint{"Point at a setting to read what it does.",
                                  "Zeige auf eine Einstellung, um zu lesen, was sie bewirkt."};
        constexpr Bilingual kMenuHint{"Every setting stands on one of these pages.",
                                      "Jede Einstellung steht auf einer dieser Seiten."};
        const Bilingual& hint = list_.menu ? kMenuHint : kHint;
        const auto wrapped = [&](KeyForm form) {
            return painter.wrap(kHelp, focus_ ? explained(*focus_, form) : std::string{hint.in(lang)}, kHelpWidth);
        };
        auto lines = wrapped(KeyForm::full);
        if (lines.size() > kHelpLines) {
            lines = wrapped(KeyForm::brief);  // long keys of the player's own
        }
        for (std::size_t i = 0; i < lines.size() && i < kHelpLines; ++i) {
            painter.line(kHelp,
                         {panel.at.x + kHelpLeft, panel.at.y + layout_.rule_down() + kHelpBelowRule +
                                                      static_cast<std::int32_t>(i) * kHelpPitch},
                         lines[i]);
        }
    }

    if (!list_.menu) {
        draw_page_buttons(painter, art, buttons_, lang);
        return;
    }
    constexpr Bilingual kBack{"Return", "Zurück"};
    draw_socket(painter, art, buttons_.rect(0));
    draw_button(painter, art.button, buttons_.rect(0), kBack.in(lang), buttons_.held() == 0, true);
}

}  // namespace openmoo2::ui
