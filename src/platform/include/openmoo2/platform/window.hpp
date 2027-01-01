// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The game window: SDL window + SDL_Renderer + one streaming RGBA texture for the indexed canvas. Presentation as
// computed by render::compute_presentation() (ADR 0004): Classic = whole-number factor, nearest neighbour, centred
// with black bars; Modern = canvas follows the window
// (docs/design/widescreen.md: fill or whole pixel sizes).
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/monitor_settings.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/platform/changed_parts.hpp"
#include "openmoo2/platform/display_control.hpp"
#include "openmoo2/platform/frame_tries.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/pointer_film.hpp"
#include "openmoo2/render/scaling.hpp"

struct SDL_Texture;

namespace openmoo2::platform {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct WindowOptions {
    std::string title = "OpenMOO2";
    // Size in window coordinates. Empty = as remembered, else automatic: the largest multiple of `base_size` that fits
    // into 90% of the monitor's usable area (2x when none is known).
    render::Size size{};
    render::Size base_size = render::kClassicSize;  // what the automatic size is a multiple of (widescreen: 854x480)
    bool resizable = true;
    // Borderless full screen in the monitor's own resolution. Empty = as remembered (display_plan.hpp, plan_start).
    std::optional<bool> fullscreen = false;
    std::optional<DisplayMemory> memory{};  // how the player left the window the last time
    std::string on_monitor{};               // the one to open on, as find_named_monitor reads it; empty = as remembered
    render::Size resolution{};              // of the picture in full screen; empty = as remembered
    bool vsync = true;
    bool key_repeat = false;  // true: held keys produce repeated key_down events (menus, the asset viewer)
    bool hidden = false;      // never shown (test pictures of the look of an old monitor)
    bool unseen = false;      // a test run: the window has the size asked for, also when its screen is smaller (#625)
    double refresh = 0;       // test runs: as on a monitor with so many pictures a second; 0 = what the monitor says
    MonitorValues monitor{};  // the look of an old monitor (#307): asks for the graphics card's renderer
};
// NOLINTEND(readability-redundant-member-init)

// What became of the look of an old monitor (#307).
enum class MonitorState : std::uint8_t {
    off,          // not wanted
    on,           // drawn as wanted
    small,        // drawn, but the window is too small for the scanlines or the colour stripes
    cheap,        // frames were too slow: without colour stripes and curve
    unavailable,  // no graphics card that can do it, or a shader does not load
    failed,       // drawing it failed: off
    too_slow,     // frames were too slow even in the cheap form: off
};

// What the window reports to the program.
enum class EventType : std::uint8_t {
    quit,
    key_down,
    arrow_up,  // an arrow of the keyboard or of its number pad was let go
    text,      // a character for the open text field (Window::take_text), as the system's keyboard makes it
    drop_file,
    resized,
    mouse_move,
    mouse_down,
    mouse_up,
    mouse_wheel,
    mouse_leave,
    focus_lost,         // after its mouse_leave: a mouse button held now may be let go in another window
    sound_device,       // one was plugged in
    sound_device_gone,  // one was pulled out, or its server has ended
    sound_speakers      // one has another number of speakers, or another one has become the default
};

// Modifier bits of Event::modifiers (either side of the keyboard).
inline constexpr std::uint8_t kModShift = 1;
inline constexpr std::uint8_t kModCtrl = 2;
inline constexpr std::uint8_t kModAlt = 4;

struct Event {
    EventType type = EventType::quit;
    // key_down: SDL keycode (keys:: constants; letters and digits are their ASCII code). A key of the number pad comes
    // with the code of the key it stands for (pad_key). text: the character, a Unicode code point.
    std::uint32_t key = 0;
    // key_down: kMod* bits. mouse_down: kModCtrl when Ctrl was down at the press, not when the event is read.
    std::uint8_t modifiers = 0;
    std::uint32_t sign = 0;   // key_down: '<' or '>' when the press writes one of them, else 0
    bool repeat = false;      // key_down, text: the key is held down, this is no new press
    bool pad_extra = false;   // key_down: a key of the number pad the original gets nothing from (PadKey::extra)
    render::Point pos{};      // mouse events: position in window pixels (the same units as output_size())
    std::uint8_t button = 0;  // mouse_down / mouse_up: 1 left, 2 middle, 3 right
    int clicks = 1;           // mouse_down / mouse_up: which click of a row, by the system's double click time
    // mouse_wheel: whole rows scrolled, positive = up (away from the user). 0 while the small steps of a touch pad have
    // not made up a row yet.
    std::int32_t wheel = 0;
    std::int32_t wheel_part = 0;  // what this event alone scrolled, in 120ths of a row
    bool by_system = false;       // quit: the system ends the program (a signal), so nobody can answer a question
    std::string file{};           // drop_file: a copy of the path, in UTF-8
};

// SDL's codes of the keys the program names.
namespace keys {
inline constexpr std::uint32_t backspace = 0x08;
inline constexpr std::uint32_t tab = 0x09;
inline constexpr std::uint32_t enter = 0x0D;
inline constexpr std::uint32_t escape = 0x1B;
inline constexpr std::uint32_t space = 0x20;
inline constexpr std::uint32_t del = 0x7F;
inline constexpr std::uint32_t f1 = 0x4000003A;  // F1..F12 are consecutive
inline constexpr std::uint32_t f11 = 0x40000044;
inline constexpr std::uint32_t f12 = 0x40000045;
inline constexpr std::uint32_t home = 0x4000004A;
inline constexpr std::uint32_t page_up = 0x4000004B;
inline constexpr std::uint32_t end = 0x4000004D;
inline constexpr std::uint32_t page_down = 0x4000004E;
inline constexpr std::uint32_t right = 0x4000004F;
inline constexpr std::uint32_t left = 0x40000050;
inline constexpr std::uint32_t down = 0x40000051;
inline constexpr std::uint32_t up = 0x40000052;
inline constexpr std::uint32_t keypad_minus = 0x40000056;
inline constexpr std::uint32_t keypad_plus = 0x40000057;
// The other keys of the number pad as SDL names them; pad_key() turns them into those above. 1 to 9 are consecutive.
inline constexpr std::uint32_t keypad_divide = 0x40000054;
inline constexpr std::uint32_t keypad_multiply = 0x40000055;
inline constexpr std::uint32_t keypad_enter = 0x40000058;
inline constexpr std::uint32_t keypad_1 = 0x40000059;
inline constexpr std::uint32_t keypad_0 = 0x40000062;
inline constexpr std::uint32_t keypad_point = 0x40000063;
}  // namespace keys

// What a key of the number pad stands for (#810).
struct PadKey {
    std::uint32_t key = 0;
    // The original does nothing with it (docs/re/input-fields.md "The number pad"): /, and with Num Lock off the
    // cursor keys as well as 5 and 0, which are no key then.
    bool extra = false;
};
// Digits and the point while Num Lock is on, else the cursor keys; Shift turns Num Lock round, as the PC's BIOS does.
// Enter, / and * do not care. Plus, minus and every key that is not on the pad stay as they are.
[[nodiscard]] PadKey pad_key(std::uint32_t key, bool num_lock, bool shift) noexcept;

// "<" and ">" are keys of the original, and every keyboard has them in another place: the sign a press writes, 0 for
// every other press. `written`: what the system's layout makes of the key and Shift, 0 = unknown.
[[nodiscard]] std::uint32_t written_sign(std::uint32_t key, std::uint32_t written, bool shift) noexcept;

// The game's window: shows the picture and reports input.
class Window {
public:
    // Throws PlatformError. Needs a live Platform.
    explicit Window(const WindowOptions& options);
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    Window(Window&&) = delete;
    Window& operator=(Window&&) = delete;
    ~Window();

