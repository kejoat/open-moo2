// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/window.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <format>
#include <limits>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "monitor_gpu.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/platform/changed_parts.hpp"
#include "openmoo2/platform/even_pace.hpp"
#include "openmoo2/platform/frame_pace.hpp"
#include "openmoo2/platform/session_end.hpp"
#include "openmoo2/platform/side_loop.hpp"
#include "openmoo2/render/monitor_look.hpp"
#include "sdl_error.hpp"
#include "sound_share.hpp"
#include "system_pointer.hpp"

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
struct CursorDeleter {
    void operator()(SDL_Cursor* c) const noexcept { SDL_DestroyCursor(c); }
};

// A resolution in pixels (some systems count modes in larger points).
render::Size mode_pixels(const SDL_DisplayMode& mode) {
    const float density = mode.pixel_density > 0.0F ? mode.pixel_density : 1.0F;
    return {static_cast<std::int32_t>(std::lround(static_cast<float>(mode.w) * density)),
            static_cast<std::int32_t>(std::lround(static_cast<float>(mode.h) * density))};
}

// Every monitor as SDL reports it now.
std::vector<Monitor> list_monitors() {
    constexpr float kTitleBar = 32.0F;  // at 100 % scaling
    std::vector<Monitor> out;
    int count = 0;
    const std::unique_ptr<SDL_DisplayID, decltype(&SDL_free)> ids{SDL_GetDisplays(&count), SDL_free};
    for (int i = 0; ids && i < count; ++i) {
        const SDL_DisplayID id = ids.get()[i];
        SDL_Rect r{};
        if (!SDL_GetDisplayBounds(id, &r)) {
            detail::warn_sdl_error("SDL_GetDisplayBounds", std::format("monitor {}", id));
            continue;
        }
        Monitor m{.id = id, .bounds = {r.x, r.y, r.w, r.h}, .primary = id == SDL_GetPrimaryDisplay()};
        const char* name = SDL_GetDisplayName(id);
        // SDL gives a nameless monitor its number as a name; that changes and identifies nothing.
        m.name = name != nullptr && std::to_string(id) != name ? name : "";
        m.usable = SDL_GetDisplayUsableBounds(id, &r) ? render::Rect{r.x, r.y, r.w, r.h} : m.bounds;
        const SDL_DisplayMode* desktop = SDL_GetDesktopDisplayMode(id);
        m.pixels = desktop != nullptr ? mode_pixels(*desktop) : render::Size{m.bounds.w, m.bounds.h};
        const float scale = SDL_GetDisplayContentScale(id);
        m.title_bar = static_cast<std::int32_t>(std::lround(kTitleBar * (scale > 0.0F ? scale : 1.0F)));
        int modes = 0;
        const std::unique_ptr<SDL_DisplayMode*, decltype(&SDL_free)> list{SDL_GetFullscreenDisplayModes(id, &modes),
                                                                          SDL_free};
        for (int k = 0; list && k < modes; ++k) {
            m.modes.push_back(mode_pixels(*list.get()[k]));
        }
        out.push_back(std::move(m));
    }
    return out;
}

// The window as the display control moves it.
class SdlDisplay final : public DisplayDevice {
public:
    // `side`: a loop beside the window asks its thread for every one of these.
    SdlDisplay(SDL_Window* window, SideLoop& side) : window_(window), side_(side) {}

    [[nodiscard]] std::vector<Monitor> monitors() const override {
        std::vector<Monitor> out;
        on_window([&] { out = list_monitors(); });
        return out;
    }

    [[nodiscard]] Placement placement() const override {
        Placement p;
        on_window([&] { p = place_now(); });
        return p;
    }

    bool fill_monitor(std::uint32_t monitor) override {
        bool done = false;
        on_window([&] { done = fill_now(monitor); });
        return done;
    }

    bool leave_full_screen() override {
        bool done = false;
        on_window([&] { done = switch_to(false); });
        return done;
    }

    void place(render::Rect r, bool maximized) override {
        on_window([&] { put(r, maximized); });
    }

private:
    void on_window(const std::function<void()>& work) const {
        if (side_.aside()) {
            side_.call(work);
        } else {
            work();
        }
    }

    [[nodiscard]] Placement place_now() const {
        Placement p;
        SDL_GetWindowPosition(window_, &p.window.x, &p.window.y);
        SDL_GetWindowSize(window_, &p.window.w, &p.window.h);
        const SDL_WindowFlags flags = SDL_GetWindowFlags(window_);
        p.maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
        p.minimized = (flags & SDL_WINDOW_MINIMIZED) != 0;
        if (const char* driver = SDL_GetCurrentVideoDriver();
            driver != nullptr && std::string_view{driver} == "wayland") {
            p.monitor = SDL_GetDisplayForWindow(window_);
        }
        return p;
    }

    bool fill_now(std::uint32_t monitor) {
        // SDL takes the monitor of the last position asked for. No mode is set, so the desktop keeps its resolution.
        if (monitor != 0 && ((SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0 ||
                             SDL_GetDisplayForWindow(window_) != monitor)) {
            const auto middle = static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(monitor));
            if (!SDL_SetWindowPosition(window_, middle, middle)) {
                OPENMOO2_LOG_DEBUG("platform", "window not moved to monitor {}: {}", monitor, SDL_GetError());
            }
        }
        return switch_to(true);
    }

    void put(render::Rect r, bool maximized) {
        if ((SDL_GetWindowFlags(window_) & SDL_WINDOW_MAXIMIZED) != 0 && !SDL_RestoreWindow(window_)) {
            detail::warn_sdl_error("SDL_RestoreWindow", "");
        }
        // The place first: the size then counts on the new monitor, which may be scaled differently.
        // Not every system lets a program choose the place (Wayland).
        if (!SDL_SetWindowPosition(window_, r.x, r.y)) {
            OPENMOO2_LOG_DEBUG("platform", "window not moved to {},{}: {}", r.x, r.y, SDL_GetError());
        }
        if (!SDL_SetWindowSize(window_, r.w, r.h)) {
            detail::warn_sdl_error("SDL_SetWindowSize", std::format("{}x{}", r.w, r.h));
        }
        if (maximized && !SDL_MaximizeWindow(window_)) {
            detail::warn_sdl_error("SDL_MaximizeWindow", "");
        }
        SDL_SyncWindow(window_);
    }

    bool switch_to(bool full_screen) {
        if (!SDL_SetWindowFullscreen(window_, full_screen)) {
            detail::warn_sdl_error("SDL_SetWindowFullscreen", full_screen ? "true" : "false");
            return false;
        }
        SDL_SyncWindow(window_);
        return true;
    }

    SDL_Window* window_;
    SideLoop& side_;
};

// How many pictures a second the window's monitor shows at most; 0 = it does not say.
double refresh_of(SDL_Window* window) {
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    return mode != nullptr ? static_cast<double>(mode->refresh_rate) : 0;
}

constexpr std::int32_t kFullLight = 10;

// What a picture in the window is.
enum class Shown : std::uint8_t { nothing, screen, black, film, scene };

// Where a picture stands and what it belongs to.
struct Frame {
    Shown kind = Shown::nothing;
    render::Presentation on{};        // of a screen, or of the one a scene stands for
    render::Rect place{};             // of a film or a scene
    std::string screen{};             // its name, for the log
    render::Size window{};            // the one it was laid out for
    std::int32_t light = kFullLight;  // of a scene that fades: tenths
};

// The same frame in a window of another size: stretched over all of it, so nothing dark lies between the picture before
// and the one the game lays out for the new size.
Frame in_window(Frame frame, render::Size now) {
    const render::Size was = frame.window;
    if (was == now || was.w <= 0 || was.h <= 0) {
        return frame;
    }
    const auto edge = [](std::int32_t at, std::int32_t of, std::int32_t to) {
        return static_cast<std::int32_t>(((std::int64_t{at} * to) + (of / 2)) / of);
    };
    const auto moved = [&](const render::Rect& r) {
        const std::int32_t left = edge(r.x, was.w, now.w);
        const std::int32_t top = edge(r.y, was.h, now.h);
        return render::Rect{left, top, edge(r.x + r.w, was.w, now.w) - left, edge(r.y + r.h, was.h, now.h) - top};
    };
    frame.place = moved(frame.place);
    frame.on.dest = moved(frame.on.dest);
    return frame;
}

// The one place where the game's loop leaves its finished picture (SideLoop::hand_over).
struct HandedOver {
    Frame frame{};
    render::Rgba32Image picture{};
    bool fresh = false;  // another picture than the last one
    Bands changed{};     // of a film or a scene: where it differs from the one before
};

// A film or a scene is up to 48 MB large: more than goes to the graphics card between two pictures of the monitor. So
// there are two textures: one is shown while the other one gets what has changed, a part with every picture, and then
// they change places.
struct Twins {
    static constexpr std::size_t kAtOnce = std::size_t{6} * 1024 * 1024;
    // More while the monitor's turn is longer: a megabyte for each millisecond.
    static std::size_t at_once(EvenPace::Clock::duration turn) {
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(turn).count();
        return std::max(kAtOnce, static_cast<std::size_t>(ms) * 1024 * 1024);
    }

