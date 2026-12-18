// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// One game screen (galaxy map, colony screen, a popup ...): the pattern every M3+ screen follows
// (docs/design/ui-screens.md). A screen reads the game through a player view and its own presentation state, draws
// itself at the original's 640x480 coordinates and answers input with a Transition; it never changes the simulation
// directly (later: player actions become simulation commands, ADR 0005).
#include <cstdint>
#include <memory>
#include <string_view>

#include "openmoo2/ui/input.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

class Screen;

// What the screen stack does after a screen handled an event. Applied after the handler has returned, so a screen is
// never destroyed while one of its own functions runs.
struct Transition {
    enum class Kind : std::uint8_t {
        stay,     // nothing changes
        push,     // `next` opens on top (a popup or a sub-screen); the current screen stays below
        pop,      // the current screen closes; the one below gets input again (an empty stack ends the program)
        replace,  // the current screen closes and `next` takes its place
        quit,     // leave the program
    };
    Kind kind = Kind::stay;
    std::unique_ptr<Screen> next{};
    // The picture fades to black before the transition happens / fades in from black after it (the original does this
    // between some of the new-game screens; ScreenStack::fade_level, docs/re/new-game.md "Fades").
    bool fade_out = false;
    bool fade_in = false;
    [[nodiscard]] Transition&& fading(bool out, bool in) && {
        fade_out = out;
        fade_in = in;
        return std::move(*this);
    }

    [[nodiscard]] static Transition stay() { return {}; }
    [[nodiscard]] static Transition push(std::unique_ptr<Screen> screen) { return {Kind::push, std::move(screen)}; }
    [[nodiscard]] static Transition pop() { return {Kind::pop, nullptr}; }
    [[nodiscard]] static Transition replace(std::unique_ptr<Screen> screen) {
        return {Kind::replace, std::move(screen)};
    }
    [[nodiscard]] static Transition quit() { return {Kind::quit, nullptr}; }
};

// The sound of a left click (docs/re/game-audio.md): the original plays one sound for a plain field and another one for
// a button, and none where nothing can be clicked.
enum class ClickSound : std::uint8_t { none, field, button };

class Screen {
public:
    Screen() = default;
    Screen(const Screen&) = delete;
    Screen& operator=(const Screen&) = delete;
    Screen(Screen&&) = delete;
    Screen& operator=(Screen&&) = delete;
    virtual ~Screen() = default;

    // For logs and crash breadcrumbs, e.g. "galaxy-map".
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;
    // An opaque screen paints every pixel of the surface, so the screens below it are not drawn. Popups return false.
    [[nodiscard]] virtual bool opaque() const noexcept { return true; }
    // One input event; only the top screen gets input.
    virtual Transition handle(const InputEvent& event) = 0;
    // One step of the screen clock (ScreenStack::kTicksPerSecond); only the top screen ticks. A screen that ends by
    // itself (a video that has played to the end) answers with a transition.
    virtual Transition tick() { return Transition::stay(); }
    // The theme number of the screen's music (#206): the diplomacy screen answers with the other empire's music theme
    // (1..16, audio::MusicCue::diplomacy); 0 = none.
    [[nodiscard]] virtual int music_theme() const noexcept { return 0; }
    // False for screens that keep their own time (a video): the animation speed setting does not scale their clock.
    [[nodiscard]] virtual bool scales_with_animation_speed() const noexcept { return true; }
    // The pointer cursor number (ui/pointer.hpp: 1..20, kPointerNone = none) at a screen pixel. The original's screens
    // register regions with a cursor number each (the last matching region wins); the default is the normal pointer.
    [[nodiscard]] virtual int pointer_cursor(render::Point /*at*/) const noexcept { return kPointerNormal; }
    // The sound of a left click at a screen pixel; the app plays it when the mouse button goes down.
    [[nodiscard]] virtual ClickSound click_sound(render::Point /*at*/) const { return ClickSound::field; }
    // Draws the screen at the original's coordinates. Must not fail: everything it needs is loaded before the screen
    // is created (a factory returns Expected).
    virtual void draw(Surface& surface) = 0;
};

}  // namespace openmoo2::ui
