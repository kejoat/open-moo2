// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/window.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>

#include "monitor_gpu.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/monitor_look.hpp"
#include "sdl_error.hpp"

namespace openmoo2::platform {
namespace {

// SDL objects, freed with their owners.
struct WindowDeleter {
    void operator()(SDL_Window* w) const noexcept { SDL_DestroyWindow(w); }
};
struct RendererDeleter {
    void operator()(SDL_Renderer* r) const noexcept { SDL_DestroyRenderer(r); }
};
struct TextureDeleter {
    void operator()(SDL_Texture* t) const noexcept { SDL_DestroyTexture(t); }
};

// Largest whole multiple of `base` that fits into 90% of the usable display area (at least 1x).
render::Size automatic_size(render::Size base) {
    const SDL_DisplayID display = SDL_GetPrimaryDisplay();
    SDL_Rect usable{};
    if (display == 0 || !SDL_GetDisplayUsableBounds(display, &usable) || usable.w <= 0 || usable.h <= 0) {
        return {base.w * 2, base.h * 2};
    }
    const int k = std::max(1, std::min(usable.w * 9 / 10 / base.w, usable.h * 9 / 10 / base.h));
    return {base.w * k, base.h * k};
}

}  // namespace

// The window's SDL objects and what was asked of it.
struct Window::Impl {
    std::unique_ptr<SDL_Window, WindowDeleter> window;
    std::unique_ptr<SDL_Renderer, RendererDeleter> renderer;
    std::unique_ptr<SDL_Texture, TextureDeleter> texture;
    render::Size texture_size{};
    // Sharp scaling (render::Presentation::sharp): the picture enlarged by a whole number, reduced smoothly from here.
    std::unique_ptr<SDL_Texture, TextureDeleter> enlarged;
    render::Size enlarged_size{};
    // The film (#520), and the window as one picture for the look of an old monitor over it.
    std::unique_ptr<SDL_Texture, TextureDeleter> film;
    render::Size film_size{};
    std::unique_ptr<SDL_Texture, TextureDeleter> film_window;
    render::Size film_window_size{};
    render::Rgba32Image rgba;
    std::string renderer_name;
    bool fullscreen = false;
    bool key_repeat = false;
    bool pointer_visible = true;
    bool vsync = true;
    // The look of an old monitor (#307). Declared after the renderer: its parts go first.
    detail::MonitorPasses passes;
    MonitorValues monitor{};
    MonitorState monitor_state = MonitorState::off;
    render::MonitorWatchdog watchdog{};
    bool cheap = false;
    std::chrono::steady_clock::time_point last_present{};
    std::function<void(const render::Rgba32Image&)> grab;

