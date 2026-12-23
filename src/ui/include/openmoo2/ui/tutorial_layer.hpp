// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The box and the frame of the tutorial (#306, docs/design/tutorial.md), drawn over the finished picture. The box is
// the metal dialog of the game menu, cut smaller; it never covers the framed place nor what the step needs free, and
// its buttons never lie on a button of the game. Positions are pixels of the picture. Without a box set, nothing is
// drawn and no event is taken.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/tutorial.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/input.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {

inline constexpr std::int32_t kTutorialBoxWidth = 320;
// Where the wide box finds no place (beside the large fleet box at 640 columns).
inline constexpr std::int32_t kTutorialNarrowWidth = 300;
inline constexpr std::int32_t kTutorialButtonWidth = 140;
inline constexpr std::size_t kTutorialLines = 6;
inline constexpr std::int32_t kTutorialLinePitch = 13;

// What a screen needs free.
struct TutorialKeep {
    std::vector<render::Rect> box{};      // no part of the tutorial box over these
    std::vector<render::Rect> buttons{};  // no button of the tutorial over these; the box's body may lie there
};

// What of a screen depends on the game.
struct TutorialLive {
    ColoniesListLayout list{};  // of the colonies list, and where it stands in the picture
    render::Point list_at{};
    std::optional<render::Rect> fleet_box{};  // where the open fleet box stands
    std::size_t rows = 0;                     // empires of the race screen, colonies of the colonies list
};

// What `screen` (ui::Screen::name) needs free in a picture of `width` columns.
[[nodiscard]] TutorialKeep tutorial_keep_free(std::string_view screen, const TutorialLive& live, std::int32_t width);

// The words on the box's buttons; `last`: only the one that closes it.
[[nodiscard]] std::vector<std::string> tutorial_button_labels(bool german, bool last);
[[nodiscard]] std::vector<std::string> tutorial_offer_labels(bool german);

// One step's box: texts, buttons and the place it points at.
struct TutorialBox {
    std::string title;
    std::string text;                  // UTF-8, at most kTutorialLines lines when wrapped
    std::vector<std::string> buttons;  // one or two
    std::optional<render::Rect> frame{};
    TutorialKeep keep{};
    bool modal = false;  // a question: nothing below gets a click until it is answered
};

// Where a box and its buttons stand.
struct TutorialLayout {
    MetalPanel panel{};
    render::Rect box{};
    std::vector<render::Rect> buttons{};
};

// Where the box stands: the `turn`-th of the places that leave `frame` and `keep` free; nullopt when there is none.
[[nodiscard]] std::optional<TutorialLayout> tutorial_layout(const std::optional<render::Rect>& frame,
                                                            const TutorialKeep& keep, render::Size screen,
                                                            std::size_t buttons, std::size_t turn);

// A part of one of the original's screens, in that screen's coordinates on a canvas of `width` columns; nullopt for
// the places that depend on the game (a star, a fleet) and for `none`.
[[nodiscard]] std::optional<render::Rect> tutorial_place_rect(TutorialPlace place, std::int32_t width);

// The tutorial's box above all screens.
class TutorialLayer {
public:
    // What an input meant for the box.
    struct Answer {
        bool taken = false;                   // the screens must not get the event
        std::optional<std::size_t> button{};  // the button that was clicked
    };

    // The pictures of the box; without them nothing is drawn.
    void set_art(std::shared_ptr<const MetalArt> art) { art_ = std::move(art); }
    void show(TutorialBox box, render::Size screen);
    void hide() noexcept { box_.reset(); }
    [[nodiscard]] const std::optional<TutorialBox>& shown() const noexcept { return box_; }
    // Empty when nothing is shown or there is no room for the box: then only the frame is drawn.
    [[nodiscard]] std::optional<TutorialLayout> layout() const;

    // Mouse events. A click on a button answers with it, a click on the box's body moves the box.
    Answer handle(const InputEvent& event);
    void draw(Surface& surface) const;

private:
    std::shared_ptr<const MetalArt> art_{};
    std::optional<TutorialBox> box_{};
    render::Size screen_{640, 480};
    std::size_t turn_ = 0;
    std::optional<std::size_t> pressed_{};  // the button held down
    bool holds_ = false;                    // the press was ours: so is the release
};

}  // namespace openmoo2::ui
