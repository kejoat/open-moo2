// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The frame that grows from a star or a fleet icon to the box that opens over the galaxy map (the settings' switch for
// growing boxes, docs/re/game-menu.md "Growing boxes"): ten steps of a crackling frame, the frame at the box's place,
// then the box itself.
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

inline constexpr int kGrowingSteps = 10;

// The corner the frame grows from and its size; a negative size runs to the left or up from the corner.
struct GrowingFrame {
    render::Point at{};
    std::int32_t w = 0;
    std::int32_t h = 0;

    bool operator==(const GrowingFrame&) const = default;
};
// The frame of step 0..9, or of step 10: the frame around the box.
[[nodiscard]] GrowingFrame growing_frame(render::Point from, render::Rect box, int step) noexcept;

// Draws the frame of a step. `seed` is the state of the game's generator when the box opens: the original takes the
// crackle from it and puts it back afterwards, so the game itself does not change.
void draw_growing_frame(Surface& surface, render::Point from, render::Rect box, int step, std::uint32_t seed);

// The frame shift and the two points in that frame. A fleet grows from its icon, a star from the anchor itself.
struct MapBoxPlace {
    render::Point shift{};
    render::Point anchor{};
    render::Point from{};
};

// The side a box in the original's map window stands on: its corner is the window's in the direction of its star.
[[nodiscard]] constexpr MapBoxSide side_of_map_box(render::Point corner) noexcept {
    constexpr std::int32_t kMapCorner = 22;
    return {.right = corner.x > kMapCorner, .below = corner.y > kMapCorner};
}

// A star or fleet box on the Remake map asks for its place again after a resize, and keeps its side while there is room
// (#2835).
class MapBoxScreen : public Screen {
public:
    // Where the box belongs now: with a side, as if it stood there; without one, where it would open.
    using Locate = std::function<std::optional<MapBoxPlace>(std::optional<MapBoxSide> side)>;
    // The opening already used this map size. Only a later change should move the box.
    void follow_map(const Screen& map, Locate locate) {
        set_canvas(map.whole_picture(), map.box_scale(), false);
        locate_ = std::move(locate);
    }
    // Places the box anew, on this side when its star or fleet stays in sight there. False = it stands on another one.
    // Without follow_map (Classic) nothing moves.
    bool stand_on(MapBoxSide side);

private:
    friend class GrowingBoxScreen;
    void picture_changed() override;
    // Move the box inside its frame and return its new bounds; without a side to the one it opens on for this anchor.
    virtual render::Rect reanchor(render::Point anchor, std::optional<MapBoxSide> side) = 0;
    // The corner of the box inside its frame.
    [[nodiscard]] virtual render::Point corner() const noexcept = 0;
    Locate locate_{};
    struct Growth {
        render::Point shift, from;
        render::Rect box;
    };
    std::optional<Growth> growth_{};
};

// Plays the growing frame, then becomes the opened box.
class GrowingBoxScreen final : public Screen {
public:
    // `box` is the place of `opened` on the original's 640 x 480 screen; it takes this screen's place at the end.
    GrowingBoxScreen(render::Point from, render::Rect box, std::uint32_t seed, std::unique_ptr<Screen> opened)
        : from_(from), box_(box), seed_(seed), opened_(std::move(opened)) {}

    [[nodiscard]] std::string_view name() const noexcept override { return "growing-box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool disables_map() const noexcept override { return true; }  // no TURN picture while it grows
    Transition handle(const InputEvent& /*event*/) override { return Transition::stay(); }
    [[nodiscard]] bool only_works() const override { return true; }  // Classic keeps a key for the box (#2473)
    Transition tick() override;
    void draw(Surface& surface) override { draw_growing_frame(surface, from_, box_, step_, seed_); }
    // The box without the rest of the growth; this screen is of no use afterwards.
    [[nodiscard]] std::unique_ptr<Screen> take_box() noexcept { return std::move(opened_); }

private:
    void picture_changed() override;
    render::Point from_;
    render::Rect box_;
    std::uint32_t seed_;
    std::unique_ptr<Screen> opened_;
    int step_ = 0;
};

}  // namespace openmoo2::ui
