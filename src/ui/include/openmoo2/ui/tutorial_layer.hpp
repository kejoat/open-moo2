// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The box and the mark of the tutorial (#306, docs/design/tutorial.md), drawn over the finished picture. The box is
// the metal dialog of the game menu, cut smaller; it stands in a corner of the screen's inside, everywhere with the
// same distance to the frame (#528), never covers the marked place nor what the step needs free, and its buttons never
// lie on a button of the game. Positions are pixels of the picture. Without a box set, nothing is
// drawn and no event is taken.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/box_scale.hpp"
#include "openmoo2/ui/field_mark.hpp"
#include "openmoo2/ui/input.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tutorial_marks.hpp"

namespace openmoo2::ui {

inline constexpr std::int32_t kTutorialBoxWidth = 320;
// Where the wide box finds no place (beside the large fleet box at 640 columns).
inline constexpr std::int32_t kTutorialNarrowWidth = 300;
// Within one column of the race relations at 640 columns, with the same distance to the plates' edges (#557).
inline constexpr std::int32_t kTutorialColumnWidth = 282;
inline constexpr std::int32_t kTutorialButtonWidth = 140;  // less in the narrowest box
inline constexpr std::size_t kTutorialLines = 6;
inline constexpr std::int32_t kTutorialLinePitch = 13;
// Between the box and the inner edge of the screen's frame, sideways and up or down, on every screen.
inline constexpr std::int32_t kTutorialGap = 8;
inline constexpr std::int32_t kTutorialLitTicks = 24;

// What a screen needs free.
struct TutorialKeep {
    std::vector<render::Rect> box{};      // no part of the tutorial box over these
    std::vector<render::Rect> rather{};   // nor over these, as long as there is another place for it
    std::vector<render::Rect> buttons{};  // no button of the tutorial over these; the box's body may lie there
    render::Rect inside{};                // within the screen's frame, where the box stands; empty = the whole picture
    std::vector<render::Rect>
        columns{};  // the box stands in one of these, not across the frame between them; empty = any
};

// The part of a picture of this size within the frame of `screen`, as far as the box in its corners is concerned.
[[nodiscard]] render::Rect tutorial_inside(std::string_view screen, render::Size picture);
// What `screen` (ui::Screen::name) needs free in a picture of this size, whatever stands on it.
[[nodiscard]] TutorialKeep tutorial_keep_free(std::string_view screen, render::Size picture);

// The words on the box's buttons: of a step, and of the question of the first start.
[[nodiscard]] std::vector<std::string> tutorial_button_labels(bool german);
[[nodiscard]] std::vector<std::string> tutorial_offer_labels(bool german);

// One step's box: texts, buttons and the place it points at.
struct TutorialBox {
    std::string title;
    std::string text;                  // UTF-8; of a guide (close_fit) at most kTutorialLines lines when wrapped
    std::vector<std::string> buttons;  // one or two
    std::optional<TutorialMark> mark{};
    std::vector<TutorialMark> more_marks{};  // when the player may take one of several
    TutorialKeep keep{};
    std::string screen{};    // where it shows: on the same screen it keeps its corner (close_fit)
    bool close_fit = false;  // as high as the text needs, and wider where there is no room for it else (a guide)
    bool modal = false;      // a question: nothing below gets a click until it is answered
};

// Where a box and its buttons stand.
struct TutorialLayout {
    MetalPanel panel{};
    render::Rect box{};
    std::vector<render::Rect> buttons{};
    std::size_t corner = 0;  // which of the places the box likes; the next box there prefers it too
};
// A size a box may have: its width, and the lines of text it shows.
struct TutorialSize {
    std::int32_t width = kTutorialBoxWidth;
    std::size_t lines = kTutorialLines;
};

// Where the box stands: the `turn`-th of the places that leave `place` and `keep` free; nullopt when there is none.
[[nodiscard]] std::optional<TutorialLayout> tutorial_layout(const std::optional<render::Rect>& place,
                                                            const TutorialKeep& keep, render::Size screen,
                                                            std::size_t buttons, std::size_t turn,
                                                            std::span<const TutorialSize> sizes = {},
                                                            std::size_t corner = 0);

// Whether a text (UTF-8) fits into the largest box a guide may have; a longer one would be cut.
[[nodiscard]] bool tutorial_text_fits(const MetalArt& art, std::string_view text);
// A guide's text in as many pieces as it needs for the box, each of at most kTutorialLines lines, broken at blanks and
// line breaks; one piece for a text that fits (#2001). What is filled in for a name may be longer than the braces the
// author was measured with.
[[nodiscard]] std::vector<std::string> tutorial_text_pages(const MetalArt& art, std::string_view text);

// The tutorial's box above all screens.
class TutorialLayer {
public:
    // What an input meant for the box.
    struct Answer {
        bool taken = false;                   // the screens must not get the event
        std::optional<std::size_t> button{};  // the button that was clicked
    };