    std::array<std::unique_ptr<SDL_Texture, TextureDeleter>, 2> textures{};
    std::array<PartsToSend, 2> parts{};
    render::Size size{};
    std::size_t shown = 0;  // which of the two
    bool complete = false;  // the shown one holds a picture
    bool sending = false;   // the other one gets one

    void forget() noexcept {
        textures = {};
        size = {};
        complete = sending = false;
    }
};

// Says that a picture is drawn no longer, whatever ended it.
struct Drawing {
    bool& now;
    explicit Drawing(bool& flag) : now(flag) {}
    Drawing(const Drawing&) = delete;
    Drawing& operator=(const Drawing&) = delete;
    Drawing(Drawing&&) = delete;
    Drawing& operator=(Drawing&&) = delete;
    ~Drawing() { now = false; }
};

// What the loop reads without asking for it: noted by the window's thread in every round and after every call.
struct Noted {
    render::Size output{};
    std::int32_t curve = 0;
    MonitorState monitor = MonitorState::off;
    bool unseen = false;
    bool in_front = false;
    bool shift = false;
    bool shown = false;
    std::int32_t pointer_side = 0;  // Window::system_pointer_side
    float density = 1.0F;           // pixels for each unit of the window's size
};

std::int64_t now_ms() {
    return static_cast<std::int64_t>(SDL_GetTicks());
}

}  // namespace

// The keys that write a character by themselves: the system sends it as text while a field is open.
constexpr bool writes_text(std::uint32_t key) noexcept {
    return (key >= 0x20 && key < keys::del) || key == keys::keypad_plus || key == keys::keypad_minus ||
           (key >= 0xA0 && key < 0x20000000);  // letters of other languages; above it SDL's keys without a character
}

// The keys that may repeat while they are held in a text field.
constexpr bool edits_text(std::uint32_t key) noexcept {
    return key == keys::backspace || key == keys::del || key == keys::left || key == keys::right;
}

constexpr bool is_arrow_key(std::uint32_t code) noexcept {
    return code == keys::left || code == keys::right || code == keys::up || code == keys::down;
}

// Keys that are no press of their own: Shift, Ctrl, Alt, the Windows key, the locks, Print Screen, the volume and the
// player of music. Alt + Tab or a louder sound must not close a message that any key closes, nor end a film.
constexpr bool is_side_key(std::uint32_t key) noexcept {
    return (key >= SDLK_LCTRL && key <= SDLK_RGUI) || (key >= SDLK_MEDIA_PLAY && key <= SDLK_MEDIA_SELECT) ||
           key == SDLK_MODE || key == SDLK_CAPSLOCK || key == SDLK_NUMLOCKCLEAR || key == SDLK_SCROLLLOCK ||
           key == SDLK_PRINTSCREEN || key == SDLK_MUTE || key == SDLK_VOLUMEUP || key == SDLK_VOLUMEDOWN;
}

// What stands between a pressed key and the character the system makes of it.
struct TextKeys {
    bool on = false;       // a text field is open
    bool refused = false;  // the system has no text input: asked once
    bool fresh = false;    // a key went down since it was opened
    bool mute = false;     // the last key counted as a key, or was held when the field opened: its character does not
    bool extra = false;    // PadKey::extra of the last key
    bool held = false;     // the last key is held down: its character is no new press
    std::deque<std::string> unseen;  // the characters of test runs: SDL keeps only a pointer
    // When the last key came in while the system wrote no text: no character follows it or one before it, however late
    // it is read. The events come in all the time, also before the field was open.
    std::uint64_t unwritten = 0;

    // A key goes down; true when the system's character counts and not the key.
    bool press(const PadKey& pad, std::uint8_t mods, bool repeat) {
        const bool ctrl = (mods & kModCtrl) != 0;
        const bool alt = (mods & kModAlt) != 0;
        fresh = fresh || !repeat;
        const bool text = on && writes_text(pad.key) && ctrl == alt;  // both together are AltGr
        mute = !text || !fresh;
        extra = pad.extra;
        held = repeat;
        return text;
    }
};

// The code points of a UTF-8 text; a broken one ends it.
std::vector<std::uint32_t> code_points(const char* text) {
    std::vector<std::uint32_t> out;
    for (const char* p = text; p != nullptr && *p != '\0';) {
        const std::uint32_t c = SDL_StepUTF8(&p, nullptr);
        if (c == 0 || c == SDL_INVALID_UNICODE_CODEPOINT) {
            break;
        }
        out.push_back(c);
    }
    return out;
}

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
    Twins twins;  // the same beside the game's loop
    std::unique_ptr<SDL_Texture, TextureDeleter> film_window;
    render::Size film_window_size{};
    render::Rgba32Image rgba;
    std::string renderer_name;
    // The game's loop beside the window (#2408).
    mutable SideLoop side;
    HandedOver handed{};
    Frame shown{};            // what the textures hold now; the window's thread only
    bool lost = false;        // the textures were made anew: the next picture goes to them whatever has changed
    std::string next_screen;  // the loop's thread only
    // The size the loop works with: the same in a whole round, so all of a picture is laid out for one window.
    render::Size loop_window{};
    EvenPace even;
    FramePace pace;
    int rounds_to_refresh = 0;                       // until the monitor is asked again
    double refresh = 0;                              // WindowOptions::refresh
    bool drawing = false;                            // a picture is being drawn now
    bool beside = false;                             // a loop runs beside the window
    std::chrono::steady_clock::time_point probed{};  // when the graphics card was tried last (probe_card)
    std::unique_ptr<SDL_Texture, TextureDeleter> probe;
    std::thread::id thread = std::this_thread::get_id();      // the window's
    std::unique_lock<std::mutex>* pumping = nullptr;          // held while the events of the system come in
    std::function<void(const render::Rgba32Image&)> every{};  // watch_unseen
    int renderers = 0;                                        // made so far
    mutable std::mutex noted_mutex;
    Noted noted{};
    std::unique_ptr<SdlDisplay> device;
    // The last key or mouse of the player: a scene that only waits keeps the screen on for so long (#1850).
    std::chrono::steady_clock::time_point last_input = std::chrono::steady_clock::now();
    std::unique_ptr<DisplayControl> display;
    bool key_repeat = false;
    TextKeys text;
    bool pointer_visible = true;
    std::unique_ptr<SDL_Cursor, CursorDeleter> pointer;       // a picture of ours; null = the system's arrow
    std::unique_ptr<SDL_Cursor, CursorDeleter> wait_pointer;  // the system's, made when it is first wanted
    // The film at the pointer (set_pointer_film) and the picture of it that is shown; `then` null = none runs.
    struct PointerPlay {
        render::PointerFilmPtr once{};
        render::PointerFilmPtr then{};
        std::int32_t side_once = 0;  // in the pixels a cursor counts in
        std::int32_t side_then = 0;
        std::chrono::steady_clock::time_point begun{};
        render::PointerPicture seen{};
    };
    PointerPlay play;
    int pointer_pictures = 0;       // of films, shown so far
    bool ctrl = false;              // Ctrl is down, as far as the events have been read
    bool minimised_unseen = false;  // a test run says that the window is minimised
    bool never_seen = false;        // WindowOptions::unseen
    std::int32_t wheel_rest = 0;    // 120ths of a row that make no whole row yet
    bool vsync = true;
    // The look of an old monitor (#307). Declared after the renderer: its parts go first.
    detail::MonitorPasses passes;
    MonitorValues monitor{};
    MonitorState monitor_state = MonitorState::off;
    render::MonitorWatchdog watchdog{};
    render::ReducedLook reduced{};  // the window's size when the look was too slow
    bool cheap = false;
    bool driver_reset = false;  // the next frame makes the textures anew
    bool driver_lost = false;   // the next frame makes everything anew that draws
    int failing_uploads = 0;    // test runs: so many pictures still fail
    std::chrono::steady_clock::time_point last_present{};
    std::function<void(const render::Rgba32Image&)> grab;
    std::unique_ptr<SessionEndWatch> session_end;  // after the window: goes first

    [[nodiscard]] Noted note() const {
        const std::scoped_lock lock(noted_mutex);
        return noted;
    }
    // A film or a scene goes to the loop's place; one that is not fresh lies there already.
    void hand_over_film(const render::Rgba32Image* picture, bool fresh, Frame frame) {
        side.hand_over([&] {
            HandedOver& to = handed;
            const bool there = to.frame.kind == Shown::film || to.frame.kind == Shown::scene;
            to.fresh = picture != nullptr && (fresh || !there || to.picture.size != picture->size);
            to.changed.clear();
            if (to.fresh && there) {
                to.changed = take_changes(*picture, to.picture);
            } else if (to.fresh) {  // what lies there is no film: it says nothing about the textures
                to.picture = *picture;
                to.changed = whole_bands(picture->size);
            }
            to.frame = std::move(frame);
            to.frame.screen = next_screen;
            to.frame.window = loop_window;
        });
    }
    // A scene may only wait for a click, unlike a film: then the screen's own idle time counts after a while.
    [[nodiscard]] bool scene_keeps_awake() const {
        constexpr std::chrono::minutes kScene{5};
        return std::chrono::steady_clock::now() - last_input < kScene;
    }
    void log_pace(const std::optional<FramePace::Report>& report) const {
        if (report) {
            OPENMOO2_LOG_DEBUG("platform", "{}", pace_text(*report));
        }
    }

    // The look of an old monitor is wanted and was not given up.
    [[nodiscard]] bool monitor_wanted() const noexcept {
        return monitor.enabled() && monitor_state != MonitorState::unavailable &&
               monitor_state != MonitorState::failed && monitor_state != MonitorState::too_slow;
    }
    [[nodiscard]] bool monitor_drawn() const noexcept { return monitor_wanted() && passes.ready(); }
    static bool SDLCALL told_at_once(void* window, SDL_Event* event);

    // The texture with the film or the scene that is shown.
    [[nodiscard]] SDL_Texture* film_shown() const noexcept {
        return twins.complete ? twins.textures[twins.shown].get() : film.get();
    }
    [[nodiscard]] std::int32_t curve() const noexcept { return monitor_drawn() && !cheap ? monitor.curve : 0; }
    // The time between two presents is the frame time the player sees. `out`: the window's size in pixels.
    void watch_frame_time(render::Size out) {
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
                reduced.start(out);
                break;
            case render::MonitorWatchdog::Action::switch_off:
                monitor_state = MonitorState::too_slow;
                reduced.start(out);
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
                       options.size.h,
                       !options.fullscreen   ? "as remembered"
                       : *options.fullscreen ? "yes"
                                             : "no");
    const StartPlan plan = plan_start(list_monitors(), {.fullscreen = options.fullscreen,
                                                        .size = options.size,
                                                        .base_size = options.base_size,
                                                        .memory = options.memory,
                                                        .monitor = options.on_monitor,
                                                        .unseen = options.unseen});
    impl_->never_seen = options.unseen;
    const render::Size size{plan.window.w, plan.window.h};
    SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    // The system lets no window with an edge to drag be larger than its screens.
    if (options.resizable && !options.unseen) {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    if (plan.fullscreen) {
        flags |= SDL_WINDOW_FULLSCREEN;
    } else if (plan.maximized) {
        flags |= SDL_WINDOW_MAXIMIZED;
    }
    if (options.hidden) {
        flags |= SDL_WINDOW_HIDDEN;
    }
    // Made at its place at once: full screen then opens on the right monitor, and the window waits behind it.
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, options.title.c_str());
    if (plan.monitor != 0) {
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, plan.window.x);
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, plan.window.y);
    }
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, size.w);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, size.h);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, static_cast<Sint64>(flags));
    impl_->window.reset(SDL_CreateWindowWithProperties(props));
    SDL_DestroyProperties(props);
    if (!impl_->window) {
        detail::throw_sdl_error("SDL_CreateWindow", std::format("title={} size={}x{} flags={:#x}", options.title,
                                                                size.w, size.h, static_cast<std::uint64_t>(flags)));
    }
    // The system then stops a drag of the edge there (#555).
    if (!SDL_SetWindowMinimumSize(impl_->window.get(), std::min(kSmallestWindow.w, size.w),
                                  std::min(kSmallestWindow.h, size.h))) {
        detail::warn_sdl_error("SDL_SetWindowMinimumSize", std::format("{}x{}", kSmallestWindow.w, kSmallestWindow.h));
    }
    impl_->device = std::make_unique<SdlDisplay>(impl_->window.get(), impl_->side);
    const render::Size resolution = options.resolution.w > 0 ? options.resolution
                                    : options.memory         ? options.memory->resolution
                                                             : render::Size{};
    impl_->display = std::make_unique<DisplayControl>(*impl_->device, plan, resolution, options.base_size);
    impl_->key_repeat = options.key_repeat;
    impl_->vsync = options.vsync;
    impl_->refresh = options.refresh;
    create_renderer(options.monitor.enabled());
    set_monitor_look(options.monitor);
    if (!SDL_AddEventWatch(&Impl::told_at_once, this)) {  // last: nothing takes it away when the window fails
        detail::warn_sdl_error("SDL_AddEventWatch", "");
    }
    const render::Size out = output_size();
    OPENMOO2_LOG_INFO("platform", "{} on monitor {} of {}, window {}x{} at {},{} (output {}x{} pixels), renderer '{}'",
                      plan.fullscreen ? "full screen" : "window", plan.monitor, impl_->display->monitors().size(),
                      size.w, size.h, plan.window.x, plan.window.y, out.w, out.h, impl_->renderer_name);
}

