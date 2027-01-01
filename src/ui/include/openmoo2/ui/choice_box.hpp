// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A choice in the story of a campaign (#1778, Remake only): the original's box with a title, a text, and under it two
// to six options to take. One that is closed is dim, has no number and says why. What does not fit into one box goes on
// a further page of it. Mouse alone: click an option, "Next" and "Back", CLOSE to leave; keyboard alone:
// arrows and Enter, or the number, Escape to leave.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/titled_box.hpp"

namespace openmoo2::ui {

// All texts in the codes of the game's fonts.
struct ChoiceOption {
    std::string text{};
    std::string reason{};  // why it is closed; may be empty
    bool open = true;
};

// One line of the box as it is printed.
struct ChoiceLine {
    std::string text{};
    int option = -1;      // -1 = the text above the options
    bool reason = false;  // says why the option is closed
    bool first = false;   // the first line of the option: it has the number
    bool note = false;    // the program's own word about the options (ChoiceBoxScreen::Words::note)
};
using ChoicePage = std::vector<ChoiceLine>;

// The pages of the box: as few as possible; an option is parted only when it is longer than a page. At least one. With
// several of them each has two lines less, which hold "Back" and "Next".
[[nodiscard]] std::vector<ChoicePage> choice_pages(const render::FontSet& fonts, std::string_view text,
                                                   const std::vector<ChoiceOption>& options,
                                                   std::size_t lines = kTitledBoxLines);

// The colours of the box's letters, brighter or darker (percent), as near as the screen has them: bright is the line
// under the pointer, dim what cannot be taken.
using LetterRamp = std::array<std::uint8_t, formats::kFontColourSlots>;
inline constexpr int kBrightLetters = 150, kDimLetters = 68;
[[nodiscard]] LetterRamp shaded(const Surface& surface, const LetterRamp& ramp, int percent);

// The letters of a note: as bright as white paper in the shade, without a colour, so that nobody takes them for the
// green ones of the text, whatever colours he can tell apart.
[[nodiscard]] LetterRamp note_letters(const Surface& surface, const LetterRamp& ramp);

class ChoiceBoxScreen final : public Screen {
public:
    // `back` and `next` are the words of the two fields that turn the pages. `note` is about the options: it stands
    // below them when everything fits on one page, else before the text, so that the first page has it. `air`: so many
    // rows more between the title and what follows. The note has letters of its own: the text may be a stranger's.
    struct Words {
        std::string title{}, text{}, back{}, next{};
        std::string note{};
        std::int32_t air = 0;
    };
    // What happens then; a `push` of `choose` takes the place of this box, a `restart` happens as it is.
    struct Hooks {
        std::function<Transition(std::size_t option)> choose{};
        // Escape or CLOSE; its box lies over this one. Empty: there is no way but an answer, and no CLOSE is shown.
        std::function<Transition()> leave{};
        // Leaving is an answer, too: it rests like one after a page has come, and both rest longer (kLongRestTicks).
        bool leave_answers = false;
    };
    static constexpr std::int32_t kLongRestTicks = 30;  // half a second: who taps through the boxes before it is caught
    ChoiceBoxScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts, Words words,
                    std::vector<ChoiceOption> options, Hooks hooks, BoxPlace place = BoxPlace::map);

    [[nodiscard]] std::string_view name() const noexcept override { return "choice-box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool renews_map() const noexcept override { return true; }
    // The rest after a page has come is meant for the hand, not for the picture.
    [[nodiscard]] bool scales_with_animation_speed() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void pointer_left() override { pointer_.reset(); }
    void first_look(render::Point pointer) override { pointer_ = pointer; }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] MarkFields mark_fields() const override;
    [[nodiscard]] std::int64_t shown_page() const override { return static_cast<std::int64_t>(page_); }
    // An answer counts for good, so a double click that began before the page was there gives none. A page of text only
    // asks nothing: quick clicks read on.
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        return only_text() ? std::nullopt : std::optional{static_cast<std::int64_t>(page_)};
    }
    void draw(Surface& surface) override;

    [[nodiscard]] const Words& words() const noexcept { return words_; }
    [[nodiscard]] const std::vector<ChoicePage>& pages() const noexcept { return pages_; }
    [[nodiscard]] std::size_t page() const noexcept { return page_; }
    [[nodiscard]] const std::vector<ChoiceOption>& options() const noexcept { return options_; }
    // The lines of an option on the page that is shown; none when it is on another one.
    [[nodiscard]] std::optional<render::Rect> option_rect(std::size_t option) const;
    [[nodiscard]] std::optional<render::Rect> back_rect() const;
    [[nodiscard]] std::optional<render::Rect> next_rect() const;
    [[nodiscard]] std::optional<render::Rect> close_rect() const;  // none without the picture of the button

private:
    [[nodiscard]] NoticeLayout layout() const;
    [[nodiscard]] render::Rect turn_rect(bool forward) const;
    [[nodiscard]] bool only_text() const;  // no option on this page: a click anywhere goes on
    [[nodiscard]] bool open_here(std::size_t option) const;
    void turn(bool forward);
    [[nodiscard]] std::int32_t rest_ticks() const noexcept;
    Transition leave();
    Transition choose(std::size_t option);
    Transition click(render::Point at, bool again);  // `again`: the second or a later click of a series

    std::shared_ptr<const NoticeBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
    Words words_;
    std::vector<ChoiceOption> options_;
    Hooks hooks_;
    BoxPlace place_;
    std::vector<ChoicePage> pages_{};
    std::int32_t pitch_ = 15;
    std::size_t page_ = 0;
    std::int32_t rest_ = 0;  // ticks in which nothing is taken: the page has just come under the pointer
    std::optional<render::Point> pointer_{};
};

}  // namespace openmoo2::ui
