// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Remake's window SAVE of the GAME menu (#2975, docs/design/load-page.md "Saving"), the twin of its page LOAD: the
// slots in their order, ten in sight, with a scroll bar when there are more, SAVE, DELETE and CANCEL below them. A
// click on a slot makes a field of its name, as in the original's list, which Classic keeps (game_menu.hpp). The screen
// knows no files: a SaveHost of the app has the slots.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/load_screen.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/text_edit.hpp"

namespace openmoo2::ui {

// What the app does for the window. Slots are counted from 0 here.
class SaveHost {
public:
    SaveHost() = default;
    SaveHost(const SaveHost&) = delete;
    SaveHost& operator=(const SaveHost&) = delete;
    SaveHost(SaveHost&&) = delete;
    SaveHost& operator=(SaveHost&&) = delete;
    virtual ~SaveHost() = default;

    // Every slot that is offered, empty ones too; `bright` = the one used last, `can_go` = a file is there.
    [[nodiscard]] virtual std::vector<LoadLine> slots() = 0;
    // Whether they are others since the last call: another language, a box that deleted or saved.
    [[nodiscard]] virtual bool changed() = 0;
    // Writes the game under this name (in the codes of the fonts, empty = one of its own). What follows: the window
    // closes, or a box says what is wrong.
    [[nodiscard]] virtual Transition save(std::size_t slot, const std::string& name) = 0;
    // Whether a box over the window has written the game after all: then it closes.
    [[nodiscard]] virtual bool saved() = 0;
    // The question whether the save in this slot shall go; the YES deletes it.
    [[nodiscard]] virtual Transition delete_slot(std::size_t slot) = 0;
};

enum class SaveButton : std::uint8_t { save, cancel, remove };
[[nodiscard]] render::Rect save_button_rect(SaveButton button) noexcept;

class SaveScreen final : public Screen {
public:
    SaveScreen(std::shared_ptr<const LoadArt> art, std::unique_ptr<SaveHost> host, Language language);
    [[nodiscard]] std::string_view name() const noexcept override { return "save-list"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool takes_menu_place() const noexcept override { return true; }
    [[nodiscard]] bool takes_text() const noexcept override { return naming_.has_value(); }
    Transition handle(const InputEvent& event) override;
    void press_lost() override;
    void other_opens() override;
    Transition tick() override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    [[nodiscard]] bool drag_from(render::Point press) const override {
        return naming_ ? name_field().contains(press) : scroller_.track().contains(press);
    }
    [[nodiscard]] bool left_by_right_click(render::Point /*at*/) const override { return true; }
    [[nodiscard]] MarkFields mark_fields() const override;
    std::int32_t scroll_list(std::int32_t lines) override;
    bool show_entry(std::int64_t name) override;
    void draw(Surface& surface) override;

    [[nodiscard]] const std::vector<LoadLine>& slots() const noexcept { return slots_; }
    [[nodiscard]] std::size_t first_line() const noexcept { return scroller_.first(); }
    [[nodiscard]] bool scrolls() const noexcept { return scroller_.scrolls(); }
    // The slot SAVE and DELETE mean; none = nothing was saved yet and none clicked.
    [[nodiscard]] std::optional<std::size_t> chosen() const noexcept { return chosen_; }
    [[nodiscard]] std::optional<std::string> naming() const {
        return naming_ ? std::optional{naming_->text} : std::nullopt;
    }

private:
    struct Naming {
        std::string text{};
        TextEdit edit{true};
        bool touched = false;  // else a slot without a name gets the one the game makes
    };
    void refresh();
    void follow_mark();
    void start_naming(std::size_t slot);
    [[nodiscard]] bool nameless(std::size_t slot) const;
    Transition press(SaveButton button);
    Transition save_chosen();
    Transition key(const InputEvent& event);
    bool edit_name(const InputEvent& event);
    [[nodiscard]] TextWidth letters() const;
    [[nodiscard]] render::Rect name_field() const;
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;
    void draw_name(NativePainter& painter) const;
    [[nodiscard]] std::string note() const;

    std::shared_ptr<const LoadArt> art_;
    std::unique_ptr<SaveHost> host_;
    LiveLanguage language_;
    std::vector<LoadLine> slots_{};
    std::optional<std::size_t> chosen_{};
    std::optional<Naming> naming_{};             // of the chosen slot
    std::optional<std::int64_t> mark_before_{};  // the mark as follow_mark() saw it last
    ListScroller scroller_;
    ButtonRow buttons_;
};

}  // namespace openmoo2::ui
