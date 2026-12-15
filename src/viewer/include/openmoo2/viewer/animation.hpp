// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Frame advance of animated pictures (docs/re/formats/lbx-images.md "Frame advance"). Hypothesis until seen on screen:
// the rules come from static analysis, not from watching the running game. The viewer offers both and shows the one in
// use.
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "openmoo2/formats/picture.hpp"

namespace openmoo2::viewer {

// memory: pictures held in memory (counter returns to the loop frame; flag 0x20: frames 0..loop frame repeat, later
//         frames play once and stay on the last frame)
// stream: animations streamed from the file (stop on the last frame; flag 0x20: return to the loop frame, or to 0 when
//         the loop frame is the last frame)
enum class LoopRule : std::uint8_t { memory, stream };
[[nodiscard]] std::string_view to_string(LoopRule rule) noexcept;

// Next frame index after `current` (0 <= current < frame_count). A single-frame picture stays at 0.
[[nodiscard]] std::size_t next_frame(const formats::Picture& picture, std::size_t current, LoopRule rule) noexcept;

// Milliseconds per frame while playing. The viewer's own choice (about 10 frames per second); the game's timing is not
// measured.
inline constexpr std::uint32_t kFrameMs = 100;

}  // namespace openmoo2::viewer
