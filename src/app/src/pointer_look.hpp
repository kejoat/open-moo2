// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which picture of a pointer set the window shows (#2426, #2440, docs/design/mouse-pointers.md). The window moves it as
// the system's own pointer and plays its film by itself, so this only says when something else has to be shown. It
// never holds up or moves a click: the screens get theirs before this is asked, and the dot that clicks lies at the
// mouse position in every picture.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/pointer_film.hpp"
#include "openmoo2/ui/pointer_set.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::app {

struct Session;

// The race number of the picture of the player's people; none before a game has started. Of several people at one
// computer that of the one the open window is for (human_at_computer).
[[nodiscard]] std::optional<std::size_t> played_race(const Session& session);

class PointerLook {
public:
    using Ms = std::chrono::milliseconds;

    // What there is to show in this round.
    struct Wanted {
        ui::PointerSetPtr looks{};     // not null
        int number = 0;                // the original's number for the place of the mouse
        bool battle = false;           // it is one of a battle
        std::int32_t hot = 0;          // the dot of the original's picture that clicks (ui::Screen::pointer_hot)
        bool moves = true;             // pointers_move() of ComfortSettings::pointer_moves
        std::int32_t rows = 1;         // of the game's picture, in dots of the original's pointer,
        std::int32_t rows_shown = 1;   // and the pixels of the window they take
        int percent = 100;             // ComfortSettings::pointer_size
        const ui::Surface* surface{};  // with the original's pictures, for the kinds the set does not have
    };
    // For the window: `once` (may be empty) and then `then` over and over, begun `since` ago. Without `then` there is
    // no pointer.
    struct Part {
        render::PointerFilmPtr film{};
        std::int32_t side = 0;  // pixels of the window
        friend bool operator==(const Part&, const Part&) = default;
    };
    struct News {
        Part once{};
        Part then{};
        Ms since{0};
    };

    // A mouse button goes down on the pointer that is shown now.
    void press(ui::MouseButton button) noexcept;
    // Every round; `now` from any fixed moment on. None = the window goes on with what it has.
    [[nodiscard]] std::optional<News> follow(const Wanted& wanted, Ms now);
    // Another pointer is shown, the next follow() begins anew. True when a set was shown until now.
    bool leave() noexcept;

    // How many dots of the game's picture lie below the dot that clicks, where `rows` of them take `rows_shown` pixels.
    [[nodiscard]] std::int32_t rows_below(std::int32_t rows, std::int32_t rows_shown) const noexcept;
    // What is seen at `now`, for a picture of which a pixel is `shown` / `of` pixels of the window, and the pixel of it
    // that clicks. Without a size: no pointer.
    struct Seen {
        render::Rgba32Image picture{};
        render::Point hot{};
    };
    [[nodiscard]] Seen seen(std::int32_t shown, std::int32_t of, Ms now) const;
    // For the pictures of test runs: the same laid over a picture, `at` = the pixel of the mouse.
    void lay_over(render::Rgba32Image& picture, render::Point at, std::int32_t shown, std::int32_t of, Ms now) const;

private:
    [[nodiscard]] render::PointerFilmPtr still(const render::PointerFilmPtr& film);
    [[nodiscard]] render::PointerFilmPtr original(const Wanted& wanted);

    bool shown_ = false;
    Part once_{};
    Part then_{};
    Ms since_{0};                         // when `once_`, or without it `then_`, began
    std::optional<std::size_t> shape_{};  // shown now
    std::optional<std::size_t> pressed_{};
    std::optional<std::size_t> clicked_{};  // the shape of `once_`
    // The last film without its movement, and the last picture of the original's, by what they were made of.
    render::PointerFilmPtr still_of_{};
    render::PointerFilmPtr still_{};
    struct Made {
        std::shared_ptr<const formats::PaletteEntry> images{};
        formats::Palette palette{};
        int number = 0;
        std::int32_t hot = 0;
        bool clock = false;  // of a battle: all four pictures of it
        friend bool operator==(const Made&, const Made&) = default;
    };
    Made made_of_{};
    render::PointerFilmPtr made_{};
};

}  // namespace openmoo2::app
