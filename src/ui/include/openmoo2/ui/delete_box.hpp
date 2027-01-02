// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The question before a save or a playthrough goes (#2973, #2976), a small window in the look of the lists: what it is,
// with the small map of a playthrough, and what becomes of it. CANCEL is the first place; only a click on DELETE or
// Enter on it is a YES, and no letter is.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/load_screen.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// Names and dates are in the codes of the game's fonts, all others UTF-8.
struct DeleteQuestion {
    bool game = false;       // a playthrough, else a save
    std::string question{};  // "Delete the save in slot 9?"
    std::string name{};
    std::vector<std::string> lines{};
    std::vector<LoadGame::Star> stars{};  // the small map of a playthrough
    std::string note{};                   // what becomes of it
};

class DeleteBoxScreen final : public Screen {
public:
    // `yes` deletes: a push it returns takes the place of the box, else the box closes.
    DeleteBoxScreen(std::shared_ptr<const LoadArt> art, DeleteQuestion question, std::function<Transition()> yes,
                    Language language);
    [[nodiscard]] std::string_view name() const noexcept override { return "delete-box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override { buttons_.let_go(); }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_); }
    [[nodiscard]] bool left_by_right_click(render::Point /*at*/) const override { return true; }
    [[nodiscard]] MarkFields mark_fields() const override;
    // The second half of a double click that opened the box is no answer.
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override { return 1; }
    void draw(Surface& surface) override;

    [[nodiscard]] const DeleteQuestion& asked() const noexcept { return question_; }
    [[nodiscard]] const MetalPanel& panel() const noexcept { return panel_; }
    [[nodiscard]] render::Rect button(bool yes) const { return buttons_.rect(yes ? 1 : 0); }
    // The note in lines, in the codes of the fonts; none without pictures. So many have room in the window.
    [[nodiscard]] std::vector<std::string> note_lines() const;
    [[nodiscard]] std::size_t note_room() const noexcept;

private:
    Transition answer(bool yes);

    std::shared_ptr<const LoadArt> art_;
    DeleteQuestion question_;
    std::function<Transition()> yes_;
    LiveLanguage language_;
    MetalPanel panel_;
    ButtonRow buttons_;  // CANCEL, DELETE
};

}  // namespace openmoo2::ui
