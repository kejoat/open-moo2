// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The battle screen on a canvas larger than 640x480 (issues #164 and #507, docs/design/widescreen.md, tall-screens.md):
// which part of the battlefield it shows, and where the parts of the panel stand. The battle itself has a view of
// 32 x 18 cells (TacticalState::view_x, view_y) that the rules read: it stays as it is at every size. At 640x480
// everything is the original's.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/tactical_events.hpp"
#include "openmoo2/ui/battle_tiles.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::ui {

// The largest canvas the battle fills at the automatic size: with more rows than this the field would end above the
// panel. With more columns than the field has (1620) it stands in the middle, and the panel goes on to both edges
// (#1015). At a size of the picture chosen by the player (#454) it fills every canvas, with more rows in the same way.
inline constexpr std::int32_t kTacticalFieldWide = sim::kTacticalGridW * kTacticalCell;
inline constexpr render::Size kTacticalLargestCanvas{
    2560, kScreenSize.h + (sim::kTacticalGridH - kTacticalViewRows) * kTacticalCell};

// Whether a larger canvas than this one shows more of a battle: a part of the field is out of sight (#454).
[[nodiscard]] bool battle_shows_more(render::Size canvas) noexcept;

// The view of the battlefield. Where the canvas has more columns or rows than the original's, it decides which cells
// stand there; in the other direction it is the battle's own view.
class TacticalCamera {
public:
    // The size of the canvas; the middle of what is shown stays.
    void set_size(render::Size canvas);
    void set_width(std::int32_t columns) { set_size({columns, kScreenSize.h}); }
    [[nodiscard]] bool wide() const noexcept { return size_.w > kScreenSize.w; }
    [[nodiscard]] bool tall() const noexcept { return size_.h > kScreenSize.h; }
    [[nodiscard]] bool larger() const noexcept { return wide() || tall(); }
    // Whole cells in a row and in a column; a size that is no multiple of 20 shows a part of one more at the right or
    // above the panel. (The original's last row is a part, too.)
    [[nodiscard]] std::int32_t cells() const noexcept { return size_.w / kTacticalCell; }
    [[nodiscard]] std::int32_t rows() const noexcept {
        return kTacticalViewRows + (size_.h - kScreenSize.h) / kTacticalCell;
    }
    [[nodiscard]] std::int32_t map_height() const noexcept { return tactical_map_height(size_.h); }  // in pixels
    [[nodiscard]] std::int32_t max_left() const noexcept { return sim::kTacticalGridW - cells(); }
    [[nodiscard]] std::int32_t max_top() const noexcept { return sim::kTacticalGridH - rows(); }
    // The cell in the first column, in the first row and in the corner of the screen.
    [[nodiscard]] std::int32_t left(const sim::TacticalState& state) const noexcept { return first(0, state); }
    [[nodiscard]] std::int32_t top(const sim::TacticalState& state) const noexcept { return first(1, state); }
    [[nodiscard]] render::Point corner(const sim::TacticalState& state) const noexcept {
        return {left(state), top(state)};
    }
    // The set-up of `state` as this camera shows it.
    void place(TacticalSetup& setup, const sim::TacticalState& state) const;
    // The set-up of a moment that a camera placed for another canvas: the frames of an animation that runs while the
    // window changes its size (#1556). Nothing changes when it was placed for this one, or by none.
    static void fit(TacticalSetup& setup, const sim::TacticalState& state, render::Size canvas);
    // A set-up without a battle: what it shows stands in the middle.
    void place(TacticalSetup& setup) const;

    // Something happens in the battle: what the original shows of it must be seen. The camera moves only when it is
    // not.
    void follow(const sim::TacticalEvent& event, const sim::TacticalState& state);
    // The event with its `visible` as it is for the larger view.
    [[nodiscard]] sim::TacticalEvent shown(const sim::TacticalEvent& event, const sim::TacticalState& state);
    // Nothing moves any more: the ship whose turn it is must be seen when it is another one, or at another place.
    void settle(const sim::TacticalState& state);

    // Whether the ship whose turn it is stands clearly in the picture: all of it above the panel and not in the cells
    // at the very edge. Where the field ends there, the edge is as good as it gets.
    [[nodiscard]] bool clearly_shows_current(const sim::TacticalState& state) const;

    // The player scrolls by `by` cells. Returns how far the battle's own view has to go along to stay inside.
    render::Point scroll(render::Point by, const sim::TacticalState& state);
    // The battle has moved its view for the player: do not take that for a jump.
    void remember(const sim::TacticalState& state);
    // The player looks at a cell (a click on the radar).
    void look(render::Point cell, const sim::TacticalState& state);