// Makes the renderer (anew): the graphics card's for the monitor look, else SDL's default, else software.
void Window::create_renderer(bool graphics_card) {
    impl_->passes.destroy();
    forget_textures();
    ++impl_->renderers;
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
    }
    OPENMOO2_LOG_DEBUG("platform", "renderer '{}' made, vsync={}", impl_->renderer_name, impl_->vsync);
}

void Window::forget_textures() noexcept {
    impl_->enlarged.reset();
    impl_->enlarged_size = {};
    impl_->film.reset();
    impl_->film_size = {};
    impl_->twins.forget();
    impl_->probe.reset();
    impl_->film_window.reset();
    impl_->film_window_size = {};
    impl_->texture.reset();
    impl_->texture_size = {};
    impl_->lost = true;
}

// The renderer comes back with the look of an old monitor, unless that was given up before.
void Window::renew(Renewal what) {
    const bool look = impl_->monitor_wanted();
    if (what == Renewal::pictures && !look) {
        OPENMOO2_LOG_INFO("platform", "the textures are made anew");
        forget_textures();
        return;
    }
    OPENMOO2_LOG_INFO("platform", "the renderer '{}' is made anew", impl_->renderer_name);
    create_renderer(look);
    if (look) {
        (void)load_monitor_look();
    }
}

namespace {

// Nobody touches the mouse during a film or a scene; else the system's own idle time counts. Both calls do nothing when
// the state is already so, and a system that has no such wish to take refuses in silence.
void keep_screen_awake(bool on) {
    if (on) {
        static_cast<void>(SDL_DisableScreenSaver());
    } else {
        static_cast<void>(SDL_EnableScreenSaver());
    }
}

}  // namespace

bool Window::unseen() const noexcept {
    if (impl_->side.aside()) {
        return impl_->note().unseen;
    }
    return impl_->minimised_unseen ||
           (SDL_GetWindowFlags(impl_->window.get()) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) != 0;
}

bool Window::keeps_screen_awake() const {
    bool awake = false;
    on_window_thread([&] { awake = !SDL_ScreenSaverEnabled(); });
    return awake;
}

void Window::idle_unseen(std::chrono::seconds by) {
    if (impl_->side.aside()) {
        on_window_thread([&] { idle_unseen(by); });
        return;
    }
    impl_->last_input -= by;
}

void Window::rest() {
    if (impl_->side.aside()) {  // the window's thread has seen it, too, and lets the screen sleep
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        return;
    }
    keep_screen_awake(false);
    // Nobody sees it, and a minimised window does not wait for the screen on every system: the program would run as
    // fast as it can.
    impl_->film.reset();  // the picture that comes back is taken anew
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
}

void Window::show(const std::function<void()>& draw, bool moving) {
    if (unseen()) {
        rest();
        return;
    }
    keep_screen_awake(moving);
    draw_with_tries(
        [&] {
            if (std::exchange(impl_->driver_lost, false)) {
                impl_->driver_reset = false;
                renew(Renewal::renderer);
            } else if (std::exchange(impl_->driver_reset, false)) {
                renew(Renewal::pictures);
            }
            draw();
        },
        [this](Renewal what) { renew(what); },
        [](std::chrono::milliseconds wait) { std::this_thread::sleep_for(wait); });
}

void Window::upload(SDL_Texture* texture, const render::Rgba32Image& picture, const char* what,
                    const render::Rect* part) {
    const bool refused = impl_->failing_uploads > 0;
    if (refused) {
        --impl_->failing_uploads;
        SDL_SetError("refused by a test run");
    }
    SDL_Rect to{};
    const std::uint8_t* from = picture.bytes.data();
    if (part != nullptr) {
        to = {part->x, part->y, part->w, part->h};
        from += (static_cast<std::size_t>(part->y) * picture.pitch()) + (static_cast<std::size_t>(part->x) * 4);
    }
    if (refused ||
        !SDL_UpdateTexture(texture, part != nullptr ? &to : nullptr, from, static_cast<int>(picture.pitch()))) {
        detail::throw_sdl_error("SDL_UpdateTexture", std::format("{} {}x{}", what, picture.size.w, picture.size.h));
    }
}

