// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A short look at a star of the Remake's galaxy map (#1010, docs/design/campaign.md "The guide"): the map comes closer
// until the star stands large in the middle, the star pulses gently, and the map goes back, so the eye follows the star
// to its place. The views are those of the seamless zoom (map_glide.hpp, map_growth.hpp). Presentation only.
#include <cstddef>
#include <cstdint>

#include "openmoo2/ui/map_camera.hpp"
#include "openmoo2/ui/map_glide.hpp"

namespace openmoo2::ui {

class MapVisit {
public:
    enum class Part : std::uint8_t { closer, blink, back, over };
    static constexpr int kMoveTicks = 48;   // of 60 a second, each way
    static constexpr int kBlinkTicks = 30;  // two a second: calm, and below what can harm anybody
    static constexpr int kBlinks = 3;

    // The look at `star`, which stands at the galaxy point `at`: from one view, and back to another (mostly the same).
    MapVisit(std::size_t star, FinePoint at, const FineView& from, const FineView& to) noexcept;

    void tick() noexcept;  // one tick of the screen clock

    [[nodiscard]] std::size_t star() const noexcept { return star_; }
    [[nodiscard]] Part part() const noexcept { return part_; }
    [[nodiscard]] FineView view() const noexcept;
    // How large the star is shown, 0.8 .. 1 of its size: it gets a little smaller and large again, softly (#2614).
    [[nodiscard]] double star_share() const noexcept;

private:
    std::size_t star_;
    FinePoint at_;
    FineView from_;
    FineView to_;
    Part part_ = Part::closer;
    int ticks_ = 0;
};

}  // namespace openmoo2::ui
