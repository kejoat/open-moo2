#pragma once
// The game window: SDL window + SDL_Renderer + one streaming RGBA texture for the indexed canvas. Presentation as
// computed by render::compute_presentation() (ADR 0004): Classic = whole-number factor, nearest neighbour, centred
// with black bars; Modern = canvas follows the window at a whole-number zoom.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/scaling.hpp"

namespace openmoo2::platform {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct WindowOptions {
    std::string title = "OpenMOO2";
    // Size in window coordinates. Empty = automatic: the largest multiple of 640x480 that fits into 90% of the
    // primary display's usable area (2x when the display is unknown).
    render::Size size{};
    bool resizable = true;
    bool fullscreen = false;  // borderless desktop fullscreen
    bool vsync = true;
    bool key_repeat = false;  // true: held keys produce repeated key_down events (menus, the asset viewer)
};
// NOLINTEND(readability-redundant-member-init)

enum class EventType : std::uint8_t { quit, key_down, resized };

struct Event {
    EventType type = EventType::quit;
    std::uint32_t key = 0;  // key_down: SDL keycode (keys:: constants)
};

namespace keys {
inline constexpr std::uint32_t escape = 0x1B;
inline constexpr std::uint32_t f11 = 0x40000044;
}  // namespace keys

class Window {
public:
    // Throws PlatformError. Needs a live Platform.
    explicit Window(const WindowOptions& options);
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    Window(Window&&) = delete;
    Window& operator=(Window&&) = delete;
    ~Window();

    // All events queued since the last call (quit, Escape/F11 key presses, resizes).
    [[nodiscard]] std::vector<Event> poll_events();

    // Size of the window's drawing area in pixels (high-DPI aware).
    [[nodiscard]] render::Size output_size() const;
    // Presentation of the current output size under these scaling rules.
    [[nodiscard]] render::Presentation layout(const render::ScalingSettings& settings) const;

    // Uploads the canvas through the palette and draws it at presentation.dest. The canvas must have the size
    // presentation.logical. Throws PlatformError.
    void present(const render::Framebuffer8& canvas, const formats::Palette& palette,
                 const render::Presentation& presentation);

    void toggle_fullscreen();
    [[nodiscard]] const std::string& renderer_name() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace openmoo2::platform