void Window::fail_uploads_unseen(int count) {
    if (impl_->side.aside()) {
        on_window_thread([&] { fail_uploads_unseen(count); });
        return;
    }
    impl_->failing_uploads = count;
}

void Window::minimise_unseen(bool on) {
    if (impl_->side.aside()) {
        on_window_thread([&] { minimise_unseen(on); });
        return;
    }
    impl_->minimised_unseen = on;
}

void Window::set_vsync(bool on) {
    if (impl_->side.aside()) {
        on_window_thread([&] { set_vsync(on); });
        return;
    }
    if (on == impl_->vsync) {
        return;
    }
    impl_->vsync = on;
    impl_->rounds_to_refresh = 0;  // the pace hears of it at once
    if (!SDL_SetRenderVSync(impl_->renderer.get(), on ? 1 : 0)) {
        detail::warn_sdl_error("SDL_SetRenderVSync", on ? "1" : "0");
    }
    OPENMOO2_LOG_INFO("platform", "waiting for the screen: {}", on);
}

// Takes new settings of the old monitor look (#307).
void Window::set_monitor_look(const MonitorValues& values) {
    if (impl_->side.aside()) {
        on_window_thread([&] { set_monitor_look(values); });
        return;
    }
    if (values == impl_->monitor) {
        return;
    }
    impl_->monitor = values;
    start_monitor_look();
}

void Window::start_monitor_look() {
    const MonitorValues& values = impl_->monitor;
    impl_->cheap = false;
    impl_->reduced.clear();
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
        if (!load_monitor_look()) {
            return;
        }
    }
    impl_->monitor_state = MonitorState::on;
    OPENMOO2_LOG_INFO(
        "platform",
        "old monitor look: scanlines {}, stripes {}, glow {}, corners {}, curve {}, tone {} (renderer '{}')",
        values.scanlines, values.stripes, values.glow, values.corners, values.curve, values.tone, impl_->renderer_name);
}

// Before a frame is drawn: the renderer may be made anew.
void Window::try_look_again() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    if (impl_->reduced.smaller_now(output_size(), std::chrono::duration_cast<std::chrono::milliseconds>(now).count())) {
        OPENMOO2_LOG_INFO("platform", "old monitor look: the window is smaller now, the whole look is tried again");
        start_monitor_look();
    }
}

bool Window::load_monitor_look() {
    const std::string error = impl_->renderer_name == "gpu"
                                  ? impl_->passes.create(impl_->renderer.get())
                                  : std::format("the renderer '{}' has no shaders", impl_->renderer_name);
    if (!error.empty()) {
        impl_->monitor_state = MonitorState::unavailable;
        OPENMOO2_LOG_WARN("platform", "old monitor look not possible here, plain picture: {}", error);
    }
    return error.empty();
}

MonitorState Window::monitor_state() const noexcept {
    return impl_->side.aside() ? impl_->note().monitor : impl_->monitor_state;
}

void Window::grab_next_frame(std::function<void(const render::Rgba32Image&)> sink) {
    if (impl_->side.aside()) {
        on_window_thread([&] { grab_next_frame(std::move(sink)); });
        return;
    }
    impl_->grab = std::move(sink);
}

void Window::on_session_end(std::function<void()> ended) {
    if (impl_->side.aside()) {
        on_window_thread([&] { on_session_end(std::move(ended)); });
        return;
    }
    void* native =
        SDL_GetPointerProperty(SDL_GetWindowProperties(impl_->window.get()), SDL_PROP_WINDOW_WIN32_HWND_POINTER,
                               nullptr);  // null: not on Windows, headless
    impl_->session_end.reset();
    impl_->session_end = std::make_unique<SessionEndWatch>(native, [this, ended = std::move(ended)] {
        if (ended) {
            // The loop works on what it saves, and may start or stop the sound meanwhile.
            std::unique_lock<std::mutex>* const pumping = std::exchange(impl_->pumping, nullptr);
            if (pumping != nullptr) {
                pumping->unlock();
            }
            static_cast<void>(impl_->side.ask_loop(ended));
            if (pumping != nullptr) {
                pumping->lock();
                impl_->pumping = pumping;
            }
        }
    });
}

Window::~Window() {
    SDL_RemoveEventWatch(&Impl::told_at_once, this);
}

const std::string& Window::renderer_name() const noexcept {
    return impl_->renderer_name;
}

// SDL keeps the events in its queue.
void Window::answer_system() {
    if (impl_->side.aside()) {  // the window's thread answers all the time; what it wants of the loop is done here
        impl_->side.call([] { SDL_PumpEvents(); }, true);
        return;
    }
    SDL_PumpEvents();
}

// SDL's events as the program's own.
std::vector<Event> Window::poll_events(bool take_files) {
    std::vector<Event> events;
    if (impl_->side.aside()) {
        impl_->side.call(
            [&] {
                events = poll_events(take_files);
                note_state();
            },
            true);
        impl_->loop_window = impl_->note().output;
        return events;
    }
    bool monitors_changed = false;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_EVENT_KEY_DOWN || (e.type >= SDL_EVENT_MOUSE_MOTION && e.type <= SDL_EVENT_MOUSE_WHEEL)) {
            impl_->last_input = std::chrono::steady_clock::now();
        }
        switch (e.type) {
            case SDL_EVENT_DROP_FILE:
                // SDL owns the path only until the next poll.
                if (take_files && e.drop.data != nullptr && *e.drop.data != '\0') {
                    events.push_back({.type = EventType::drop_file, .file = e.drop.data});
                }
                break;
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                events.push_back({.type = EventType::quit, .by_system = e.type == SDL_EVENT_QUIT});
                break;
            case SDL_EVENT_KEY_DOWN: {
                impl_->ctrl = (e.key.mod & SDL_KMOD_CTRL) != 0;
                std::uint8_t mods = 0;
                mods |= (e.key.mod & SDL_KMOD_SHIFT) != 0 ? kModShift : 0;
                mods |= (e.key.mod & SDL_KMOD_CTRL) != 0 ? kModCtrl : 0;
                mods |= (e.key.mod & SDL_KMOD_ALT) != 0 ? kModAlt : 0;
                const PadKey pad =
                    pad_key(e.key.key, (e.key.mod & SDL_KMOD_NUM) != 0, (e.key.mod & SDL_KMOD_SHIFT) != 0);
                if (is_fullscreen_key(e.key.key, mods)) {
                    if (!e.key.repeat) {  // held down it switches once
                        impl_->display->toggle();
                    }
                } else if (e.key.timestamp > impl_->text.unwritten && impl_->text.press(pad, mods, e.key.repeat)) {
                    break;  // its character follows
                } else if (is_side_key(e.key.key)) {
                    break;  // the modifiers of the next key tell of it
                } else if (!e.key.repeat || impl_->key_repeat || (impl_->text.on && edits_text(pad.key))) {
                    const SDL_Keycode written = SDL_GetKeyFromScancode(
                        e.key.scancode, static_cast<SDL_Keymod>(e.key.mod & SDL_KMOD_SHIFT), false);
                    events.push_back({.type = EventType::key_down,
                                      .key = pad.key,
                                      .modifiers = mods,
                                      .sign = written_sign(e.key.key, written, (mods & kModShift) != 0),
                                      .repeat = e.key.repeat,
                                      .pad_extra = pad.extra});
                }
                break;
            }
            case SDL_EVENT_KEY_UP:
                impl_->ctrl = (e.key.mod & SDL_KMOD_CTRL) != 0;
                impl_->text.mute = impl_->text.held = false;
                if (is_arrow_key(pad_key(e.key.key, false, false).key)) {
                    events.push_back({.type = EventType::arrow_up});
                }
                break;
            case SDL_EVENT_TEXT_INPUT:
                if (impl_->text.on && !impl_->text.mute) {
                    for (const std::uint32_t c : code_points(e.text.text)) {
                        events.push_back({.type = EventType::text,
                                          .key = c,
                                          .repeat = impl_->text.held,
                                          .pad_extra = impl_->text.extra});
                    }
                }
                break;
            case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
            case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
                impl_->display->system_switched((SDL_GetWindowFlags(impl_->window.get()) & SDL_WINDOW_FULLSCREEN) != 0);
                break;
            case SDL_EVENT_DISPLAY_ADDED:
            case SDL_EVENT_DISPLAY_REMOVED:
            case SDL_EVENT_DISPLAY_MOVED:
            case SDL_EVENT_DISPLAY_ORIENTATION:
            case SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED:
            case SDL_EVENT_DISPLAY_CONTENT_SCALE_CHANGED:
            case SDL_EVENT_DISPLAY_USABLE_BOUNDS_CHANGED:
                monitors_changed = true;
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
                    out.clicks = e.button.clicks;
                    out.modifiers = out.type == EventType::mouse_down && impl_->ctrl ? kModCtrl : std::uint8_t{0};
                }
                events.push_back(out);
                break;
            }
            case SDL_EVENT_MOUSE_WHEEL: {
                SDL_ConvertEventToRenderCoordinates(impl_->renderer.get(), &e);
                // A flipped wheel (natural scrolling) reports the opposite sign: undo it so "up" always means up.
                const float rows = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
                Event out;
                out.type = EventType::mouse_wheel;
                out.pos = {static_cast<std::int32_t>(e.wheel.mouse_x), static_cast<std::int32_t>(e.wheel.mouse_y)};
                out.wheel_part = static_cast<std::int32_t>(std::lround(rows * 120.0F));
                if (out.wheel_part == 0) {
                    break;  // to the side only: what is left of a row stays
                }
                // The small steps of a touch pad add up to rows; the other direction begins anew.
                if ((out.wheel_part > 0) != (impl_->wheel_rest > 0)) {
                    impl_->wheel_rest = 0;
                }
                impl_->wheel_rest += out.wheel_part;
                out.wheel = impl_->wheel_rest / 120;
                impl_->wheel_rest %= 120;
                events.push_back(out);
                break;
            }
            case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                impl_->ctrl = impl_->ctrl && e.type != SDL_EVENT_WINDOW_FOCUS_LOST;
                events.push_back({.type = EventType::mouse_leave});
                if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                    events.push_back({.type = EventType::focus_lost});
                }
                break;
            case SDL_EVENT_AUDIO_DEVICE_ADDED:
                if (!e.adevice.recording) {
                    events.push_back({.type = EventType::sound_device});
                }
                break;
            case SDL_EVENT_AUDIO_DEVICE_REMOVED:
                if (!e.adevice.recording) {
                    events.push_back({.type = EventType::sound_device_gone});
                }
                break;
            case SDL_EVENT_AUDIO_DEVICE_FORMAT_CHANGED:
                if (!e.adevice.recording) {
                    events.push_back({.type = EventType::sound_speakers});
                }
                break;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                OPENMOO2_LOG_DEBUG("platform", "window resized, output {}x{} pixels", output_size().w, output_size().h);
                events.push_back({.type = EventType::resized});
                break;
            default:
                break;
        }
    }
    if (monitors_changed) {
        impl_->display->monitors_changed(now_ms());
    }
    impl_->display->look(now_ms());
    turn_pointer();
    return events;
}