    // While a text field is open: characters come as EventType::text, in the system's keyboard language, and the keys
    // that write them no longer as key_down, so no press counts twice (#874). Everything else stays a key.
    void take_text(bool on);
    // The text other programs have copied, at most `most` bytes of UTF-8 ("" when there is none), and text for them.
    // Without a window that is seen (tests) SDL keeps it for itself and the player's own stays.
    [[nodiscard]] std::string copied_text(std::size_t most) const;
    void copy_text(const std::string& utf8);

    // All events queued since the last call: quit, key presses, resizes, mouse motion and buttons (window pixels). F11
    // and Alt+Enter switch full screen here and are not reported, so no screen sees them.
    // Only the Remake asks for paths of files dropped on the window.
    [[nodiscard]] std::vector<Event> poll_events(bool take_files = false);

    // While the program works on something longer: tells the system that it lives. What the player does meanwhile waits
    // for the next poll_events(); only the end of the Windows session is told at once (on_session_end).
    void answer_system();

    // Whether a Shift key is held down now, while this window gets the keys.
    [[nodiscard]] bool shift_held() const noexcept;

    // Whether the player is in this window: it gets the keys and is not minimised. A window nobody ever sees
    // (WindowOptions::unseen) has no keys to lose; there only minimise_unseen() counts.
    [[nodiscard]] bool in_front() const noexcept;

    // Another size for a window nobody sees (WindowOptions::unseen), as if the player had dragged its edge.
    void resize_unseen(render::Size size);

