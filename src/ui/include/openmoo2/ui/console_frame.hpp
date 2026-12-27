// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The frame of the campaign editor's large pages (decision S99, #1726, docs/design/campaign-editor-steps.md section
// 3.12): that of the game's main screen, put together at run time from the player's own picture for a canvas of any
// size. The title stands on the plate at the top, a panel as wide as asked for at the right, and one row of large keys
// at the bottom, whose words are ours and bright. Remake only.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

class Assets;

inline constexpr std::size_t kConsoleKeys = 6;  // three left and three right of the zoom device

// The places of the frame on a canvas of at least 640 x 480.
struct ConsoleFrame {
    render::Size canvas{640, 480};
    std::int32_t panel = 0;  // columns of the panel at the right; 0 = there is none

    static constexpr std::int32_t kRail = 22;     // rows of the rail at the top
    static constexpr std::int32_t kBar = 58;      // rows of the keys at the bottom
    static constexpr std::int32_t kPipe = 22;     // columns of the pipe at each side
    static constexpr std::int32_t kDivider = 14;  // columns of the pipe beside the panel

    [[nodiscard]] render::Rect work() const noexcept;  // the window left of the panel
    [[nodiscard]] render::Rect side() const noexcept;  // the panel
    // A large key as it takes a click, and the dark field with its word; a held key has sunk.
    [[nodiscard]] render::Rect key(std::size_t i) const noexcept;
    [[nodiscard]] render::Rect word(std::size_t i, bool held = false) const noexcept;
    [[nodiscard]] render::Rect zoom(std::size_t i) const noexcept;  // 0 larger, 1 finer
    [[nodiscard]] render::Rect go() const noexcept;                 // the button in the lower right corner
    // The dark ground of the title for a word of so many columns; the plate grows as far as the rail has room.
    [[nodiscard]] render::Rect plate(std::int32_t word) const noexcept;
    friend bool operator==(const ConsoleFrame&, const ConsoleFrame&) = default;
};

// The pictures, all from the player's data.
struct ConsoleFrameArt {
    formats::Vga6Palette colours{};                                 // of the main screen
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // that fit to them
    PixelImage frame{};                                             // 640 x 480, the title's word taken out
    std::array<PixelImage, kConsoleKeys> held{};                    // the same with one key held down
    std::array<PixelImage, 2> zoom_held{};                          // the two ends of the device, held down
    std::array<PixelImage, 2> go{};                                 // the button in the corner: free, held down
};
[[nodiscard]] Expected<std::shared_ptr<const ConsoleFrameArt>, std::string> load_console_frame_art(Assets& assets);

// The whole frame as one picture, with a hole where the window is; `title`: columns of its word; `held`: a key.
[[nodiscard]] PixelImage console_frame_picture(const ConsoleFrameArt& art, const ConsoleFrame& frame,
                                               std::int32_t title, std::optional<std::size_t> held);

// What a large key shows.
struct ConsoleKey {
    std::string_view label{};
    bool held = false;
    bool enabled = true;
    std::int32_t* drawn = nullptr;  // gets the columns of the word, for tests of its room
};
// The words over that picture. A key that can be pressed has at least 4.5 to 1 between its letters and their ground,
// one that cannot at least 3 to 1 (kConsoleGround and the two below are chosen for it, tests measure it).
void draw_console_key(NativePainter& painter, const ConsoleFrame& frame, std::size_t i, const ConsoleKey& key);
void draw_console_zoom(NativePainter& painter, const ConsoleFrameArt& art, const ConsoleFrame& frame,
                       const std::array<ConsoleKey, 2>& ends);
void draw_console_go(NativePainter& painter, const ConsoleFrameArt& art, const ConsoleFrame& frame,
                     const ConsoleKey& key);
// The width of a title's word, and the word itself on its plate.
[[nodiscard]] std::int32_t console_title_width(const NativePainter& painter, const ConsoleFrame& frame,
                                               std::string_view title);
void draw_console_title(NativePainter& painter, const ConsoleFrame& frame, std::string_view title);

inline constexpr formats::Vga6 kConsoleGround{7, 7, 9};      // under the words of the keys
inline constexpr formats::Vga6 kConsoleWord{58, 58, 62};     // of a key that can be pressed
inline constexpr formats::Vga6 kConsoleDimWord{34, 34, 38};  // of one that cannot
inline constexpr formats::Vga6 kConsoleHeldWord{63, 44, 10};

}  // namespace openmoo2::ui