    // What it shows, for a save (#439); at another size on the way back it begins anew. The first nine numbers are the
    // columns' part, the last six the rows' (all zero with 480 rows, as in older saves). All zero = 640x480.
    [[nodiscard]] sim::TacticalCameraMemory memory() const;
    void restore(const sim::TacticalCameraMemory& memory);

private:
    struct Span {  // cells
        int x = 0;
        int y = 0;
        int size = 1;
        [[nodiscard]] int at(std::size_t axis) const noexcept { return axis == 0 ? x : y; }
    };
    // Columns (0) or rows (1).
    struct Axis {
        std::optional<std::int32_t> at{};  // the first cell; only while this direction has more cells than the battle's
        // Offsets of the background layers: they move with this view then, not with the battle's.
        std::array<std::int32_t, kTacticalLayerCount> layers{};
    };
    using Moves = std::array<bool, 2>;  // which directions may move
    [[nodiscard]] bool own(std::size_t axis) const noexcept { return axis == 0 ? wide() : tall(); }
    [[nodiscard]] std::int32_t whole(std::size_t axis) const noexcept { return axis == 0 ? cells() : rows(); }
    [[nodiscard]] std::int32_t last(std::size_t axis) const noexcept { return axis == 0 ? max_left() : max_top(); }
    // The nearest first cell that keeps the view on the field; a view larger than the field has it in its middle.
    [[nodiscard]] std::int32_t kept(std::size_t axis, std::int32_t at) const noexcept;
    [[nodiscard]] std::int32_t first(std::size_t axis, const sim::TacticalState& state) const noexcept;
    [[nodiscard]] bool started() const noexcept;
    [[nodiscard]] static Span ship_at(const sim::TacticalState& state, int ship);
    [[nodiscard]] static Span target_of(const sim::TacticalEvent& event, const sim::TacticalState& state);
    [[nodiscard]] bool sees(const Span& span, const sim::TacticalState& state) const;
    [[nodiscard]] bool in_sight(const Span& span, std::size_t axis, std::int32_t at,
                                const sim::TacticalState& state) const;
    void start(const sim::TacticalState& state);
    [[nodiscard]] static Span aimed_at(const sim::TacticalState& state);
    void aim(const Span& span, const sim::TacticalState& state, Moves moves);
    void show(const Span& span, const sim::TacticalState& state);
    void jump(std::size_t axis, std::int32_t to);
    [[nodiscard]] static std::vector<render::Point> stack_places(const sim::TacticalState& state);

    render::Size size_ = kScreenSize;
    std::array<Axis, 2> axes_{};
    // What was settled last: the battle's view, the current ship and its cell.
    struct Settled {
        render::Point view{-1, -1};
        std::array<int, 3> ship{-1, -1, -1};
    };
    Settled settled_{};
    std::vector<render::Point> stacks_{};  // where the stacks were at the last event
};

// The panel is drawn as the original's 640 columns and cut into parts that move apart; the metal between them goes on.
// On a taller canvas all of it stands at the bottom.
struct TacticalPanelPlaces {
    // Between the tiles (#1015) only the buttons and the small map are left of the original's panel, with its two ends.
    struct Middle {
        std::int32_t buttons = 0;  // first column of the place of each
        std::int32_t map = 0;
    };
    std::int32_t width = kScreenSize.w;
    std::int32_t down = 0;  // rows the panel stands lower than in the original
    std::optional<Middle> tiles{};

    [[nodiscard]] static TacticalPanelPlaces for_width(std::int32_t canvas_width);
    [[nodiscard]] static TacticalPanelPlaces for_canvas(render::Size canvas);
    // With the tiles of `plan` where it has some.
    [[nodiscard]] static TacticalPanelPlaces for_tiles(render::Size canvas, const BattleTilePlan& plan);
    // The place on the panel under a pixel of the canvas; none where there is only metal.
    [[nodiscard]] std::optional<render::Point> on_panel(render::Point canvas) const;
    // The other way: the column of the canvas on which a column of the panel stands, and a whole point. With tiles only
    // for the buttons, the small map and the ends.
    [[nodiscard]] std::int32_t on_canvas(std::int32_t panel_x) const;
    [[nodiscard]] render::Point on_canvas(render::Point panel) const { return {on_canvas(panel.x), panel.y + down}; }
    // The panel's help areas where its parts stand; with tiles without those of the parts that are gone.
    [[nodiscard]] ScreenHelp on_canvas(ScreenHelp help) const;
    // Cuts the panel out of a 640 column picture / puts its parts together again; without `plates` what stands between
    // the parts is left as it is. The canvas is the one of 480 rows (draw_in_panel_rows).
    void spread(Surface& canvas, const Surface& panel, bool plates = true) const;
    void gather(Surface& panel, const Surface& canvas) const;

private:
    // Columns from .. to - 1 of the panel, moved by `way`.
    struct Part {
        std::int32_t from = 0;
        std::int32_t to = 0;
        std::int32_t way = 0;
    };
    [[nodiscard]] std::vector<Part> parts() const;
};

// Calls `draw` with the lowest 480 rows of a taller canvas: in them the panel has the original's rows.
void draw_in_panel_rows(Surface& surface, const std::function<void(Surface& rows)>& draw);

// Calls `draw` with a surface on which the panel has its original place, and shows the result where its parts stand.
// `plates`: the metal between them is drawn, too (the bare panel); else what is there stays.
void draw_on_tactical_panel(Surface& surface, const std::function<void(Surface& panel)>& draw, bool plates = false);
// The same with the panel in its tiles: the metal is drawn, the tiles themselves are left to draw_battle_tiles.
void draw_between_tiles(Surface& surface, const BattleTilePlan& plan, const std::function<void(Surface& panel)>& draw);

// The original's panel has a black line along its top and black corners outside of its round frame, painted into its
// picture. In the Remake the battlefield goes on there (#2616): so many rows of the canvas can be open.
inline constexpr std::int32_t kPanelEdgeRows = 5;
// `draw` paints the battle with its panel on a picture that is higher by those rows. The panel moves up over the
// battlefield again, which stays in sight where the panel's outer edge is black.
[[nodiscard]] PanelEdge draw_behind_panel_edge(Surface& surface, Surface& higher,
                                               const std::function<void(Surface& on)>& draw);
[[nodiscard]] bool in_panel_edge(const PanelEdge& edge, std::int32_t map_height, render::Point at) noexcept;

}  // namespace openmoo2::ui