    [[nodiscard]] bool monitor_drawn() const noexcept {
        return monitor.enabled() && passes.ready() && monitor_state != MonitorState::failed &&
               monitor_state != MonitorState::too_slow;
    }
    // The time between two presents is the frame time the player sees.
    void watch_frame_time() {
        const auto now = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(now - last_present).count();
        last_present = now;
        if (!monitor_drawn()) {
            return;
        }
        switch (watchdog.feed(us)) {
            case render::MonitorWatchdog::Action::go_cheap:
                cheap = true;
                monitor_state = MonitorState::cheap;
                OPENMOO2_LOG_WARN(
                    "platform", "old monitor look: frames take {} us on average, now without colour stripes and curve",
                    watchdog.last_mean_us());
                watchdog.reset(true);
                break;
            case render::MonitorWatchdog::Action::switch_off:
                monitor_state = MonitorState::too_slow;
                OPENMOO2_LOG_WARN("platform", "old monitor look: frames take {} us on average, switched off",
                                  watchdog.last_mean_us());
                break;
            case render::MonitorWatchdog::Action::none:
                break;
        }
    }
};

// Creates the window and its renderer.
Window::Window(const WindowOptions& options) : impl_(std::make_unique<Impl>()) {
    OPENMOO2_LOG_SCOPE("Window::Window", "title={} size={}x{} fullscreen={}", options.title, options.size.w,
                       options.size.h, options.fullscreen);
    const render::Size size =
        (options.size.w > 0 && options.size.h > 0) ? options.size : automatic_size(options.base_size);
    SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (options.resizable) {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    if (options.fullscreen) {
        flags |= SDL_WINDOW_FULLSCREEN;
    }
    if (options.hidden) {
        flags |= SDL_WINDOW_HIDDEN;
    }
    impl_->window.reset(SDL_CreateWindow(options.title.c_str(), size.w, size.h, flags));
    if (!impl_->window) {
        detail::throw_sdl_error("SDL_CreateWindow", std::format("title={} size={}x{} flags={:#x}", options.title,
                                                                size.w, size.h, static_cast<std::uint64_t>(flags)));
    }
    impl_->fullscreen = options.fullscreen;
    impl_->key_repeat = options.key_repeat;
    impl_->vsync = options.vsync;
    create_renderer(options.monitor.enabled());
    set_monitor_look(options.monitor);
    const render::Size out = output_size();
    OPENMOO2_LOG_INFO("platform", "window {}x{} (output {}x{} pixels), renderer '{}'", size.w, size.h, out.w, out.h,
                      impl_->renderer_name);
}

// Makes the renderer (anew): the graphics card's for the monitor look, else SDL's default, else software.
void Window::create_renderer(bool graphics_card) {
    impl_->passes.destroy();
    impl_->enlarged.reset();
    impl_->enlarged_size = {};
    impl_->film.reset();
    impl_->film_size = {};
    impl_->film_window.reset();
    impl_->film_window_size = {};
    impl_->texture.reset();
    impl_->texture_size = {};
    impl_->renderer.reset();
    // SDL_HINT_RENDER_DRIVER (set by a headless Platform) picks the driver; otherwise SDL's default order.
    const char* hint = SDL_GetHint(SDL_HINT_RENDER_DRIVER);
    if (graphics_card && (hint == nullptr || *hint == '\0')) {
        impl_->renderer.reset(SDL_CreateRenderer(impl_->window.get(), "gpu"));
        if (!impl_->renderer) {
            detail::warn_sdl_error("SDL_CreateRenderer", "gpu, taking the default renderer");
        }
    }
    if (!impl_->renderer) {
        impl_->renderer.reset(SDL_CreateRenderer(impl_->window.get(), nullptr));
    }
    if (!impl_->renderer) {
        detail::warn_sdl_error("SDL_CreateRenderer", "default driver, trying the software renderer");
        impl_->renderer.reset(SDL_CreateRenderer(impl_->window.get(), SDL_SOFTWARE_RENDERER));
        if (!impl_->renderer) {
            detail::throw_sdl_error("SDL_CreateRenderer", "driver=software");
        }
    }
    impl_->renderer_name =
        SDL_GetRendererName(impl_->renderer.get()) != nullptr ? SDL_GetRendererName(impl_->renderer.get()) : "?";
    if (impl_->vsync && !SDL_SetRenderVSync(impl_->renderer.get(), 1)) {
        detail::warn_sdl_error("SDL_SetRenderVSync", "1");
        OPENMOO2_LOG_DEBUG("platform", "renderer '{}' made, vsync={}", impl_->renderer_name, impl_->vsync);
    }
}

// Takes new settings of the old monitor look (#307).
void Window::set_monitor_look(const MonitorValues& values) {
    if (values == impl_->monitor) {
        return;
    }
    impl_->monitor = values;
    impl_->cheap = false;
    impl_->watchdog.reset(false);
    impl_->last_present = std::chrono::steady_clock::now();
    if (!values.enabled()) {
        OPENMOO2_LOG_DEBUG("platform", "old monitor look off");
        impl_->monitor_state = MonitorState::off;
        return;  // the renderer stays: the plain picture is drawn without any pass
    }
    if (!impl_->passes.ready()) {
        if (impl_->renderer_name != "gpu") {
            create_renderer(true);
        }
        const std::string error = impl_->renderer_name == "gpu"
                                      ? impl_->passes.create(impl_->renderer.get())
                                      : std::format("the renderer '{}' has no shaders", impl_->renderer_name);
        if (!error.empty()) {
            impl_->monitor_state = MonitorState::unavailable;
            OPENMOO2_LOG_WARN("platform", "old monitor look not possible here, plain picture: {}", error);
            return;
        }
    }
    impl_->monitor_state = MonitorState::on;
    OPENMOO2_LOG_INFO(
        "platform", "old monitor look: scanlines {}, stripes {}, glow {}, corners {}, curve {} (renderer '{}')",
        values.scanlines, values.stripes, values.glow, values.corners, values.curve, impl_->renderer_name);
}

MonitorState Window::monitor_state() const noexcept {
    return impl_->monitor_state;
}

void Window::grab_next_frame(std::function<void(const render::Rgba32Image&)> sink) {
    impl_->grab = std::move(sink);
}

Window::~Window() = default;

const std::string& Window::renderer_name() const noexcept {
    return impl_->renderer_name;
}

// SDL's events as the program's own.
std::vector<Event> Window::poll_events() {
    std::vector<Event> events;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                events.push_back({.type = EventType::quit});
                break;
            case SDL_EVENT_KEY_DOWN:
                if (!e.key.repeat || impl_->key_repeat) {
                    std::uint8_t mods = 0;
                    mods |= (e.key.mod & SDL_KMOD_SHIFT) != 0 ? kModShift : 0;
                    mods |= (e.key.mod & SDL_KMOD_CTRL) != 0 ? kModCtrl : 0;
                    mods |= (e.key.mod & SDL_KMOD_ALT) != 0 ? kModAlt : 0;
                    events.push_back({.type = EventType::key_down, .key = e.key.key, .modifiers = mods});
                }
                break;
            case SDL_EVENT_MOUSE_MOTION:
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP: {
                // Window points -> render output pixels (high-DPI aware; no logical presentation is set).
                SDL_ConvertEventToRenderCoordinates(impl_->renderer.get(), &e);
                Event out;
                if (e.type == SDL_EVENT_MOUSE_MOTION) {
                    out.type = EventType::mouse_move;
                    out.pos = {static_cast<std::int32_t>(e.motion.x), static_cast<std::int32_t>(e.motion.y)};
                } else {
                    out.type = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? EventType::mouse_down : EventType::mouse_up;
                    out.pos = {static_cast<std::int32_t>(e.button.x), static_cast<std::int32_t>(e.button.y)};
                    out.button = e.button.button;
                }
                events.push_back(out);
                break;
            }
            case SDL_EVENT_MOUSE_WHEEL: {
                SDL_ConvertEventToRenderCoordinates(impl_->renderer.get(), &e);
                // A flipped wheel (natural scrolling) reports the opposite sign: undo it so "up" always means up.
                float rows = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
                const auto n = static_cast<std::int32_t>(std::lround(rows));
                Event out;
                out.type = EventType::mouse_wheel;
                out.pos = {static_cast<std::int32_t>(e.wheel.mouse_x), static_cast<std::int32_t>(e.wheel.mouse_y)};
                out.wheel = n != 0 ? n : (rows > 0 ? 1 : (rows < 0 ? -1 : 0));
                if (out.wheel != 0) {
                    events.push_back(out);
                }
                break;
            }
            case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                events.push_back({.type = EventType::mouse_leave});
                break;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                OPENMOO2_LOG_DEBUG("platform", "window resized, output {}x{} pixels", output_size().w, output_size().h);
                events.push_back({.type = EventType::resized});
                break;
            default:
                break;
        }
    }
    return events;
}