    // A press of a key for test runs, as SDL reports one: the next poll_events() has it. `key` is an SDL keycode.
    // A key of the number pad also writes its character into an open text field, as the system does.
    void press_unseen(std::uint32_t key, std::uint8_t modifiers, bool num_lock);
    // A click with the left button for test runs, as SDL reports one, at a pixel of the window: the pointer goes there,
    // the button goes down and up again.
    void click_unseen(render::Point at);
    // A character for test runs, as the system hands it to an open text field; without one nothing happens.
    void type_unseen(std::uint32_t character);
    // For test runs: the next `count` pictures do not reach the graphics card, as after a reset of its driver.
    void fail_uploads_unseen(int count);
    // For test runs: from now on the window counts as minimised, or no longer.
    void minimise_unseen(bool on);

    // Nobody sees the window: minimised, or covered on systems that say so. The caller then works out no picture and
    // calls rest() in its place (#1852); present() and its kin only rest by themselves.
    [[nodiscard]] bool unseen() const noexcept;
    // One round without a picture: a short pause, and the screen may sleep.
    void rest();
    // Whether the system is asked to leave the screen on: while a film or a scene is seen (#1850).
    [[nodiscard]] bool keeps_screen_awake() const;
    // For test runs: as if nobody had touched the keyboard or the mouse for so long.
    void idle_unseen(std::chrono::seconds by);

    // Size of the window's drawing area in pixels (high-DPI aware).
    [[nodiscard]] render::Size output_size() const;
    // Presentation of the current output size under these scaling rules; with `resolution` as on a screen of that size,
    // enlarged (render::present_at).
    [[nodiscard]] render::Presentation layout(const render::ScalingSettings& settings,
                                              render::Size resolution = {}) const;

    // Uploads the canvas through the palette and draws it at presentation.dest. The canvas must have the size
    // presentation.logical. When the graphics driver was reset, the textures or the renderer are made anew first
    // (frame_tries.hpp). Throws PlatformError when that does not help either.
    void present(const render::Framebuffer8& canvas, const formats::Palette& palette,
                 const render::Presentation& presentation);
    // The same for a finished RGBA picture of the size presentation.logical.
    void present(const render::Rgba32Image& picture, const render::Presentation& presentation);
    // A film (#520): `picture` (null = only black) stretched smoothly to `place`, in window pixels, black around it. A
    // picture that is not `fresh` is the one of the last call and is not uploaded again. The look of an old monitor
    // covers the whole window as one screen, with the lines and the curve the main menu has.
    void present_film(const render::Rgba32Image* picture, render::Rect place, bool fresh);
    // A scene with the window's own pixels at `place`, for the screen that `on` lays into the window. The look of an
    // old monitor covers that screen, as in present(), so window_to_logical(on, ...) finds what is seen there. `light`:
    // tenths of the picture's light, for a fade that changes nothing else (render::dim).
    void present_scene(const render::Rgba32Image& picture, render::Rect place, bool fresh,
                       const render::Presentation& on, std::int32_t light = 10);

    // Full screen, monitor, place and size, and what to remember of them.
    [[nodiscard]] DisplayControl& display() noexcept;
    [[nodiscard]] const DisplayControl& display() const noexcept;
    // Whether present() waits for the screen, from now on.
    void set_vsync(bool on);
    // The look of an old monitor (#307) on the finished picture, from the next present() on. It needs SDL's "gpu"
    // renderer: the renderer is changed when needed; where that is not possible the plain picture stays and
    // monitor_state() says why. layout() hands the curve on, so the mouse maps to what is seen.
    void set_monitor_look(const MonitorValues& values);
    [[nodiscard]] MonitorState monitor_state() const noexcept;
    // The next picture that goes to the screen, with the look, is handed to `sink` on the window's thread; one without
    // a size when it cannot be read. The system's pointer is not in it.
    void grab_next_frame(std::function<void(const render::Rgba32Image&)> sink);
    // The same for every picture from now on; an empty `sink` ends it.
    void watch_unseen(std::function<void(const render::Rgba32Image&)> sink);
    // For test runs: how many renderers were made so far, whether the clock keeps the pace, and with every how many
    // turns of the monitor a picture comes (even_pace.hpp).
    [[nodiscard]] int renderers_unseen() const;
    [[nodiscard]] bool paced_by_clock_unseen() const;
    [[nodiscard]] int turns_unseen() const;
    // And how many pictures of a pointer film it has shown.
    [[nodiscard]] int pointer_pictures_unseen() const;
    // Windows signs out or shuts down (session_end.hpp): `ended` runs inside poll_events(), beside a loop on the loop's
    // thread, at its next wait for the window (side_loop.hpp). The program may be gone right after it.
    void on_session_end(std::function<void()> ended);
    // Shows or hides the system mouse pointer over the window (hidden while the game draws the original's own pointer).
    void set_system_pointer_visible(bool visible);
    // A picture of our own in place of the system's arrow (#2425); the system moves it as its own, without delay.
    // `hot`: the pixel that clicks. An empty picture = the system's arrow again, which SDL gives in one size only.
    void set_pointer_picture(const render::Rgba32Image& picture, render::Point hot);
    // The same with pictures that may move (#2440): `once` from its first to its last (null = nothing before), then
    // `then` over and over, `since` = how long ago they began. The window's own thread changes them when their time has
    // come, also while the loop beside it is busy. `side_once` and `side_then`: of the square in pixels of the window.
    void set_pointer_film(render::PointerFilmPtr once, std::int32_t side_once, render::PointerFilmPtr then,
                          std::int32_t side_then, std::chrono::milliseconds since);
    // The system's own pointer for "please wait" in place of the arrow or of our picture, and back (#2506). Where the
    // system has none the pointer stays what it is.
    void show_wait_pointer(bool on);
    // The side of the square the system's arrow has on this window's monitor, in the pixels such a picture counts in.
    [[nodiscard]] std::int32_t system_pointer_side() const;
    // So many pixels of the window in those units: fewer on a screen with several real pixels for each (Wayland,
    // macOS).
    [[nodiscard]] std::int32_t pointer_units(std::int32_t pixels) const;
    [[nodiscard]] const std::string& renderer_name() const noexcept;
    // The SDL_Window for the file dialogs (opaque to everybody else).
    [[nodiscard]] void* native_handle() const noexcept;

