#include "openmoo2/platform/window.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <string>

#include "openmoo2/core/log.hpp"
#include "sdl_error.hpp"

namespace openmoo2::platform {
namespace {

struct WindowDeleter {
    void operator()(SDL_Window* w) const noexcept { SDL_DestroyWindow(w); }
};
struct RendererDeleter {
    void operator()(SDL_Renderer* r) const noexcept { SDL_DestroyRenderer(r); }
};
struct TextureDeleter {
    void operator()(SDL_Texture* t) const noexcept { SDL_DestroyTexture(t); }
};

// Largest whole multiple of the Classic size that fits into 90% of the usable display area (at least 1x).
render::Size automatic_size() {
    const SDL_DisplayID display = SDL_GetPrimaryDisplay();
    SDL_Rect usable{};
    if (display == 0 || !SDL_GetDisplayUsableBounds(display, &usable) || usable.w <= 0 || usable.h <= 0) {
        return {render::kClassicSize.w * 2, render::kClassicSize.h * 2};
    }
    const int k =
        std::max(1, std::min(usable.w * 9 / 10 / render::kClassicSize.w, usable.h * 9 / 10 / render::kClassicSize.h));
    return {render::kClassicSize.w * k, render::kClassicSize.h * k};
}

}  // namespace

struct Window::Impl {
    std::unique_ptr<SDL_Window, WindowDeleter> window;
    std::unique_ptr<SDL_Renderer, RendererDeleter> renderer;
    std::unique_ptr<SDL_Texture, TextureDeleter> texture;
    render::Size texture_size{};
    render::Rgba32Image rgba;
    std::string renderer_name;
    bool fullscreen = false;
    bool key_repeat = false;
};

Window::Window(const WindowOptions& options) : impl_(std::make_unique<Impl>()) {
    OPENMOO2_LOG_SCOPE("Window::Window", "title={} size={}x{} fullscreen={}", options.title, options.size.w,
                       options.size.h, options.fullscreen);
    const render::Size size = (options.size.w > 0 && options.size.h > 0) ? options.size : automatic_size();
    SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (options.resizable) {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    if (options.fullscreen) {
        flags |= SDL_WINDOW_FULLSCREEN;
    }
    impl_->window.reset(SDL_CreateWindow(options.title.c_str(), size.w, size.h, flags));
    if (!impl_->window) {
        detail::throw_sdl_error("SDL_CreateWindow", std::format("title={} size={}x{} flags={:#x}", options.title,
                                                                size.w, size.h, static_cast<std::uint64_t>(flags)));
    }
    impl_->fullscreen = options.fullscreen;
    impl_->key_repeat = options.key_repeat;
    // SDL_HINT_RENDER_DRIVER (set by a headless Platform) picks the driver; otherwise SDL's default order.
    impl_->renderer.reset(SDL_CreateRenderer(impl_->window.get(), nullptr));
    if (!impl_->renderer) {
        detail::warn_sdl_error("SDL_CreateRenderer", "default driver, trying the software renderer");
        impl_->renderer.reset(SDL_CreateRenderer(impl_->window.get(), SDL_SOFTWARE_RENDERER));
        if (!impl_->renderer) {
            detail::throw_sdl_error("SDL_CreateRenderer", "driver=software");
        }
    }
    impl_->renderer_name =
        SDL_GetRendererName(impl_->renderer.get()) != nullptr ? SDL_GetRendererName(impl_->renderer.get()) : "?";
    if (options.vsync && !SDL_SetRenderVSync(impl_->renderer.get(), 1)) {
        detail::warn_sdl_error("SDL_SetRenderVSync", "1");
    }
    const render::Size out = output_size();
    OPENMOO2_LOG_INFO("platform", "window {}x{} (output {}x{} pixels), renderer '{}'", size.w, size.h, out.w, out.h,
                      impl_->renderer_name);
}

Window::~Window() = default;

const std::string& Window::renderer_name() const noexcept {
    return impl_->renderer_name;
}

std::vector<Event> Window::poll_events() {
    std::vector<Event> events;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                events.push_back({EventType::quit, 0});
                break;
            case SDL_EVENT_KEY_DOWN:
                if (!e.key.repeat || impl_->key_repeat) {
                    events.push_back({EventType::key_down, e.key.key});
                }
                break;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                events.push_back({EventType::resized, 0});
                break;
            default:
                break;
        }
    }
    return events;
}

render::Size Window::output_size() const {
    int w = 0;
    int h = 0;
    if (!SDL_GetCurrentRenderOutputSize(impl_->renderer.get(), &w, &h)) {
        detail::warn_sdl_error("SDL_GetCurrentRenderOutputSize", "");
    }
    return {w, h};
}

render::Presentation Window::layout(const render::ScalingSettings& settings) const {
    return render::compute_presentation(output_size(), settings);
}

void Window::present(const render::Framebuffer8& canvas, const formats::Palette& palette,
                     const render::Presentation& presentation) {
    if (canvas.size() != presentation.logical) {
        OPENMOO2_LOG_ERROR("platform", "canvas {}x{} does not match the presentation's logical size {}x{}",
                           canvas.width(), canvas.height(), presentation.logical.w, presentation.logical.h);
        throw PlatformError("Window::present", "", "canvas size does not match the presentation");
    }
    SDL_Renderer* renderer = impl_->renderer.get();
    if (!impl_->texture || impl_->texture_size != canvas.size()) {
        impl_->texture.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                               canvas.width(), canvas.height()));
        if (!impl_->texture) {
            detail::throw_sdl_error("SDL_CreateTexture", std::format("size={}x{}", canvas.width(), canvas.height()));
        }
        impl_->texture_size = canvas.size();
    }
    render::to_rgba32(canvas, palette, impl_->rgba);
    if (!SDL_UpdateTexture(impl_->texture.get(), nullptr, impl_->rgba.bytes.data(),
                           static_cast<int>(impl_->rgba.pitch()))) {
        detail::throw_sdl_error("SDL_UpdateTexture", std::format("size={}x{}", canvas.width(), canvas.height()));
    }
    if (!SDL_SetTextureScaleMode(impl_->texture.get(),
                                 presentation.smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST)) {
        detail::warn_sdl_error("SDL_SetTextureScaleMode", presentation.smooth ? "linear" : "nearest");
    }
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    if (!presentation.dest.empty()) {
        const SDL_FRect dest{static_cast<float>(presentation.dest.x), static_cast<float>(presentation.dest.y),
                             static_cast<float>(presentation.dest.w), static_cast<float>(presentation.dest.h)};
        if (!SDL_RenderTexture(renderer, impl_->texture.get(), nullptr, &dest)) {
            detail::throw_sdl_error("SDL_RenderTexture",
                                    std::format("dest={},{} {}x{}", presentation.dest.x, presentation.dest.y,
                                                presentation.dest.w, presentation.dest.h));
        }
    }
    if (!SDL_RenderPresent(renderer)) {
        detail::throw_sdl_error("SDL_RenderPresent", "");
    }
}

void Window::toggle_fullscreen() {
    impl_->fullscreen = !impl_->fullscreen;
    if (!SDL_SetWindowFullscreen(impl_->window.get(), impl_->fullscreen)) {
        detail::warn_sdl_error("SDL_SetWindowFullscreen", impl_->fullscreen ? "true" : "false");
        impl_->fullscreen = !impl_->fullscreen;
    }
}

}  // namespace openmoo2::platform