// The drawing area in pixels.
render::Size Window::output_size() const {
    int w = 0;
    int h = 0;
    if (!SDL_GetCurrentRenderOutputSize(impl_->renderer.get(), &w, &h)) {
        detail::warn_sdl_error("SDL_GetCurrentRenderOutputSize", "");
    }
    return {w, h};
}

// Where the picture goes in the window, with the curve the look bends it by.
render::Presentation Window::layout(const render::ScalingSettings& settings) const {
    render::Presentation p = render::compute_presentation(output_size(), settings);
    p.curve = impl_->monitor_drawn() && !impl_->cheap ? impl_->monitor.curve : 0;
    return p;
}

// Shows an indexed picture through its palette.
void Window::present(const render::Framebuffer8& canvas, const formats::Palette& palette,
                     const render::Presentation& presentation) {
    if (canvas.size() != presentation.logical) {
        OPENMOO2_LOG_ERROR("platform", "canvas {}x{} does not match the presentation's logical size {}x{}",
                           canvas.width(), canvas.height(), presentation.logical.w, presentation.logical.h);
        throw PlatformError("Window::present", "", "canvas size does not match the presentation");
    }
    render::to_rgba32(canvas, palette, impl_->rgba);
    present(impl_->rgba, presentation);
}

// Shows a finished picture: upload, enlarge if wanted, the monitor look, present.
void Window::present(const render::Rgba32Image& picture, const render::Presentation& presentation) {
    const render::Size size = picture.size;
    if (size != presentation.logical) {
        OPENMOO2_LOG_ERROR("platform", "picture {}x{} does not match the presentation's logical size {}x{}", size.w,
                           size.h, presentation.logical.w, presentation.logical.h);
        throw PlatformError("Window::present", "", "picture size does not match the presentation");
    }
    SDL_Renderer* renderer = impl_->renderer.get();
    if (!impl_->texture || impl_->texture_size != size) {
        impl_->texture.reset(
            SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, size.w, size.h));
        if (!impl_->texture) {
            detail::throw_sdl_error("SDL_CreateTexture", std::format("size={}x{}", size.w, size.h));
        }
        OPENMOO2_LOG_DEBUG("platform", "picture size {}x{}", size.w, size.h);
        impl_->texture_size = size;
    }
    if (!SDL_UpdateTexture(impl_->texture.get(), nullptr, picture.bytes.data(), static_cast<int>(picture.pitch()))) {
        detail::throw_sdl_error("SDL_UpdateTexture", std::format("size={}x{}", size.w, size.h));
    }
    if (!SDL_SetTextureScaleMode(impl_->texture.get(),
                                 presentation.smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST)) {
        detail::warn_sdl_error("SDL_SetTextureScaleMode", presentation.smooth ? "linear" : "nearest");
    }
    impl_->watch_frame_time();
    // A curved picture is sampled between pixels: from the enlarged picture, so its pixels stay crisp.
    const bool monitor = impl_->monitor_drawn() && !presentation.dest.empty();
    const bool enlarged_first = presentation.sharp || (monitor && presentation.curve > 0);
    SDL_Texture* source = enlarged_first && !presentation.dest.empty() ? enlarge(presentation) : nullptr;
    if (source == nullptr) {
        source = impl_->texture.get();
    }
    draw_picture(source, presentation);
    finish_frame();
}

