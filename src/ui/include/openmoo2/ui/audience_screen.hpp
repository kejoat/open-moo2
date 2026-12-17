// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The audience scene of the diplomacy screen (issue #188, milestone M8), read-only, Classic presentation
// (docs/re/diplomacy-audience.md): the room of the other empire's race (DIPLOMAT.LBX 13 + 2 race, 38 frames played
// once), then its ambassador as a hologram (14 + 2 race, 32 frames in a loop), the header with the race name in the
// empire's colour, the menu at the left and the greeting at the bottom. Nothing is sent: the menu entries do nothing
// but "good bye", which leaves.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/audience_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kAudienceEntranceFrames = 38;
inline constexpr std::size_t kAudienceLoopFrames = 32;

struct AudienceArt {
    std::optional<formats::PalettePart>
        palette{};  // the scene's palette: the palette part of picture `race` of DIPLOMAT.LBX
    // The screen after each frame of the entrance and of the loop (the frames are drawn over each other).
    std::vector<render::Framebuffer8> entrance{};
    std::vector<render::Framebuffer8> loop{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::string header{};   // "<race> <title>" with the race name filled in
    std::string heading{};  // the menu's question
    std::array<std::string, sim::kAudienceEntries> entries{};
    std::string message{};  // the greeting (or the refusal) with the names filled in
};

// Loads the pictures, texts and names for the audience described by `view`.
[[nodiscard]] Expected<std::shared_ptr<const AudienceArt>, std::string> load_audience_art(
    Assets& assets, const sim::AudienceView& view);

// What changes while the scene is open (presentation state).
struct AudienceState {
    std::int32_t frame = 0;     // 0 .. 37: the entrance; then 38 + n: loop frame n (the loop repeats)
    std::int32_t selected = 0;  // the highlighted menu entry
};

// The text of a message with the placeholder codes 0x80 (viewer's leader), 0x81 (viewer's race), 0x82 (the other race)
// and 0x83 (the other leader) replaced; other codes are dropped.
[[nodiscard]] std::string fill_audience_text(std::string_view text, const sim::AudienceView& view,
                                             std::string_view viewer_race, std::string_view other_race);

void draw_audience(Surface& surface, const AudienceArt& art, const sim::AudienceView& view, const AudienceState& state);

class AudienceScreen final : public Screen {
public:
    static constexpr std::int32_t kTicksPerFrame = 6;  // hypothesis: ten pictures a second

    AudienceScreen(sim::AudienceView view, std::shared_ptr<const AudienceArt> art);

    [[nodiscard]] std::string_view name() const noexcept override { return "audience"; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void draw(Surface& surface) override;

    [[nodiscard]] const AudienceState& state() const noexcept { return state_; }

private:
    sim::AudienceView view_;
    std::shared_ptr<const AudienceArt> art_;
    AudienceState state_{};
    std::int32_t ticks_ = 0;
};

}  // namespace openmoo2::ui