    // The pictures of the box; without them nothing is drawn.
    void set_art(std::shared_ptr<const MetalArt> art, std::shared_ptr<const TutorialMarkArt> marks = nullptr) {
        art_ = std::move(art);
        marks_ = std::move(marks);
    }
    // One step of the screen clock: the mark goes on and off.
    void tick() noexcept {
        ++ticks_;
        ++clock_;
        lit_ = lit_ > 0 ? lit_ - 1 : 0;
    }
    // Places are pixels of the picture `screen`; the box itself, and a mark in a box, have the dots of `boxes` (#454).
    void show(TutorialBox box, render::Size screen, const BoxScale& boxes = {});
    void hide() noexcept { box_.reset(); }
    // A click beside the only place that reacts: the mark lights up anew, and the box for a moment.
    void point_again() noexcept {
        ticks_ = 0;
        lit_ = kTutorialLitTicks;
    }
    [[nodiscard]] const std::optional<TutorialBox>& shown() const noexcept { return box_; }
    // In the boxes' own picture. Empty when nothing is shown or there is no room for the box: then only the mark is
    // drawn.
    [[nodiscard]] std::optional<TutorialLayout> layout() const;
    // Whether a point of the picture lies on the box.
    [[nodiscard]] bool covers(render::Point at) const;
    // True when there is no free place, so that the box covers a part of what it should keep free.
    [[nodiscard]] bool crowded() const { return box_ && !free_layout(); }

    // To be asked first, with every mouse event, also while no box is shown. True for the second half of a double click
    // that began on the box, or on something else where the box stands by now: it was not meant for what is there now
    // (SKIP STEP comes to the place of NEXT, #1406), so nobody gets it.
    bool second_click(const InputEvent& event);
    // Mouse events. A click on a button answers with it, a click on the box's body moves the box.
    Answer handle(const InputEvent& event);
    // The window has lost the focus: a button held on the box clicks nothing.
    void press_lost() noexcept {
        pressed_.reset();
        holds_ = swallowed_ = false;
    }
    // Keys, as on the screens (field_mark.hpp): the first one marks the first button, Left, Right and Tab go to the
    // other one, Enter and Space press it. The mouse takes the mark away.
    Answer key(const InputEvent& event);
    [[nodiscard]] std::optional<std::size_t> marked() const noexcept { return marked_; }
    // The frame stands on a button that can be seen; without it the keys go to the window below again.
    [[nodiscard]] bool frame_shown() const noexcept { return box_ && !box_->buttons.empty() && marked_; }
    void drop_frame() noexcept { marked_.reset(); }
    // An Enter that answers the box without a mark: whether it came too soon to be meant for this text.
    [[nodiscard]] bool too_soon() noexcept { return rest_.too_soon(clock_); }
    void draw(Surface& surface);
    // How many widths were measured to make headings fit, over all drawings: the work a test holds the box to (#2295).
    [[nodiscard]] std::size_t title_measures() const noexcept { return title_measures_; }

private:
    void draw_box(Surface& surface, const TutorialLayout& layout) const;
    void draw_marks(Surface& surface, bool on_boxes) const;
    [[nodiscard]] render::Rect in_boxes(const TutorialMark& mark) const;
    [[nodiscard]] std::optional<render::Rect> place_in_boxes() const;
    [[nodiscard]] TutorialKeep keep_in_boxes() const;
    [[nodiscard]] std::vector<render::Rect> light_in_boxes() const;

    std::shared_ptr<const MetalArt> art_{};
    std::shared_ptr<const TutorialMarkArt> marks_{};
    std::uint32_t ticks_ = 0;  // since the mark came to its place
    std::int64_t clock_ = 0;   // since the program started
    // The last press of the left button that counted: when, where, and whether it was on the box.
    struct Press {
        std::int64_t tick = 0;
        render::Point at{};
        bool on_box = false;
    };
    std::optional<Press> last_press_{};
    bool swallowed_ = false;  // a second press: its release goes the same way
    std::int32_t lit_ = 0;    // so long the words of the box are bright
    std::optional<TutorialBox> box_{};
    BoxScale boxes_{};
    std::size_t turn_ = 0;
    [[nodiscard]] std::optional<TutorialLayout> free_layout() const;
    std::size_t corner_ = 0;             // where the box stood last (close_fit): it does not jump about
    std::vector<TutorialSize> sizes_{};  // that the text fits into, measured at the first drawing
    // The heading as it is drawn, for the heading and width it was worked out for (#2001).
    mutable std::string title_of_{};
    mutable std::string title_shown_{};
    mutable std::int32_t title_room_ = -1;
    mutable std::size_t title_measures_ = 0;       // widths measured to work headings out, so far
    std::optional<std::size_t> pressed_{};         // the button held down
    bool holds_ = false;                           // the press was ours: so is the release
    MouseButton held_button_ = MouseButton::left;  // of that press
    std::optional<std::size_t> marked_{};          // the button marked by keys
    PressRest rest_{};                             // so long Enter is not yet meant for this text
    render::Point hand_{-1, -1};                   // where the mouse was last
};

}  // namespace openmoo2::ui