// Clears the window and draws the picture, with the look of an old monitor when it is on.
void Window::draw_picture(SDL_Texture* source, const render::Presentation& presentation) {
    SDL_Renderer* renderer = impl_->renderer.get();
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    bool drawn = false;
    if (impl_->monitor_drawn() && !presentation.dest.empty()) {
        const MonitorValues shown =
            render::monitor_values_for(impl_->monitor, presentation.dest.w, presentation.logical.w, impl_->cheap);
        if (!impl_->cheap) {
            const bool all = shown.scanlines == impl_->monitor.scanlines && shown.stripes == impl_->monitor.stripes;
            impl_->monitor_state = all ? MonitorState::on : MonitorState::small;
        }
        drawn = impl_->passes.draw(source, presentation.dest, presentation.logical, shown, impl_->cheap);
        if (!drawn) {
            detail::warn_sdl_error("old monitor look", "drawing failed, switched off");
            impl_->monitor_state = MonitorState::failed;
            SDL_SetRenderTarget(renderer, nullptr);
            SDL_RenderClear(renderer);
        }
    }
    if (!drawn && !presentation.dest.empty()) {
        const SDL_FRect dest{static_cast<float>(presentation.dest.x), static_cast<float>(presentation.dest.y),
                             static_cast<float>(presentation.dest.w), static_cast<float>(presentation.dest.h)};
        if (!SDL_RenderTexture(renderer, source, nullptr, &dest)) {
            detail::throw_sdl_error("SDL_RenderTexture",
                                    std::format("dest={},{} {}x{}", presentation.dest.x, presentation.dest.y,
                                                presentation.dest.w, presentation.dest.h));
        }
    }
}

