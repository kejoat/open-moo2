// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The comfort settings screen (#161, docs/design/settings.md): a dialog over the running screen that looks like the
// original's own settings dialog (#233, ui/native_look.hpp, docs/design/native-look.md). Modern presentation only.
//
// The list is a table: a new setting is one line in settings_rows() (settings_screen.cpp); the switches of the tables
// kComfortFlags and kMoreOverlayFlags (core, #234) are rows by themselves. Groups, scrolling, help texts, clicks and
// keys follow from the table.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// ---- the table --------------------------------------------------------------------------------------------------

// The groups of the settings.
enum class SettingGroup : std::uint8_t { sound, display, monitor, access, overlays, controls, game };
inline constexpr std::size_t kSettingGroupCount = 7;
[[nodiscard]] Bilingual setting_group_title(SettingGroup group) noexcept;

// How a row is shown and stepped.
enum class SettingKind : std::uint8_t {
    volume,  // 0 .. 100 in steps of 10: ten segments
    choice,  // one of a few named values: shown at the right, a click takes the next one
    on_off,  // the switch in the left column
    action,  // no value: a click (or Space) asks the screen's action handler to do `SettingRow::action` (#292)
};

// One named value of a choice row.
struct SettingChoice {
    int value = 0;
    Bilingual label{};
};

// One setting: group, kind, texts in both languages and how to read and write it.
struct SettingRow {
    SettingGroup group = SettingGroup::game;
    SettingKind kind = SettingKind::on_off;
    Bilingual label{};  // short: the heading above already names the group
    Bilingual help{};   // at most three lines below the list
    std::function<int(const ComfortSettings&)> get{};
    std::function<void(ComfortSettings&, int)> set{};
    std::span<const SettingChoice> choices{};  // choice rows only
    std::string_view action{};                 // action rows only: what the handler is told ("import")
    std::string_view topic{};                  // rows about which the program may have something to say ("monitor")
    std::optional<Bilingual> other{};          // choice rows: the label of a value that is none of the choices
};

// Rows for members of ComfortSettings (or of a struct in it).
[[nodiscard]] SettingRow switch_row(SettingGroup group, Bilingual label, Bilingual help, bool ComfortSettings::* flag);
template <class Part>
[[nodiscard]] SettingRow switch_row(SettingGroup group, Bilingual label, Bilingual help, Part ComfortSettings::* part,
                                    bool Part::* flag) {
    return {group,
            SettingKind::on_off,
            label,
            help,
            [=](const ComfortSettings& v) { return v.*part.*flag ? 1 : 0; },
            [=](ComfortSettings& v, int on) { v.*part.*flag = on != 0; }};
}
[[nodiscard]] SettingRow volume_row(Bilingual label, Bilingual help, int ComfortSettings::* percent);
[[nodiscard]] SettingRow choice_row(SettingGroup group, Bilingual label, Bilingual help,
                                    std::span<const SettingChoice> choices, int ComfortSettings::* value);

// All rows in the order of the list; rows of one group stand together.
[[nodiscard]] const std::vector<SettingRow>& settings_rows();

// The next value up (+1) or down (-1), or around (0: what a click does): volumes by 10, choices to the next listed
// value (from a hand-edited value in between to the next listed one), switches on / off. False when nothing changed.
bool step_setting(ComfortSettings& values, const SettingRow& row, int direction);
// The label of the listed choice closest to the value.
[[nodiscard]] Bilingual setting_choice_label(const ComfortSettings& values, const SettingRow& row);

// ---- the screen -------------------------------------------------------------------------------------------------

// A line of the list: a heading or a row of the table.
struct SettingsLine {
    std::optional<SettingGroup> heading{};
    std::size_t row = 0;
};
// The lines of the window: headings and rows.
[[nodiscard]] std::vector<SettingsLine> settings_lines(std::span<const SettingRow> rows);

