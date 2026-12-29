// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The message log window (#293, docs/design/message-log.md): the messages of the last turns, newest first, in the look
// of the original's dialogs (#233, native-look.md): the turn, a letter for the kind, the text. A row of switches
// filters by kind; a click on a message that has a place goes there. Remake only. The window shows one empire's
// messages: the caller hands in only those.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/message_log.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

inline constexpr MetalPanel kLogPanel{{62, 22}, {236, 58}};
inline constexpr std::size_t kLogLinesVisible = 17;  // two rows of switches (4 + 3 kinds) and 15 messages
inline constexpr std::size_t kLogSwitchRows = 2;
inline constexpr std::size_t kLogRowsVisible = kLogLinesVisible - kLogSwitchRows;

// Where the parts are (screen pixels); `visible_row` counts from the first message shown.
[[nodiscard]] render::Rect log_row_rect(std::size_t visible_row) noexcept;
[[nodiscard]] render::Rect log_chip_rect(std::size_t kind) noexcept;
[[nodiscard]] render::Rect log_button_rect(std::size_t index) noexcept;  // 0 all kinds, 1 close
[[nodiscard]] render::Rect log_scroll_rect() noexcept;
// What stands below the list for a message that is pointed at: all of it, and what a click does. `goes_on`: the next
// row has the rest of it.
[[nodiscard]] std::string log_message_help(const TurnEvent& event, Language language, bool goes_on = false);
// Whether the row below `row` of the shown messages has the rest of it (#2224).
[[nodiscard]] bool log_part_goes_on(std::span<const TurnEvent> shown, std::size_t row) noexcept;

// The explanation below the list as it is drawn (#1843): all of `text` if any way holds it. Three lines; four lines
// closer together for a long one; else the small letters; else without `message`'s click hint; else it ends in "...".
struct LogHelp {
    std::vector<std::string> lines{};  // in the font's own characters, for NativePainter::line
    TextLook look{};
    std::int32_t pitch = 0;
};
[[nodiscard]] LogHelp log_help(const NativePainter& painter, std::string_view text, std::string_view message);

// The list of this turn's messages with a switch per kind.
class MessageLogScreen final : public Screen {
public:
    // What a click on a message with a place does: the screen that shows the place (the log closes for it), or a stay.
    using Jump = std::function<Transition(const TurnEvent&)>;
    // `events` newest first, all kinds. `mask` = the kinds shown; `filter_changed` hears of every change of it.
    MessageLogScreen(std::shared_ptr<const MetalArt> art, std::vector<TurnEvent> events, Language language,
                     std::uint8_t mask, Jump jump, std::function<void(std::uint8_t)> filter_changed = {});

    [[nodiscard]] std::string_view name() const noexcept override { return "message-log"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        scroller_.let_go();
        buttons_.let_go();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    // A row or line counts where the button is let go (docs/re/input-fields.md): the whole screen is one field.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    // The messages in sight, the switches of the kinds, the two buttons; a right click closes the log.
    [[nodiscard]] MarkFields mark_fields() const override;
    std::int32_t scroll_list(std::int32_t lines) override;
    bool show_entry(std::int64_t name) override;
    [[nodiscard]] bool left_by_right_click(render::Point /*at*/) const override { return true; }
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroller_.track().contains(press); }
    void draw(Surface& surface) override;

    [[nodiscard]] std::uint8_t mask() const noexcept { return mask_; }
    // The messages of the shown kinds, newest first.
    [[nodiscard]] const std::vector<TurnEvent>& shown() const noexcept { return shown_; }
    [[nodiscard]] const ListScroller& scroller() const noexcept { return scroller_; }
    [[nodiscard]] std::optional<std::size_t> focus() const noexcept { return focus_; }
    // The tooltip (comfort `tooltips`) at a screen point: the whole text of a message, the name of a kind; "" = none.
    [[nodiscard]] std::string tooltip(render::Point at) const;

private:
    void toggle(std::size_t kind);
    void show_all();
    void refilter();
    Transition close() const;
    Transition go(std::size_t index);
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;
    [[nodiscard]] std::optional<std::size_t> chip_at(render::Point at) const noexcept;
    void move_focus(int direction);
    void page(int rows);
    Transition key(const InputEvent& event);

    std::shared_ptr<const MetalArt> art_;
    std::vector<TurnEvent> all_;
    std::vector<TurnEvent> shown_{};
    std::vector<std::size_t> shown_at_{};  // where each of them stands in all_
    LiveLanguage language_;
    std::uint8_t mask_;
    Jump jump_;
    std::function<void(std::uint8_t)> filter_changed_;
    ListScroller scroller_;
    ButtonRow buttons_;
    std::optional<std::size_t> focus_{};       // the message the explanation belongs to
    std::optional<std::size_t> chip_focus_{};  // or the kind switch under the pointer
};

}  // namespace openmoo2::ui