// The test picture, if one is asked for, and the frame goes to the screen.
void Window::finish_frame() {
    SDL_Renderer* renderer = impl_->renderer.get();
    if (impl_->grab) {
        const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> read{SDL_RenderReadPixels(renderer, nullptr),
                                                                               SDL_DestroySurface};
        const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> rgba{
            read ? SDL_ConvertSurface(read.get(), SDL_PIXELFORMAT_RGBA32) : nullptr, SDL_DestroySurface};
        if (rgba) {
            render::Rgba32Image image{.size = {rgba->w, rgba->h}, .bytes = {}};
            const auto* row = static_cast<const std::uint8_t*>(rgba->pixels);
            for (int y = 0; y < rgba->h; ++y, row += rgba->pitch) {
                image.bytes.insert(image.bytes.end(), row, row + (static_cast<std::size_t>(rgba->w) * 4));
            }
            impl_->grab(image);
        } else {
            detail::warn_sdl_error("SDL_RenderReadPixels", impl_->renderer_name);
        }
        impl_->grab = nullptr;
    }
    if (!SDL_RenderPresent(renderer)) {
        detail::throw_sdl_error("SDL_RenderPresent", "");
    }
}

// Shows a film with the window's own pixels.
void Window::present_film(const render::Rgba32Image* picture, render::Rect place, bool fresh) {
    SDL_Renderer* renderer = impl_->renderer.get();
    impl_->watch_frame_time();
    const render::Size out = output_size();
    if (picture == nullptr || place.empty() || out.w <= 0 || out.h <= 0) {
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        finish_frame();
        return;
    }
    const render::Size size = picture->size;
    if (!impl_->film || impl_->film_size != size) {
        impl_->film.reset(
            SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, size.w, size.h));
        if (!impl_->film) {
            detail::throw_sdl_error("SDL_CreateTexture", std::format("film {}x{}", size.w, size.h));
        }
        impl_->film_size = size;
        fresh = true;
        if (!SDL_SetTextureScaleMode(impl_->film.get(), SDL_SCALEMODE_LINEAR) ||
            !SDL_SetTextureBlendMode(impl_->film.get(), SDL_BLENDMODE_NONE)) {
            detail::warn_sdl_error("SDL_SetTextureScaleMode", "film, linear");
        }
    }
    if (fresh &&
        !SDL_UpdateTexture(impl_->film.get(), nullptr, picture->bytes.data(), static_cast<int>(picture->pitch()))) {
        detail::throw_sdl_error("SDL_UpdateTexture", std::format("film {}x{}", size.w, size.h));
    }
    // Without the old monitor the film goes straight to its place.
    SDL_Texture* whole = impl_->monitor_drawn() ? film_in_window(place, out) : nullptr;
    if (whole == nullptr) {
        const SDL_FRect dest{static_cast<float>(place.x), static_cast<float>(place.y), static_cast<float>(place.w),
                             static_cast<float>(place.h)};
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        if (!SDL_RenderTexture(renderer, impl_->film.get(), nullptr, &dest)) {
            detail::throw_sdl_error("SDL_RenderTexture",
                                    std::format("film at {},{} {}x{}", place.x, place.y, place.w, place.h));
        }
    } else {
        render::Presentation tube = layout({.mode = render::AspectMode::wide, .fill = true});
        tube.dest = {0, 0, out.w, out.h};
        draw_picture(whole, tube);
    }
    finish_frame();
}

