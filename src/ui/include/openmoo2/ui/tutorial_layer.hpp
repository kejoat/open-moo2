// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The box and the frame of the tutorial (#306, docs/design/tutorial.md), drawn over the finished picture. The box is
// the metal dialog of the game menu, cut smaller; it never covers the framed place. Positions are pixels of the
// picture. Without a box set, nothing is drawn and no event is taken.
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

namespace openmoo2::ui {

inline constexpr std::int32_t kTutorialBoxWidth = 320;
inline constexpr std::size_t kTutorialLines = 6;
inline constexpr std::int32_t kTutorialLinePitch = 13;

struct TutorialBox {
    std::string title;
    std::string text;                  // UTF-8, at most kTutorialLines lines when wrapped
    std::vector<std::string> buttons;  // one or two
    std::optional<render::Rect> frame{};
    bool modal = false;  // a question: nothing below gets a click until it is answered
};

struct TutorialLayout {
    MetalPanel panel{};
    render::Rect box{};
    std::vector<render::Rect> buttons{};
};

// Where the box stands: the `turn`-th of the places that leave `frame` free.
[[nodiscard]] TutorialLayout tutorial_layout(const std::optional<render::Rect>& frame, render::Size screen,
                                             std::size_t buttons, std::size_t turn);

// A part of one of the original's screens, in that screen's coordinates on a canvas of `width` columns; nullopt for
// the places that depend on the game (a star, a fleet) and for `none`.
[[nodiscard]] std::optional<render::Rect> tutorial_place_rect(TutorialPlace place, std::int32_t width);

class TutorialLayer {
public:
    struct Answer {
        bool taken = false;                   // the screens must not get the event
        std::optional<std::size_t> button{};  // the button that was clicked
    };

    // The pictures of the box; without them nothing is drawn.
    void set_art(std::shared_ptr<const MetalArt> art) { art_ = std::move(art); }
    void show(TutorialBox box, render::Size screen);
    void hide() noexcept { box_.reset(); }
    [[nodiscard]] const std::optional<TutorialBox>& shown() const noexcept { return box_; }
    [[nodiscard]] TutorialLayout layout() const;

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
