// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Screen compositions for the exit check of milestone M2 (docs/design/remake-planning.md 8.3): a small text file lists
// the layers of one game screen (pictures with frame and position, strings, the mouse cursor); the viewer draws them
// into a 640x480 canvas exactly as the original's draw order does and compares the result with a DOSBox capture.
//
//   # comment
//   size 640 480                      optional, default 640 480
//   palette 5                         base palette: palette n of FONTS.LBX (entry n + 1); required
//   layer MAINMENU.LBX:1              picture entry (its palette part is applied to the screen palette)
//   layer MAINMENU.LBX:0:49           ... frame 49 (composed from the key frame, as the game shows it)
//   layer MAINMENU.LBX:5:1@415,172    ... frame 1 at x,y (default frame 0 at 0,0)
//   layer X.LBX:3:1@10,10 alone       ... frame drawn alone, without the earlier frames
//   text font=1 colours=208,215 @492,433 "Version 1.31"      FONTS.LBX font; colours = palette index per slot
//   text font=2 style=1 outline=0 colours=120,124 @50,391 "..."   style 0..5 with the outline colour
//   cursor 0 @320,240                 mouse cursor n of the base palette entry
//   ignore 50,391,300,32              rectangle that is not compared (text that is not reproduced)
//
// Layers are drawn in the order of the file; the palette is the base palette with the palette parts of the pictures
// on top, in file order. Translucent pixels (0xF0..0xFF in pictures with the translucent flag) are drawn as plain
// indices: not checked against the original yet.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/viewer/catalog.hpp"
#include "openmoo2/viewer/png.hpp"

namespace openmoo2::viewer {

struct LayerStep {
    std::string archive{};
    std::size_t entry = 0;
    std::size_t frame = 0;
    render::Point pos{};
    bool alone = false;
};
struct TextStep {
    std::size_t font = 0;
    unsigned style = 0;
    std::uint8_t outline = 0;
    std::vector<std::uint8_t> colours{};  // 1..8 entries; the last one fills the remaining slots
    render::Point pos{};
    std::string text{};
};
struct CursorStep {
    std::size_t index = 0;
    render::Point pos{};
};
struct Step {
    enum class Kind : std::uint8_t { layer, text, cursor } kind = Kind::layer;
    LayerStep layer{};
    TextStep text{};
    CursorStep cursor{};
    std::size_t line = 0;  // line of the spec file, for messages
};

struct Composition {
    render::Size size{640, 480};
    std::size_t base_palette = 0;
    bool has_base_palette = false;
    std::vector<Step> steps{};
    std::vector<render::Rect> ignore{};
};

// Parse errors name the line and the problem.
[[nodiscard]] Expected<Composition, std::string> parse_composition(std::string_view text);

struct Composed {
    render::Framebuffer8 canvas{};
    std::vector<std::uint8_t> covered{};  // 1 where some layer drew the pixel
    formats::Palette palette{};
};

[[nodiscard]] Expected<Composed, std::string> compose(const Composition& spec, Catalog& catalog);

// RGB bytes of the canvas through the palette (width * height * 3).
[[nodiscard]] std::vector<std::uint8_t> canvas_to_rgb(const render::Framebuffer8& canvas, const formats::Palette& pal);

struct CompareResult {
    std::size_t total = 0;                 // pixels of the capture
    std::size_t equal = 0;                 // covered, not ignored, same colour
    std::size_t differ = 0;                // covered, not ignored, different colour
    std::size_t ignored = 0;               // inside an ignore rectangle
    std::size_t uncovered = 0;             // no layer drew them (not compared)
    std::vector<std::uint8_t> diff_rgb{};  // visual diff: red = differs, dimmed capture elsewhere
    [[nodiscard]] bool exact() const noexcept { return differ == 0 && equal > 0; }
};

// Sizes must match. The capture is the raw DOSBox capture (640x480).
[[nodiscard]] Expected<CompareResult, std::string> compare_with_capture(const Composition& spec,
                                                                        const Composed& composed,
                                                                        const RgbImage& capture);

}  // namespace openmoo2::viewer