inline constexpr MetalPanel kSettingsPanel{{127, 22}, {106, 58}};
inline constexpr std::size_t kSettingsLinesVisible = 17;
[[nodiscard]] render::Rect settings_line_rect(std::size_t visible_line) noexcept;
[[nodiscard]] render::Rect settings_volume_rect(std::size_t visible_line) noexcept;  // the segments of a volume row
[[nodiscard]] render::Rect settings_button_rect(std::size_t index) noexcept;         // 0 defaults, 1 accept
[[nodiscard]] render::Rect settings_scroll_rect() noexcept;

// Called with the values after every change (final = false) and when the screen closes (final = true).
using SettingsHandler = std::function<void(const ComfortSettings& values, bool final)>;

// The settings window of the remake.
class SettingsScreen final : public Screen {
public:
    // Without `art` (no game data) the screen works but draws nothing. `rows` must outlive it.
    SettingsScreen(std::shared_ptr<const MetalArt> art, ComfortSettings initial, SettingsHandler handler,
                   std::span<const SettingRow> rows = settings_rows());

    [[nodiscard]] std::string_view name() const noexcept override { return "settings"; }
    // A popup: the screen it was opened from stays visible around it.
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] bool drag_from(render::Point /*press*/) const override {
        return volume_drag_.has_value() || scroller_.dragging();
    }
    void draw(Surface& surface) override;

    [[nodiscard]] const ComfortSettings& values() const noexcept { return values_; }
    // The row the explanation belongs to: under the pointer or chosen with the keys.
    [[nodiscard]] std::optional<std::size_t> focus() const noexcept { return focus_; }
    [[nodiscard]] const ListScroller& scroller() const noexcept { return scroller_; }
    // The line shown at `visible_line`, or null below the end of the list.
    [[nodiscard]] const SettingsLine* line_at(std::size_t visible_line) const noexcept;
    // What an action row does (the app opens the import screen from here): gets the row's `action`; without a handler
    // the row does nothing. The transition it returns is the screen's (a box, a screen to push).
    using ActionHandler = std::function<Transition(std::string_view action)>;
    [[nodiscard]] const std::shared_ptr<const MetalArt>& art() const noexcept { return art_; }
    // What the program says about a row right now, in place of its explanation (the look of an old monitor that is not
    // possible here, #307). Asked at every drawing.
    using Note = std::function<std::optional<Bilingual>(const SettingRow& row)>;
    void set_note(Note note) { note_ = std::move(note); }
    // Called before every event and drawing: rows that show something outside the settings (the window, #536) bring
    // their choices up to date. The number of rows stays.
    void set_refresh(std::function<void()> refresh) { refresh_ = std::move(refresh); }
    // The explanation shown for `row`: the program's note, else the row's own.
    [[nodiscard]] Bilingual explanation(std::size_t row) const;
    void set_action_handler(ActionHandler handler) { action_ = std::move(handler); }
    // The keys the page of the keys (#299) changes while this screen waits under it.
    [[nodiscard]] const KeyBindings& key_bindings() const noexcept { return values_.keys; }
    void set_key_bindings(const KeyBindings& keys) {
        values_.keys = keys;
        changed();
    }

private:
    Transition close();
    void changed();
    // The original's values for everything on the screen; the language and the remembered rule choice stay.
    [[nodiscard]] ComfortSettings defaults() const;
    void restore_defaults();
    [[nodiscard]] std::optional<std::size_t> visible_line(render::Point at) const noexcept;
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;
    void set_volume(std::size_t row, std::int32_t pointer_x);
    void move_focus(int direction);
    Transition key(const InputEvent& event);
    Transition act(std::size_t row);

    std::shared_ptr<const MetalArt> art_;
    ComfortSettings values_;
    SettingsHandler handler_;
    std::span<const SettingRow> rows_;
    std::vector<SettingsLine> lines_;
    ListScroller scroller_;
    ButtonRow buttons_;
    std::optional<std::size_t> focus_{};
    std::optional<std::size_t> volume_drag_{};  // the volume row that follows the pointer
    ActionHandler action_{};
    Note note_{};
    std::function<void()> refresh_{};
};

}  // namespace openmoo2::ui
