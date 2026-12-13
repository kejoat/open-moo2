#pragma once
#include <span>
#include <string_view>

#include "openmoo2/app/options.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/scaling.hpp"

namespace openmoo2::app {

// Scaling rules of a presentation mode (ADR 0004): Classic = fixed 640x480 at the largest whole factor; Modern =
// native: the canvas follows the window at a whole-number zoom, never below 640x480.
[[nodiscard]] render::ScalingSettings scaling_for(Presentation presentation) noexcept;

// Draws the skeleton's test scene into `canvas` (any size >= 640x480; the 640x480 picture is centred, the rest is
// filled with kPatternFiller). Exactly 640x480 canvases hold only the picture.
void draw_scene(render::Framebuffer8& canvas);

// Runs the program: parses nothing, expects valid options. Returns the process exit code (0 ok, 1 runtime error).
int run(const Options& options);

// Entry point used by main(): parse, handle --help/--version, set up logging and crash handling, run. Exit codes: 0
// ok, 1 runtime error, 2 invalid command line.
int main_entry(std::span<const std::string_view> args);

}  // namespace openmoo2::app