    // Runs `loop` on a thread of its own until it ends (side_loop.hpp, #2408). Meanwhile the calling thread, the
    // window's, shows the last picture handed over by present() and its kin at an even pace. The loop may use this
    // object as before; nobody else may. What the loop throws is thrown here. Without a thread for it the loop runs
    // here and shows its pictures itself.
    void run_beside(const std::function<void()>& loop);
    // For that loop: nothing has changed, so it waits until the last picture has been shown again.
    void await_picture();
    // Whether a picture has gone to the screen (one that was handed over may still wait).
    [[nodiscard]] bool has_shown() const noexcept;
    // The name of the screen the next picture is of, for the log.
    void set_screen_name(std::string_view name);
    // Does something that only the window's thread may do, wherever it is called.
    void on_window_thread(const std::function<void()>& work) const;

private:
    // The window's thread beside the loop: what it notes for the loop, and the next picture.
    void note_state();
    void turn_pointer();
    void show_pointer(const render::Rgba32Image& picture, render::Point hot);
    bool show_next(bool full);
    bool take_next();
    void probe_card();
    void draw_shown();
    // The uploaded picture enlarged by the next whole number; null when the renderer cannot do it.
    SDL_Texture* enlarge(const render::Presentation& presentation);
    // Draws a texture at presentation.dest over the cleared window, with the look of an old monitor if it is on.
    void draw_picture(SDL_Texture* source, const render::Presentation& presentation);
    // Hands the finished window to the waiting test picture and shows it.
    void finish_frame();
    void draw_tone();  // of the old monitor look (#3008)
    // The film drawn into a picture of the monitor's size, for the look of an old monitor; null when that fails.
    // `to_edge`: what the film leaves free shows it too, stretched, instead of black.
    SDL_Texture* film_on_monitor(render::Rect place, render::Size monitor, bool to_edge);
    void create_renderer(bool graphics_card);
    // Loads the look of an old monitor for the renderer; false = not possible here, monitor_state() says so.
    bool load_monitor_look();
    // Draws the wanted look in full from now on, whatever was left out before.
    void start_monitor_look();
    // The same when the look was reduced for a slow card and the window has become smaller since.
    void try_look_again();
    // Every texture is made anew at its next use.
    void forget_textures() noexcept;
    // The textures, or everything that draws, made anew after a frame that failed.
    void renew(Renewal what);
    // Draws a frame, with what is made anew in between when it fails. `moving`: a film or a scene, so the screen stays
    // on.
    void show(const std::function<void()>& draw, bool moving);
    // A picture to its texture, and the texture to the window.
    void take_frame(const render::Rgba32Image& picture);
    void draw_frame(const render::Presentation& presentation);
    // Hands a picture to its texture. Throws PlatformError.
    // `part` = only this of it; null = all.
    void upload(SDL_Texture* texture, const render::Rgba32Image& picture, const char* what,
                const render::Rect* part = nullptr);
    // The same for a film or a scene. `on`: the screen a scene stands for; null = a film, for which the whole window
    // is the monitor.
    void take_film(const render::Rgba32Image& picture, bool fresh);
    [[nodiscard]] bool send_film(const render::Rgba32Image& picture, const Bands& changed);
    [[nodiscard]] SDL_Texture* new_film_texture(render::Size size) const;
    void draw_film(render::Rect place, render::Size out, const render::Presentation* on, std::int32_t light = 10);
    void draw_black();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace openmoo2::platform