bool Window::shift_held() const noexcept {
    if (impl_->side.aside()) {
        return impl_->note().shift;
    }
    return SDL_GetKeyboardFocus() == impl_->window.get() && (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
}

bool Window::in_front() const noexcept {
    if (impl_->side.aside()) {
        return impl_->note().in_front;
    }
    if (impl_->never_seen) {
        return !impl_->minimised_unseen;
    }
    const SDL_WindowFlags now = SDL_GetWindowFlags(impl_->window.get());
    return (now & SDL_WINDOW_INPUT_FOCUS) != 0 && (now & SDL_WINDOW_MINIMIZED) == 0;
}

// The next poll_events() reports it, as after a drag.
void Window::resize_unseen(render::Size size) {
    if (impl_->side.aside()) {
        on_window_thread([&] { resize_unseen(size); });
        impl_->loop_window = impl_->note().output;  // a script goes on with it in the same round
        return;
    }
    OPENMOO2_LOG_INFO("platform", "window size {}x{} set by a test run", size.w, size.h);
    impl_->device->place({0, 0, std::max(size.w, kSmallestWindow.w), std::max(size.h, kSmallestWindow.h)}, false);
}

// Asked before every round of events; only a change does something.
void Window::take_text(bool on) {
    if (on == impl_->text.on || (on && impl_->text.refused)) {
        return;
    }
    if (impl_->side.aside()) {
        on_window_thread([&] { take_text(on); });
        return;
    }
    if (!(on ? SDL_StartTextInput(impl_->window.get()) : SDL_StopTextInput(impl_->window.get()))) {
        detail::warn_sdl_error(on ? "SDL_StartTextInput" : "SDL_StopTextInput", "");
        if (on) {  // the keys go on writing into the fields, as they do without text input
            impl_->text.refused = true;
            return;
        }
    }
    impl_->text.on = on;
    impl_->text.fresh = impl_->text.mute = impl_->text.extra = false;
    OPENMOO2_LOG_DEBUG("platform", "text input {}", on ? "on" : "off");
}

std::string Window::copied_text(std::size_t most) const {
    if (impl_->side.aside()) {
        std::string out;
        on_window_thread([&] { out = copied_text(most); });
        return out;
    }
    if (!SDL_HasClipboardText()) {
        return {};
    }
    const std::unique_ptr<char, decltype(&SDL_free)> text{SDL_GetClipboardText(), SDL_free};
    return text ? std::string(text.get(), SDL_strnlen(text.get(), most)) : std::string{};
}

void Window::copy_text(const std::string& utf8) {
    if (impl_->side.aside()) {
        on_window_thread([&] { copy_text(utf8); });
        return;
    }
    if (!SDL_SetClipboardText(utf8.c_str())) {
        detail::warn_sdl_error("SDL_SetClipboardText", std::format("{} bytes", utf8.size()));
    }
}

// The next poll_events() reports it.
void Window::type_unseen(std::uint32_t character) {
    if (impl_->side.aside()) {
        on_window_thread([&] { type_unseen(character); });
        return;
    }
    if (!impl_->text.on) {
        OPENMOO2_LOG_DEBUG("platform", "a character of a test run without an open text field: ignored");
        return;
    }
    char utf8[8] = {};
    SDL_UCS4ToUTF8(character, utf8);
    SDL_Event e{};
    e.type = SDL_EVENT_TEXT_INPUT;
    e.text.windowID = SDL_GetWindowID(impl_->window.get());
    e.text.text = impl_->text.unseen.emplace_back(utf8).c_str();
    if (!SDL_PushEvent(&e)) {
        detail::warn_sdl_error("SDL_PushEvent", std::format("character {:#x}", character));
    }
}

// The next poll_events() reports it, as after a press on the keyboard.
void Window::press_unseen(std::uint32_t key, std::uint8_t modifiers, bool num_lock) {
    if (impl_->side.aside()) {
        on_window_thread([&] { press_unseen(key, modifiers, num_lock); });
        return;
    }
    SDL_Event e{};
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.windowID = SDL_GetWindowID(impl_->window.get());
    e.key.key = key;
    e.key.mod = static_cast<SDL_Keymod>(((modifiers & kModShift) != 0 ? SDL_KMOD_LSHIFT : SDL_KMOD_NONE) |
                                        ((modifiers & kModCtrl) != 0 ? SDL_KMOD_LCTRL : SDL_KMOD_NONE) |
                                        ((modifiers & kModAlt) != 0 ? SDL_KMOD_LALT : SDL_KMOD_NONE) |
                                        (num_lock ? SDL_KMOD_NUM : SDL_KMOD_NONE));
    e.key.down = true;
    if (!SDL_PushEvent(&e)) {
        detail::warn_sdl_error("SDL_PushEvent", std::format("key {:#x}", key));
    }
    const std::uint32_t meant = pad_key(key, num_lock, (modifiers & kModShift) != 0).key;
    if (impl_->text.on && writes_text(meant) && (modifiers & (kModCtrl | kModAlt)) == 0) {
        type_unseen(meant == keys::keypad_plus ? '+' : meant == keys::keypad_minus ? '-' : meant);
    }
    e.type = SDL_EVENT_KEY_UP;
    e.key.down = false;
    SDL_PushEvent(&e);
}

// The next poll_events() reports it, as after a click with the mouse.
void Window::click_unseen(render::Point at) {
    if (impl_->side.aside()) {
        on_window_thread([&] { click_unseen(at); });
        return;
    }
    const SDL_WindowID id = SDL_GetWindowID(impl_->window.get());
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.windowID = id;
    e.motion.x = static_cast<float>(at.x);
    e.motion.y = static_cast<float>(at.y);
    bool sent = SDL_PushEvent(&e);
    for (const bool down : {true, false}) {
        e = SDL_Event{};
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.windowID = id;
        e.button.button = SDL_BUTTON_LEFT;
        e.button.down = down;
        e.button.clicks = 1;
        e.button.x = static_cast<float>(at.x);
        e.button.y = static_cast<float>(at.y);
        sent = SDL_PushEvent(&e) && sent;
    }
    if (!sent) {
        detail::warn_sdl_error("SDL_PushEvent", std::format("click at {},{}", at.x, at.y));
    }
}

// The drawing area in pixels.
render::Size Window::output_size() const {
    if (impl_->side.aside()) {
        return impl_->loop_window;
    }
    int w = 0;
    int h = 0;
    if (!SDL_GetCurrentRenderOutputSize(impl_->renderer.get(), &w, &h)) {
        detail::warn_sdl_error("SDL_GetCurrentRenderOutputSize", "");
    }
    return {w, h};
}

// Where the picture goes in the window, with the curve the look bends it by.
render::Presentation Window::layout(const render::ScalingSettings& settings, render::Size resolution) const {
    render::Presentation p = render::present_at(resolution, output_size(), settings);
    p.curve = impl_->side.aside() ? impl_->note().curve : impl_->curve();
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
    if (impl_->side.aside()) {
        impl_->side.hand_over([&] {
            HandedOver& to = impl_->handed;
            to.fresh = to.frame.kind != Shown::screen || to.picture.size != size || to.picture.bytes != picture.bytes;
            if (to.fresh) {
                to.picture = picture;
            }
            to.frame = {
                .kind = Shown::screen, .on = presentation, .screen = impl_->next_screen, .window = impl_->loop_window};
        });
        return;
    }
    try_look_again();
    show(
        [&] {
            take_frame(picture);
            draw_frame(presentation);
        },
        false);
}

void Window::take_frame(const render::Rgba32Image& picture) {
    const render::Size size = picture.size;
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
    upload(impl_->texture.get(), picture, "picture");
}

void Window::draw_frame(const render::Presentation& presentation) {
    if (!SDL_SetTextureScaleMode(impl_->texture.get(),
                                 presentation.smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST)) {
        detail::warn_sdl_error("SDL_SetTextureScaleMode", presentation.smooth ? "linear" : "nearest");
    }
    impl_->watch_frame_time(output_size());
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

// What the window is about to show, for a picture of it.
static std::optional<render::Rgba32Image> read_window(SDL_Renderer* renderer) {
    const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> read{SDL_RenderReadPixels(renderer, nullptr),
                                                                           SDL_DestroySurface};
    const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> rgba{
        read ? SDL_ConvertSurface(read.get(), SDL_PIXELFORMAT_RGBA32) : nullptr, SDL_DestroySurface};
    if (!rgba) {
        detail::warn_sdl_error("SDL_RenderReadPixels", "");
        return std::nullopt;
    }
    render::Rgba32Image image{.size = {rgba->w, rgba->h}, .bytes = {}};
    const auto* row = static_cast<const std::uint8_t*>(rgba->pixels);
    for (int y = 0; y < rgba->h; ++y, row += rgba->pitch) {
        image.bytes.insert(image.bytes.end(), row, row + (static_cast<std::size_t>(rgba->w) * 4));
    }
    return image;
}

// The colour tone lies over everything else: each colour of the finished window is multiplied, which every renderer can
// do without a shader.
void Window::draw_tone() {
    if (impl_->monitor.tone <= 0) {
        return;
    }
    SDL_Renderer* renderer = impl_->renderer.get();
    const ToneParts tone = tone_parts(impl_->monitor.tone);
    if (!SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_MOD) ||
        !SDL_SetRenderDrawColorFloat(renderer, tone.red, tone.green, tone.blue, 1.0F) ||
        !SDL_RenderFillRect(renderer, nullptr)) {
        detail::warn_sdl_error("colour tone", std::format("{} percent", impl_->monitor.tone));
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

// The test picture, if one is asked for, and the frame goes to the screen.
void Window::finish_frame() {
    draw_tone();
    SDL_Renderer* renderer = impl_->renderer.get();
    if (impl_->grab) {
        const auto shown = read_window(renderer);
        std::exchange(impl_->grab, nullptr)(shown ? *shown : render::Rgba32Image{});
    }
    if (impl_->every) {
        if (const auto shown = read_window(renderer)) {
            impl_->every(*shown);
        }
    }
    if (!SDL_RenderPresent(renderer)) {
        detail::throw_sdl_error("SDL_RenderPresent", "");
    }
}

// Shows a film with the window's own pixels.
void Window::present_film(const render::Rgba32Image* picture, render::Rect place, bool fresh) {
    if (impl_->side.aside()) {
        const render::Size out = output_size();
        const bool black = picture == nullptr || place.empty() || out.w <= 0 || out.h <= 0;
        impl_->hand_over_film(black ? nullptr : picture, fresh,
                              {.kind = black ? Shown::black : Shown::film, .place = place});
        return;
    }
    try_look_again();
    const render::Size out = output_size();
    impl_->watch_frame_time(out);
    if (picture == nullptr || place.empty() || out.w <= 0 || out.h <= 0) {
        show([this] { draw_black(); }, true);
        return;
    }
    show(
        [&] {
            take_film(*picture, fresh);
            draw_film(place, out, nullptr);
        },
        true);
}

void Window::draw_black() {
    SDL_Renderer* renderer = impl_->renderer.get();
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    finish_frame();
}

// A scene in true colours, bent and lined as the screens before and after it.
void Window::present_scene(const render::Rgba32Image& picture, render::Rect place, bool fresh,
                           const render::Presentation& on, std::int32_t light) {
    if (place.empty() || on.dest.empty()) {
        present_film(nullptr, {}, false);
        return;
    }
    if (impl_->side.aside()) {
        impl_->hand_over_film(&picture, fresh, {.kind = Shown::scene, .on = on, .place = place, .light = light});
        return;
    }
    try_look_again();
    const render::Size out = output_size();
    impl_->watch_frame_time(out);
    show(
        [&] {
            take_film(picture, fresh);
            draw_film(place, out, &on, light);
        },
        impl_->scene_keeps_awake());
}

// A new texture takes the picture in any case, so a film goes on where it is.
void Window::take_film(const render::Rgba32Image& picture, bool fresh) {
    const render::Size size = picture.size;
    if (!impl_->film || impl_->film_size != size) {
        impl_->film.reset(new_film_texture(size));
        impl_->film_size = size;
        fresh = true;
    }
    if (fresh) {
        upload(impl_->film.get(), picture, "film");
    }
}

SDL_Texture* Window::new_film_texture(render::Size size) const {
    SDL_Texture* const texture =
        SDL_CreateTexture(impl_->renderer.get(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, size.w, size.h);
    if (texture == nullptr) {
        detail::throw_sdl_error("SDL_CreateTexture", std::format("film {}x{}", size.w, size.h));
    }
    if (!SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR) ||
        !SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE)) {
        detail::warn_sdl_error("SDL_SetTextureScaleMode", "film, linear");
    }
    return texture;
}

// Beside the loop: a part of what has changed goes to the hidden texture. True = that was all, it is shown now.
bool Window::send_film(const render::Rgba32Image& picture, const Bands& changed) {
    Twins& two = impl_->twins;
    if (two.complete && !two.sending && !impl_->lost && two.size == picture.size &&
        std::ranges::all_of(changed, &BandPart::empty)) {
        return true;  // the same picture: the shown texture holds it already
    }
    std::size_t most = Twins::at_once(impl_->even.turn() * impl_->even.turns());
    if (impl_->lost) {
        most = std::numeric_limits<std::size_t>::max();  // nothing is left that could be shown meanwhile
    }
    if (two.size != picture.size) {
        if (two.complete && (impl_->shown.kind == Shown::film || impl_->shown.kind == Shown::scene)) {
            most = std::numeric_limits<std::size_t>::max();  // the textures go that are shown: one longer wait
        }
        two.forget();
        for (std::size_t i = 0; i < two.textures.size(); ++i) {
            two.textures[i].reset(new_film_texture(picture.size));
            two.parts[i].all(picture.size);
        }
        two.size = picture.size;
        two.sending = true;
    } else if (!std::exchange(two.sending, true)) {
        for (PartsToSend& parts : two.parts) {
            parts.add(changed);
        }
    }
    const std::size_t hidden = 1 - two.shown;
    std::size_t sent = 0;
    while (sent < most) {
        const std::optional<render::Rect> part = two.parts[hidden].next(most - sent);
        if (!part) {
            break;
        }
        upload(two.textures[hidden].get(), picture, "film", &*part);
        sent += static_cast<std::size_t>(part->w) * static_cast<std::size_t>(part->h) * 4;
    }
    if (!two.parts[hidden].done()) {
        return false;
    }
    two.shown = hidden;
    two.complete = true;
    two.sending = false;
    return true;
}

void Window::draw_film(render::Rect place, render::Size out, const render::Presentation* on, std::int32_t light) {
    // A fade changes no picture, only how much of its light is shown; as render::dim does it.
    const auto part = static_cast<Uint8>((((std::clamp(light, 0, kFullLight) * 256) / kFullLight) * 255) / 256);
    if (!SDL_SetTextureColorMod(impl_->film_shown(), part, part, part)) {
        detail::warn_sdl_error("SDL_SetTextureColorMod", std::format("light {}", light));
    }
    SDL_Renderer* renderer = impl_->renderer.get();
    // The old monitor is the whole window for a film, the screen's own place for a scene.
    render::Presentation tube = on != nullptr ? *on : layout({.mode = render::AspectMode::wide, .fill = true});
    if (on == nullptr) {
        tube.dest = {0, 0, out.w, out.h};
    }
    const render::Rect inside{place.x - tube.dest.x, place.y - tube.dest.y, place.w, place.h};
    // Without the old monitor the film goes straight to its place.
    SDL_Texture* whole =
        impl_->monitor_drawn() ? film_on_monitor(inside, {tube.dest.w, tube.dest.h}, on != nullptr) : nullptr;
    if (whole == nullptr) {
        const SDL_FRect dest{static_cast<float>(place.x), static_cast<float>(place.y), static_cast<float>(place.w),
                             static_cast<float>(place.h)};
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        if (!SDL_RenderTexture(renderer, impl_->film_shown(), nullptr, &dest)) {
            detail::throw_sdl_error("SDL_RenderTexture",
                                    std::format("film at {},{} {}x{}", place.x, place.y, place.w, place.h));
        }
    } else {
        draw_picture(whole, tube);
    }
    finish_frame();
}

// The film at its place in a picture of the monitor's size; null when the renderer cannot do it. The screen a scene
// stands for is a little larger than the window, and the curve brings some of the rest into sight: the scene goes on.
SDL_Texture* Window::film_on_monitor(render::Rect place, render::Size monitor, bool to_edge) {
    SDL_Renderer* renderer = impl_->renderer.get();
    if (!impl_->film_window || impl_->film_window_size != monitor) {
        impl_->film_window.reset(
            SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, monitor.w, monitor.h));
        if (!impl_->film_window) {
            detail::warn_sdl_error("SDL_CreateTexture", std::format("film window {}x{}", monitor.w, monitor.h));
            return nullptr;
        }
        impl_->film_window_size = monitor;
        SDL_SetTextureScaleMode(impl_->film_window.get(), SDL_SCALEMODE_LINEAR);
    }
    const SDL_FRect dest{static_cast<float>(place.x), static_cast<float>(place.y), static_cast<float>(place.w),
                         static_cast<float>(place.h)};
    const bool ok = SDL_SetRenderTarget(renderer, impl_->film_window.get()) &&
                    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255) && SDL_RenderClear(renderer) &&
                    (!to_edge || SDL_RenderTexture(renderer, impl_->film_shown(), nullptr, nullptr)) &&
                    SDL_RenderTexture(renderer, impl_->film_shown(), nullptr, &dest);
    if (!ok) {
        detail::warn_sdl_error("SDL_SetRenderTarget", std::format("film window {}x{}", monitor.w, monitor.h));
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
    if (impl_->side.aside()) {
        on_window_thread([&] { set_system_pointer_visible(visible); });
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

// --- the game's loop beside the window (#2408) ---

void Window::on_window_thread(const std::function<void()>& work) const {
    if (!impl_->side.aside()) {
        work();
        return;
    }
    impl_->side.call([&] {
        work();
        const_cast<Window*>(this)->note_state();  // NOLINT(cppcoreguidelines-pro-type-const-cast): only a note
    });
}

void Window::await_picture() {
    if (impl_->side.aside()) {
        impl_->side.await_picture();
    } else {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

bool Window::has_shown() const noexcept {
    return !impl_->side.aside() || impl_->note().shown;
}

void Window::watch_unseen(std::function<void(const render::Rgba32Image&)> sink) {
    if (impl_->side.aside()) {
        on_window_thread([&] { watch_unseen(std::move(sink)); });
        return;
    }
    impl_->every = std::move(sink);
}

int Window::renderers_unseen() const {
    int made = 0;
    on_window_thread([&] { made = impl_->renderers; });
    return made;
}

bool Window::paced_by_clock_unseen() const {
    bool clock = false;
    on_window_thread([&] { clock = impl_->even.by_clock(); });
    return clock;
}

int Window::turns_unseen() const {
    int turns = 0;
    on_window_thread([&] { turns = impl_->even.turns(); });
    return turns;
}

void Window::set_screen_name(std::string_view name) {
    impl_->next_screen = name;
}

void Window::note_state() {
    Noted now{.output = output_size(),
              .curve = impl_->curve(),
              .monitor = impl_->monitor_state,
              .unseen = unseen(),
              .in_front = in_front(),
              .shift = shift_held(),
              .shown = impl_->shown.kind != Shown::nothing,
              .pointer_side = system_pointer_side(),
              .density = SDL_GetWindowPixelDensity(impl_->window.get())};
    if (now.output != impl_->noted.output || now.monitor != impl_->noted.monitor) {
        impl_->even.begin_anew();
    }
    if (now.in_front && !impl_->noted.in_front) {
        impl_->even.look_again();
    }
    const std::scoped_lock lock(impl_->noted_mutex);
    impl_->noted = now;
}

// Draws what the textures hold.
void Window::draw_shown() {
    const render::Size out = output_size();
    const Frame f = in_window(impl_->shown, out);
    switch (f.kind) {
        case Shown::nothing:
            break;
        case Shown::black:
            draw_black();
            break;
        case Shown::screen:
            if (impl_->texture) {  // gone with the driver: the next picture brings it back
                draw_frame(f.on);
            }
            break;
        case Shown::film:
        case Shown::scene:
            if (impl_->twins.complete) {
                impl_->watch_frame_time(out);
                draw_film(f.place, out, f.kind == Shown::scene ? &f.on : nullptr, f.light);
            }
            break;
    }
}

// The picture of the loop goes to its texture; false = only a part of it, the last one is still shown.
bool Window::take_next() {
    const HandedOver& from = impl_->handed;
    switch (from.frame.kind) {
        case Shown::screen:
            if (from.fresh || !impl_->texture || impl_->lost) {
                take_frame(from.picture);
            }
            break;
        case Shown::film:
        case Shown::scene:
            if (!send_film(from.picture, impl_->lost ? whole_bands(from.picture.size) : from.changed)) {
                return false;
            }
            break;
        case Shown::nothing:
        case Shown::black:
            break;
    }
    impl_->lost = false;
    if (from.frame.kind == Shown::scene && from.frame.light != impl_->shown.light) {
        OPENMOO2_LOG_TRACE("platform", "'{}' in a fade: {} tenths of its light", from.frame.screen, from.frame.light);
    }
    impl_->shown = from.frame;
    return true;
}

// SDL's "gpu" renderer (the look of an old monitor) says nothing when the graphics card has gone, and a still screen
// sends it nothing that could fail: a few pixels a second find it out. A failure throws, and all is made anew.
void Window::probe_card() {
    const auto now = std::chrono::steady_clock::now();
    if (impl_->renderer_name != "gpu" || now - impl_->probed < std::chrono::seconds{1}) {
        return;
    }
    impl_->probed = now;
    const render::Rgba32Image few{.size = {4, 4}, .bytes = std::vector<std::uint8_t>(64, 0)};
    if (!impl_->probe) {
        impl_->probe.reset(SDL_CreateTexture(impl_->renderer.get(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                             few.size.w, few.size.h));
        if (!impl_->probe) {
            detail::throw_sdl_error("SDL_CreateTexture", "probe");
        }
    }
    upload(impl_->probe.get(), few, "probe");
}

// What cannot wait for the next poll_events(): the graphics driver, and the window's edge while the player drags it
// (the system keeps the program inside its own loop then). SDL calls this from the thread that has the event.
bool Window::Impl::told_at_once(void* window, SDL_Event* event) {
    auto& self = *static_cast<Window*>(window);
    Impl& impl = *self.impl_;
    if (std::this_thread::get_id() != impl.thread || !impl.window) {
        return true;
    }
    const SDL_WindowID id = SDL_GetWindowID(impl.window.get());
    if (event->type == SDL_EVENT_KEY_DOWN && !SDL_TextInputActive(impl.window.get())) {
        impl.text.unwritten = event->key.timestamp;
    }
    if (event->type == SDL_EVENT_RENDER_DEVICE_RESET && event->render.windowID == id) {
        // The driver came back, but every texture is an empty shell now.
        impl.driver_reset = true;
    } else if (event->type == SDL_EVENT_RENDER_DEVICE_LOST && event->render.windowID == id) {
        OPENMOO2_LOG_WARN("platform", "the graphics driver is gone: the next picture takes another renderer");
        impl.driver_lost = true;
    } else if (event->type == SDL_EVENT_WINDOW_EXPOSED && event->window.windowID == id && event->window.data1 == 1 &&
               impl.beside && !impl.drawing) {
        try {
            static_cast<void>(self.show_next(false));
            impl.even.judge_anew();          // the system gives the pace here, not the graphics card
        } catch (const std::exception& e) {  // must not go through the system's own code; the next round meets it again
            OPENMOO2_LOG_WARN("platform", "no picture while the window is dragged: {}", e.what());
        }
    }
    return true;
}

// The window's thread: the next picture, new or once more the last one.
bool Window::show_next(bool full) {
    if (unseen()) {
        if (full) {  // its textures do not get it, so the next one goes to them in any case
            impl_->lost = true;
            impl_->twins.sending = false;
        }
        keep_screen_awake(false);
        impl_->pace.pause();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        return full;
    }
    if (!full && impl_->shown.kind == Shown::nothing) {
        impl_->pace.pause();
        return false;  // no picture yet: this says nothing about the pace
    }
    impl_->drawing = true;
    const Drawing ends{impl_->drawing};
    if (const auto until = impl_->even.not_before(); until > EvenPace::Clock::now()) {
        const auto wait = std::chrono::duration_cast<std::chrono::nanoseconds>(until - EvenPace::Clock::now());
        if (wait.count() > 0) {
            SDL_DelayPrecise(static_cast<Uint64>(wait.count()));
        }
    }
    impl_->pace.ended(ShowPart::before, FramePace::Clock::now());
    try_look_again();
    const Shown kind = impl_->shown.kind;
    bool taken = false;
    show(
        [&] {
            probe_card();
            if (!full && impl_->lost) {  // the textures are gone, the picture still lies in its place
                static_cast<void>(impl_->side.read_again([this] { static_cast<void>(take_next()); }));
            }
            if (full && (!taken || impl_->lost)) {  // lost: a try before has taken it, and everything was made anew
                taken = take_next();
                impl_->pace.ended(ShowPart::send, FramePace::Clock::now());
            }
            draw_shown();
        },
        kind == Shown::film || kind == Shown::black || (kind == Shown::scene && impl_->scene_keeps_awake()));
    const auto now = EvenPace::Clock::now();
    const int turns = impl_->even.turns();
    const bool by_clock = impl_->even.by_clock();
    impl_->even.shown(now);
    if (impl_->even.turns() != turns || impl_->even.by_clock() != by_clock) {
        OPENMOO2_LOG_INFO("platform", "a picture comes with every turn {} of the monitor from now on, by {}",
                          impl_->even.turns(), impl_->even.by_clock() ? "the clock" : "the monitor");
    }
    impl_->pace.ended(ShowPart::show, now);
    if (impl_->shown.kind != Shown::nothing) {
        impl_->log_pace(impl_->pace.shown(impl_->shown.screen, now));
    }
    return taken;
}

void Window::run_beside(const std::function<void()>& loop) {
    impl_->handed = {};
    impl_->shown = {};
    impl_->rounds_to_refresh = 0;
    note_state();
    impl_->loop_window = impl_->noted.output;
    impl_->beside = true;
    impl_->pace.begin(FramePace::Clock::now());
    bool first = true;
    const auto look = [this, &first] {
        // The monitor must get its picture also while everything else on this PC is busy; this thread needs little.
        // Not before the loop's thread is there, which would inherit it on Linux.
        if (std::exchange(first, false) && !SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH)) {
            OPENMOO2_LOG_DEBUG("platform", "the window's thread keeps its priority: {}", SDL_GetError());
        }
        // Not while the loop starts or stops the sound (sound_share.hpp); the next round comes at once.
        if (std::unique_lock free(detail::sound_change(), std::try_to_lock); free) {
            impl_->pumping = &free;
            SDL_PumpEvents();
            impl_->pumping = nullptr;
        }
        if (--impl_->rounds_to_refresh < 0) {  // the window may have moved to another monitor
            impl_->rounds_to_refresh = 100;
            impl_->even.set(impl_->refresh > 0 ? impl_->refresh : refresh_of(impl_->window.get()), impl_->vsync);
            impl_->pace.set_turn(impl_->even.turn());
        }
        turn_pointer();
        note_state();
    };
    bool ran = false;
    const auto after = [this] {
        static_cast<void>(SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_NORMAL));
        impl_->log_pace(impl_->pace.finish());
        impl_->twins.forget();
        impl_->beside = false;
    };
    try {
        ran = impl_->side.run(loop, {.look = look,
                                     .due =
                                         [this] {
                                             // Nothing to show yet: whatever the loop asks for comes first.
                                             return impl_->shown.kind == Shown::nothing
                                                        ? EvenPace::Clock::now() + std::chrono::milliseconds{5}
                                                        : impl_->even.due();
                                         },
                                     .show = [this](bool full) { return show_next(full); }});
    } catch (...) {
        after();
        throw;
    }
    after();
    if (!ran) {
        loop();
    }
}

void Window::set_pointer_picture(const render::Rgba32Image& picture, render::Point hot) {
    if (impl_->side.aside()) {
        on_window_thread([&] { set_pointer_picture(picture, hot); });
        return;
    }
    impl_->play = {};
    show_pointer(picture, hot);
    OPENMOO2_LOG_DEBUG("platform", "pointer picture {}x{}, clicks at {},{}", picture.size.w, picture.size.h, hot.x,
                       hot.y);
}

void Window::set_pointer_film(render::PointerFilmPtr once, std::int32_t side_once, render::PointerFilmPtr then,
                              std::int32_t side_then, std::chrono::milliseconds since) {
    if (impl_->side.aside()) {
        on_window_thread([&] { set_pointer_film(std::move(once), side_once, std::move(then), side_then, since); });
        return;
    }
    if (!then || then->pictures.empty()) {
        set_pointer_picture({}, {});
        return;
    }
    impl_->play = {.once = std::move(once),
                   .then = std::move(then),
                   .side_once = pointer_units(side_once),
                   .side_then = pointer_units(side_then),
                   .begun = std::chrono::steady_clock::now() - since,
                   .seen = {}};
    turn_pointer();
}

// The window's thread, in every round: the next picture of the film when its time has come.
void Window::turn_pointer() {
    auto& play = impl_->play;
    if (!play.then) {
        return;
    }
    const auto since =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - play.begun);
    const render::PointerPicture now = render::pointer_picture(play.once.get(), *play.then, since);
    if (now == play.seen) {
        return;
    }
    play.seen = now;
    try {
        const render::Rgba32Image& dots = now.film->pictures[now.at];
        const std::int32_t side = now.film == play.then.get() ? play.side_then : play.side_once;
        show_pointer(render::pointer_in_size(dots, side),
                     render::pointer_hot_in_size(now.film->hot, dots.size.w, side));
        ++impl_->pointer_pictures;
    } catch (const std::exception& e) {  // no memory for it: the last picture stays
        OPENMOO2_LOG_WARN("platform", "the pointer stands still: {}", e.what());
        play = {};
    }
}

int Window::pointer_pictures_unseen() const {
    int shown = 0;
    on_window_thread([&] { shown = impl_->pointer_pictures; });
    return shown;
}

// Hands a picture to the system as its pointer; an empty one = the system's arrow.
void Window::show_pointer(const render::Rgba32Image& picture, render::Point hot) {
    std::unique_ptr<SDL_Cursor, CursorDeleter> next;
    if (picture.size.w > 0 && picture.size.h > 0) {
        // SDL only reads the pixels and copies them.
        const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> pixels{
            SDL_CreateSurfaceFrom(picture.size.w, picture.size.h, SDL_PIXELFORMAT_RGBA32,
                                  const_cast<std::uint8_t*>(picture.bytes.data()), static_cast<int>(picture.pitch())),
            SDL_DestroySurface};
        next.reset(pixels ? SDL_CreateColorCursor(pixels.get(), hot.x, hot.y) : nullptr);
        if (!next) {  // the arrow of the system stays, the game goes on
            detail::warn_sdl_error("SDL_CreateColorCursor", std::format("{}x{}", picture.size.w, picture.size.h));
        }
    }
    if (!SDL_SetCursor(next ? next.get() : SDL_GetDefaultCursor())) {
        detail::warn_sdl_error("SDL_SetCursor", std::format("{}x{}", picture.size.w, picture.size.h));
    }
    impl_->pointer = std::move(next);  // the one before goes only now, when it is not shown any more
}

void Window::show_wait_pointer(bool on) {
    if (impl_->side.aside()) {
        on_window_thread([&] { show_wait_pointer(on); });
        return;
    }
    if (on && !impl_->wait_pointer) {
        impl_->wait_pointer.reset(SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT));
        if (!impl_->wait_pointer) {
            detail::warn_sdl_error("SDL_CreateSystemCursor", "wait");
            return;
        }
    }
    SDL_Cursor* const usual = impl_->pointer ? impl_->pointer.get() : SDL_GetDefaultCursor();
    if (!SDL_SetCursor(on ? impl_->wait_pointer.get() : usual)) {
        detail::warn_sdl_error("SDL_SetCursor", on ? "wait" : "back");
    }
    OPENMOO2_LOG_DEBUG("platform", "waiting pointer of the system: {}", on);
}

std::int32_t Window::system_pointer_side() const {
    if (impl_->side.aside()) {
        return impl_->note().pointer_side;  // asked in every round of the loop, so it waits for nobody
    }
    const detail::PointerSide chosen = detail::chosen_pointer_side(impl_->window.get());
    if (!chosen.scaled) {
        return chosen.side;
    }
    const float scale = SDL_GetWindowDisplayScale(impl_->window.get());
    const float density = SDL_GetWindowPixelDensity(impl_->window.get());
    const float times = scale > 0.0F && density > 0.0F ? scale / density : 1.0F;
    return static_cast<std::int32_t>(std::lround(static_cast<float>(chosen.side) * times));
}

std::int32_t Window::pointer_units(std::int32_t pixels) const {
    return detail::pointer_units(
        pixels, impl_->side.aside() ? impl_->note().density : SDL_GetWindowPixelDensity(impl_->window.get()));
}

DisplayControl& Window::display() noexcept {
    return *impl_->display;
}

const DisplayControl& Window::display() const noexcept {
    return *impl_->display;
}

}  // namespace openmoo2::platform
