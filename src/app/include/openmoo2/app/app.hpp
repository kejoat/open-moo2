#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/app/options.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/scaling.hpp"
#include "openmoo2/ui/input.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::content {
class DataFiles;
}
namespace openmoo2::ui {
class Assets;
}

namespace openmoo2::app {

// Scaling rules of a presentation mode (ADR 0004): Classic = fixed 640x480 at the largest whole factor; Modern =
// native: the canvas follows the window at a whole-number zoom, never below 640x480.
[[nodiscard]] render::ScalingSettings scaling_for(Presentation presentation) noexcept;

// Where the 640x480 screen sits in a canvas: the top-left corner of the centred picture (0,0 for a 640x480 canvas).
[[nodiscard]] render::Point screen_origin(render::Size canvas) noexcept;

// Puts the 640x480 screen picture into the canvas: Classic = the same picture; Modern (presentation level 1) = centred,
// the bars filled with `bar_index` (ADR 0004).
void place_screen(const render::Framebuffer8& screen, render::Framebuffer8& canvas, std::uint8_t bar_index);

// Draws the skeleton's test scene into `canvas` (the test picture, placed as by place_screen with kPatternFiller bars).
void draw_scene(render::Framebuffer8& canvas);

// Platform key (SDL keycode + kMod* bits) to a screen key; unnamed keys give Key::other.
[[nodiscard]] ui::InputEvent key_event(std::uint32_t keycode, std::uint8_t modifiers) noexcept;

// The game's data while a save is open: the data folder and the decoded pictures, kept for the whole session.
struct Session {
    std::unique_ptr<content::DataFiles> files;
    std::unique_ptr<ui::Assets> assets;
    Session();
    Session(Session&&) noexcept;
    Session& operator=(Session&&) noexcept;
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ~Session();
};

// Loads `options.load` with the data of `options.data_dir` and returns its galaxy map screen. Errors name the file and
// the problem (no data folder, a broken save, missing pictures).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_galaxy_map(const Options& options,
                                                                                 Session& session);

// Runs the program: parses nothing, expects valid options. Returns the process exit code (0 ok, 1 runtime error).
int run(const Options& options);

// Entry point used by main(): parse, handle --help/--version, set up logging and crash handling, run. Exit codes: 0
// ok, 1 runtime error, 2 invalid command line.
int main_entry(std::span<const std::string_view> args);

}  // namespace openmoo2::app
