// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The dialog of a settings page (#161, #540, docs/design/settings.md): it opens over the running screen and looks like
// the original's own settings dialog (#233, ui/native_look.hpp, docs/design/native-look.md). Modern presentation only.
//
// A page is a list of rows with small headings (settings_rows.hpp, settings_pages.hpp). Scrolling, help texts, clicks
// and keys follow from the list; a short page is a lower dialog.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/key_texts.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/page_buttons.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/settings_rows.hpp"

namespace openmoo2::ui {

// A line of the list: a heading or a row.
struct SettingsLine {
    std::optional<Bilingual> heading{};
    std::size_t row = 0;
};
// The lines of a page: a heading before every row that has another one than the row above it.
[[nodiscard]] std::vector<SettingsLine> settings_lines(std::span<const SettingRow> rows);

// Where everything stands. The dialog is as high as its lines need, in whole pieces of its side pipes, around one
// middle.
class SettingsLayout {
public:
    static constexpr std::size_t kMostLines = 17;
    explicit SettingsLayout(std::size_t lines = kMostLines) noexcept;
    [[nodiscard]] const MetalPanel& panel() const noexcept { return panel_; }
    [[nodiscard]] std::size_t visible() const noexcept { return visible_; }  // lines shown at once
    [[nodiscard]] render::Rect line(std::size_t visible_line) const noexcept;
    [[nodiscard]] render::Rect volume(std::size_t visible_line) const noexcept;  // the segments of a volume row
    [[nodiscard]] render::Rect button(PageButton button) const noexcept { return page_button_rect(panel_, button); }
    [[nodiscard]] render::Rect only_button() const noexcept;  // of a page without defaults
    [[nodiscard]] render::Rect scroll() const noexcept;
    [[nodiscard]] std::int32_t rule_down() const noexcept;  // the line below the list, from the panel's top

private:
    MetalPanel panel_{};
    std::size_t visible_ = kMostLines;
};

// Called with the values after every change (final = false) and when the player accepts them (final = true).
using SettingsHandler = std::function<void(const ComfortSettings& values, bool final)>;

// What a dialog shows: its title and rows, in the order of the list.
struct SettingsList {
    Bilingual title{};
    std::vector<SettingRow> rows{};
    bool menu = false;  // it only leads to other dialogs: one button, and it gives way to what it opens
};

// The dialog of one page.
class SettingsScreen final : public Screen {
public:
    // Without `art` (no game data) the screen works but draws nothing.
    SettingsScreen(std::shared_ptr<const MetalArt> art, ComfortSettings initial, SettingsHandler handler,
                   SettingsList list);

    [[nodiscard]] std::string_view name() const noexcept override { return "settings"; }
    // The line Space changes.
    [[nodiscard]] std::optional<std::size_t> stepped_line() const override { return focus_; }
    // It stands in the place of the menu it was opened from, as the original's own settings page.
    [[nodiscard]] bool takes_menu_place() const noexcept override { return true; }
    [[nodiscard]] bool gives_place() const noexcept override { return list_.menu; }
    // A popup: the screen it was opened from stays visible around it.
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    // Classic: held buttons and bars are followed here.
    [[nodiscard]] PressUse press_use(render::Point /*at*/, MouseButton button) const override {
        return button == MouseButton::left ? PressUse::own : PressUse::waits;
    }
    void press_lost() override {
        scroller_.let_go();
        buttons_.let_go();
        volume_drag_.reset();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] bool drag_from(render::Point /*press*/) const override {
        return volume_drag_.has_value() || scroller_.dragging();
    }
    [[nodiscard]] MarkFields mark_fields() const override;  // the line its keys stand on
    void draw(Surface& surface) override;