// The film at its place in a picture of the window's size; null when the renderer cannot do it.
SDL_Texture* Window::film_in_window(render::Rect place, render::Size out) {
    SDL_Renderer* renderer = impl_->renderer.get();
    if (!impl_->film_window || impl_->film_window_size != out) {
        impl_->film_window.reset(
            SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, out.w, out.h));
        if (!impl_->film_window) {
            detail::warn_sdl_error("SDL_CreateTexture", std::format("film window {}x{}", out.w, out.h));
            return nullptr;
        }
        impl_->film_window_size = out;
        SDL_SetTextureScaleMode(impl_->film_window.get(), SDL_SCALEMODE_LINEAR);
    }
    const SDL_FRect dest{static_cast<float>(place.x), static_cast<float>(place.y), static_cast<float>(place.w),
                         static_cast<float>(place.h)};
    const bool ok = SDL_SetRenderTarget(renderer, impl_->film_window.get()) &&
                    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255) && SDL_RenderClear(renderer) &&
                    SDL_RenderTexture(renderer, impl_->film.get(), nullptr, &dest);
    if (!ok) {
        detail::warn_sdl_error("SDL_SetRenderTarget", std::format("film window {}x{}", out.w, out.h));
    }
    SDL_SetRenderTarget(renderer, nullptr);
    return ok ? impl_->film_window.get() : nullptr;
}

// The picture enlarged by a whole number, for sharp scaling and the curve.
SDL_Texture* Window::enlarge(const render::Presentation& p) {
    SDL_Renderer* renderer = impl_->renderer.get();
    const render::Size from = p.logical;
    const std::int32_t k = std::max(1, (p.dest.h + from.h - 1) / from.h);
    const render::Size size{from.w * k, from.h * k};
    if (!impl_->enlarged || impl_->enlarged_size != size) {
        impl_->enlarged.reset(
            SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, size.w, size.h));
        if (!impl_->enlarged) {
            detail::warn_sdl_error("SDL_CreateTexture",
                                   std::format("enlarged {}x{}, plain scaling instead", size.w, size.h));
            return nullptr;
        }
        OPENMOO2_LOG_DEBUG("platform", "enlarged picture {}x{}", size.w, size.h);
        impl_->enlarged_size = size;
        if (!SDL_SetTextureScaleMode(impl_->enlarged.get(), SDL_SCALEMODE_LINEAR)) {
            detail::warn_sdl_error("SDL_SetTextureScaleMode", "linear");
        }
    }
    const bool ok = SDL_SetRenderTarget(renderer, impl_->enlarged.get()) &&
                    SDL_RenderTexture(renderer, impl_->texture.get(), nullptr, nullptr);
    if (!ok) {
        detail::warn_sdl_error("SDL_SetRenderTarget", std::format("enlarged {}x{}", size.w, size.h));
    }
    SDL_SetRenderTarget(renderer, nullptr);
    return ok ? impl_->enlarged.get() : nullptr;
}

// The SDL_Window, for the dialogs.
void* Window::native_handle() const noexcept {
    return impl_->window.get();
}

// Shows or hides the system's mouse pointer.
void Window::set_system_pointer_visible(bool visible) {
    if (visible == impl_->pointer_visible) {
        return;
    }
    const bool ok = visible ? SDL_ShowCursor() : SDL_HideCursor();
    if (ok) {
        OPENMOO2_LOG_DEBUG("platform", "system pointer visible={}", visible);
        impl_->pointer_visible = visible;
    } else {
        detail::warn_sdl_error(visible ? "SDL_ShowCursor" : "SDL_HideCursor", "");
    }
}

// Switches between window and borderless fullscreen.
void Window::toggle_fullscreen() {
    impl_->fullscreen = !impl_->fullscreen;
    OPENMOO2_LOG_INFO("platform", "fullscreen {}", impl_->fullscreen ? "on" : "off");
    if (!SDL_SetWindowFullscreen(impl_->window.get(), impl_->fullscreen)) {
        detail::warn_sdl_error("SDL_SetWindowFullscreen", impl_->fullscreen ? "true" : "false");
        impl_->fullscreen = !impl_->fullscreen;
    }
}

}  // namespace openmoo2::platform