    [[nodiscard]] const ComfortSettings& values() const noexcept { return values_; }
    // The row the explanation belongs to: under the pointer or chosen with the keys.
    [[nodiscard]] std::optional<std::size_t> focus() const noexcept { return focus_; }
    [[nodiscard]] const ListScroller& scroller() const noexcept { return scroller_; }
    [[nodiscard]] const SettingsLayout& layout() const noexcept { return layout_; }
    [[nodiscard]] const std::vector<SettingRow>& rows() const noexcept { return list_.rows; }
    [[nodiscard]] const Bilingual& title() const noexcept { return list_.title; }
    // The line shown at `visible_line`, or null below the end of the list.
    [[nodiscard]] const SettingsLine* line_at(std::size_t visible_line) const noexcept;
    // What an action row does (the app opens the import screen from here): gets setting_action() of it; without a
    // handler the row does nothing. The transition it returns is the screen's (a box, a screen to push).
    using ActionHandler = std::function<Transition(std::string_view action)>;
    [[nodiscard]] const std::shared_ptr<const MetalArt>& art() const noexcept { return art_; }
    // What the program says about a row right now, in place of its explanation (the look of an old monitor that is not
    // possible here, #307). Asked at every drawing.
    using Note = std::function<std::optional<Bilingual>(const SettingRow& row)>;
    void set_note(Note note) { note_ = std::move(note); }
    // What the program adds to the explanation of a row right now (a window of a battle without room, #891).
    void set_remark(Note remark) { remark_ = std::move(remark); }
    // Why a row cannot be changed now; empty = it can. Such a row is dimmed, the reason stands in place of its
    // explanation, and a click does nothing, except that an action row still asks its handler (to show, not to change).
    using Lock = std::function<std::optional<Bilingual>(const SettingRow& row)>;
    void set_lock(Lock lock);
    // Called before every event and drawing: rows that show something outside the settings (the window, #536) bring
    // their choices up to date. The number of rows and their order stay; a row can come and go by SettingRow::there.
    using Refresh = std::function<void(ComfortSettings& values, std::vector<SettingRow>& rows)>;
    void set_refresh(Refresh refresh) { refresh_ = std::move(refresh); }
    // The explanation shown for `row`: the program's note, else the row's own.
    [[nodiscard]] Bilingual explanation(std::size_t row) const;
    // The same as the player reads it: in the chosen language, with the player's own keys (#892) and the remark.
    [[nodiscard]] std::string explained(std::size_t row, KeyForm form = KeyForm::full) const;
    void set_action_handler(ActionHandler handler) { action_ = std::move(handler); }
    // Brings back everything as it was when the page opened, in the program and in its files (#902). Called when the
    // player cancels and something was changed; the handler hears nothing more. Without it (tests) the handler gets the
    // old values once more.
    void set_cancel(std::function<void()> undo) { undo_ = std::move(undo); }
    // The page is shown in another size from now on; one of its own lines can do that (#454, #536). `at`: where the
    // pointer is in the picture now. `own`: the place on the page it was on before; none = beside the page, or the
    // window itself has changed. The page moves so that the same line lies under the pointer again. Where it would
    // leave the window for that it stays inside, and a click does nothing until the pointer has moved.
    void resized(std::optional<render::Point> own, render::Point at);
    // Hears which rows "Default" has put back (their keys), also those that had their default already (#1060). `typed`:
    // settings whose default the player has written into the file by hand; with one of them there is something to
    // restore, too.
    using Released = std::function<void(const std::vector<std::string>& keys)>;
    void set_released(Released released, std::vector<std::string> typed = {});
    // A window that an action row opened changes a value while this screen waits under it (the keys #299, the rules).
    void change(const std::function<void(ComfortSettings& values)>& how) {
        how(values_);
        changed();
    }

private:
    Transition close();  // Accept
    Transition cancel();
    Transition press(PageButton button);
    void changed();
    // The values after "Defaults": the original's for everything on this page that is no work of the player's.
    [[nodiscard]] ComfortSettings defaults() const;
    [[nodiscard]] bool at_defaults() const;
    [[nodiscard]] std::optional<Bilingual> locked(const SettingRow& row) const {
        return lock_ ? lock_(row) : std::nullopt;
    }
    // The rows "Default" puts back: not the player's work nor what a lock holds.
    [[nodiscard]] std::vector<std::string> restored_rows() const;
    void restore_defaults();
    void tell_defaults();
    [[nodiscard]] std::optional<std::size_t> visible_line(render::Point at) const noexcept;
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;
    void set_volume(std::size_t row, std::int32_t pointer_x);
    // The wheel over the value of a row changes that one (#2982); false = it has scrolled the page.
    bool wheel_changes(const InputEvent& event);
    // The row whose value lies under `at` and can be changed now: a volume or a choice, never an action or a switch.
    [[nodiscard]] std::optional<std::size_t> value_at(render::Point at) const;
    void move_focus(int direction);
    void focus_in_sight();
    void refresh_rows();
    [[nodiscard]] bool shown(std::size_t row) const noexcept;  // it has a line now
    Transition key(const InputEvent& event);
    Transition act(std::size_t row);
    [[nodiscard]] Transition key_help() const;

    std::shared_ptr<const MetalArt> art_;
    ComfortSettings values_;
    ComfortSettings opened_;  // for Cancel
    bool touched_ = false;    // something was changed since
    std::function<void()> undo_{};
    Released released_{};
    std::vector<std::string> typed_{};
    SettingsHandler handler_;
    SettingsList list_;
    std::vector<SettingsLine> lines_;
    // The picture beside a value (SettingRow::picture) in the colours of the screen, made when it is another one.
    struct SmallPicture {
        render::PointerFilmPtr of{};
        formats::Vga6Palette palette{};
        std::int32_t side = 0;
        std::vector<std::int16_t> dots{};  // -1 = clear
    };
    void draw_small_picture(Surface& surface, const render::PointerFilmPtr& film, render::Point right_middle);
    SmallPicture small_{};
    SettingsLayout layout_;
    ListScroller scroller_;
    ButtonRow buttons_;
    std::optional<std::size_t> focus_{};
    std::optional<std::size_t> volume_drag_{};  // the volume row that follows the pointer
    // What the wheel does where the pointer lies: it goes on with that until the pointer moves, though another row may
    // have come there or the text of the value is shorter now.
    struct WheelRun {
        render::Point at{};
        std::optional<std::size_t> row{};  // none = it scrolls
    };
    std::optional<WheelRun> wheel_run_{};
    bool wheel_waits_ = false;                // the window gets another size: no second change before that is drawn
    std::vector<std::int32_t> value_left_{};  // of each visible line, as drawn last: where its value begins
    // After resized(): where the pointer has lain since then. The program tells that place once more, which is no move
    // of the player's: the row chosen with the keys stays.
    std::optional<render::Point> resting_{};
    bool rests_elsewhere_ = false;  // on another line than before
    ActionHandler action_{};
    Note note_{};
    Note remark_{};
    Lock lock_{};
    Refresh refresh_{};
};

}  // namespace openmoo2::ui
