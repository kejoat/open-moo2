// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// One game screen (galaxy map, colony screen, a popup ...): the pattern every M3+ screen follows
// (docs/design/ui-screens.md). A screen reads the game through a player view and its own presentation state, draws
// itself at the original's 640x480 coordinates and answers input with a Transition; it never changes the simulation
// directly (later: player actions become simulation commands, ADR 0005).
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/scaling.hpp"
#include "openmoo2/ui/box_scale.hpp"
#include "openmoo2/ui/field_mark.hpp"
#include "openmoo2/ui/frame_rows.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/input.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

class FrameSides;
struct GuideAsk;
struct GuideAnswer;
struct MapLayout;
struct TextTools;

class Screen;

// Where the 640 column frame of a screen that is not wide starts on a canvas of `canvas_width` columns: centred, moved
// by `shift`, never past the borders (docs/design/widescreen.md).
[[nodiscard]] std::int32_t frame_left(std::int32_t canvas_width, std::int32_t shift) noexcept;
// The same for the rows: where its 480 rows start on a canvas of `canvas_height` rows (docs/design/tall-screens.md).
[[nodiscard]] std::int32_t frame_top(std::int32_t canvas_height, std::int32_t shift) noexcept;

// What the screen stack does after a screen handled an event. Applied after the handler has returned, so a screen is
// never destroyed while one of its own functions runs.
// What a box over another screen does with a click or key that is not its own.
enum class BoxPass : std::uint8_t {
    none,   // the event is not for the screen below
    close,  // this box closes, then the screen below gets the event
    hide,   // the box stays: what the screen below opens comes on top and hides it until that closes
    aside,  // the same, but the box comes back as it was (no call of uncovered)
    keep,   // the same as aside, but the box stays visible
};

// What a screen asks its stack to do after an input or a tick.
struct Transition {
    // What a screen asks the stack to do.
    enum class Kind : std::uint8_t {
        stay,     // nothing changes
        push,     // `next` opens on top (a popup or a sub-screen); the current screen stays below
        pop,      // the current screen closes; the one below gets input again (an empty stack ends the program)
        replace,  // the current screen closes and `next` takes its place
        restart,  // every open screen closes and `next` becomes the only one (another game, the main menu)
        renew,    // the current screen stays and goes on with another scene (Screen::renewed), after a fade-out
        below,    // the screen below gets `event` (a click beside this box); see `pass`
        quit,     // leave the program
    };
    Kind kind = Kind::stay;
    std::unique_ptr<Screen> next{};
    std::unique_ptr<Screen> above{};  // restart only: a screen that opens over `next` at once
    InputEvent event{};               // below only: the event, positions in the pixels of the screen that passes it on
    BoxPass pass = BoxPass::none;     // below only: what becomes of this screen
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
    [[nodiscard]] static Transition restart(std::unique_ptr<Screen> screen, std::unique_ptr<Screen> over = nullptr) {
        return {Kind::restart, std::move(screen), std::move(over)};
    }
    [[nodiscard]] static Transition renew() { return {Kind::renew, nullptr}; }
    [[nodiscard]] static Transition quit() { return {Kind::quit, nullptr}; }
    [[nodiscard]] static Transition below(const InputEvent& event, BoxPass pass) {
        Transition t{Kind::below, nullptr};
        t.event = event;
        t.pass = pass;
        return t;
    }
};

// What a screen does while others lie over it (Screen::goes_on_covered).
struct Covered {
    Transition next{};    // push: right above it, below the others; replace: in its own place; restart: everything goes
    bool closes = false;  // the screens above it go first, whoever opened them
};

// The picture of a film that fills the window (#520): the app shows it with the window's own pixels instead of the
// canvas.
struct FilmFrame {
    render::Size size{};
    std::span<const std::uint8_t> pixels{};  // size.w * size.h indices; empty = the window is black
    const formats::Palette* palette = nullptr;
    std::uint64_t number = 0;  // another one for every other picture of the same screen
};

// Where the 640x480 picture of a scene stands on the pixels that are painted for it (#904).
struct SceneFrame {
    render::Size area{};  // the painted pixels; empty = nothing is painted, the screen draws everything itself
    double left = 0;      // the left and top edge of the 640x480 picture on them
    double top = 0;
    double scale = 1;  // painted pixels per pixel of the screen
    friend bool operator==(const SceneFrame&, const SceneFrame&) = default;
};

// A scene in true colours (Remake): what lies under the texts of a screen, painted with the window's own pixels.
struct TrueScene {
    const render::Rgba32Image* picture = nullptr;  // as large as SceneFrame::area; null = none
    std::uint64_t number = 0;                      // another one for every other picture of the same screen
    // Two colours of the screen no text of it uses, a dark and a light one: draw() leaves one of them where the scene
    // is to be seen (Screen::set_scene_hole).
    std::array<std::uint8_t, 2> holes{};
};

// A screen that wants dots of a size of its own (Remake, the campaign editor's console, #1726): the smallest canvas it
// likes, and how many steps finer (or, below 0, larger) than that the player has asked for on it.
struct OwnSize {
    render::Size least{};
    std::int32_t finer = 0;
    friend bool operator==(const OwnSize&, const OwnSize&) = default;
};

// The sound of a left click (docs/re/game-audio.md): the original plays one sound for a plain field and another one for
// a button, and none where nothing can be clicked.
enum class ClickSound : std::uint8_t { none, field, button };

// Whether the screen with this name plays a film, a large one or the small one of an event: no window of the program
// opens over it.
[[nodiscard]] constexpr bool is_film(std::string_view screen_name) noexcept {
    return screen_name == "video" || screen_name == "event-clip";
}

// A button of the original with a pressed picture (docs/re/input-fields.md): while the left mouse button is held on
// `field` the screen stack draws `picture` at `at`, and the click counts when the mouse button is let go. Coordinates
// as in Screen::handle(). Without a picture (none in the player's data) only the way of clicking changes.
struct HeldButton {
    render::Rect field{};
    const render::Sprite* picture = nullptr;
    render::Point at{};
    const render::Sprite* other = nullptr;  // drawn first (held_choice)
    render::Point other_at{};
    // One of a group: once held it stays the chosen one, off it too, and counts when the button is let go beside all.
    bool stays = false;
    // The screen follows the mouse button itself here (a drawn button of its own, the track of a bar): the press is
    // passed on to it, and a button further down the list is not looked for.
    bool own = false;
    // While it is held the screen is not told where the pointer goes: what it shows under the pointer stands still.
    bool still = false;
    // The pictures and their places have the dots of the boxes over this screen (Screen::box_scale, #454), the field
    // has the screen's own.
    bool on_boxes = false;
};
// A screen that a click anywhere takes on: one field over everything, whatever the canvas and the frame's place.
[[nodiscard]] inline HeldButton held_everywhere() {
    constexpr std::int32_t kFar = 10'000;
    return HeldButton{.field = {-kFar, -kFar, 2 * kFar, 2 * kFar}};
}
// What a press means to a screen in Classic (docs/re/input-fields.md "How a click works", #2437).
enum class PressUse : std::uint8_t {
    waits,    // a click: it counts when the button is let go, for what lies under the pointer then
    own,      // the screen follows the button itself, from the press on
    follows,  // a bar: it follows the held button, wherever that went down
};
// A list of the remake: a row counts where the button is let go. The row of drawn buttons and the bars' tracks (`own`)
// see the press themselves.
template <class Buttons, class... Scrollers>
[[nodiscard]] std::vector<HeldButton> held_list(const Buttons& buttons, const Scrollers&... scrollers) {
    std::vector<HeldButton> out;
    for (std::size_t i = 0; i < buttons.count(); ++i) {
        out.push_back({.field = buttons.rect(i), .own = true});
    }
    (out.push_back({.field = scrollers.track(), .own = true}), ...);
    out.push_back(held_everywhere());
    return out;
}
// A button whose field is its picture's place (no field without a picture).
[[nodiscard]] inline HeldButton held_button(const std::shared_ptr<const render::Sprite>& pressed, render::Point at) {
    return pressed
               ? HeldButton{.field = {at.x, at.y, pressed->size.w, pressed->size.h}, .picture = pressed.get(), .at = at}
               : HeldButton{};
}
// One of a group of which one is chosen: while it is held the chosen one, `other` at `other_at`, is drawn released.
[[nodiscard]] inline HeldButton held_choice(const std::shared_ptr<const render::Sprite>& pressed, render::Point at,
                                            const std::shared_ptr<const render::Sprite>& other,
                                            render::Point other_at) {
    HeldButton out = held_button(pressed, at);
    out.other = other.get();
    out.other_at = other_at;
    out.stays = true;
    return out;
}

// One screen of the program: takes input, draws itself, may hold buttons and help areas.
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
    // True while keys write text (a name, a search): the log then tells no character of them (#442).
    [[nodiscard]] virtual bool takes_text() const noexcept { return false; }
    // Its text is the Remake's own (UTF-8, text_edit.hpp), so umlauts go in as they are; else it is a name of the game
    // in the codes of its fonts.
    [[nodiscard]] virtual bool takes_umlauts() const noexcept { return false; }
    // Shift + Enter begins a new line of the text that is typed: a sign like any other then, no press of a button.
    [[nodiscard]] virtual bool takes_lines() const noexcept { return false; }
    // By the screen stack before each input: what the fields of the Remake work with (text_edit.hpp); null in Classic,
    // where names are typed as in the original.
    void set_text_tools(const TextTools* tools) noexcept { text_tools_ = tools; }
    // By the screen stack before each input: whether the Remake's rules for the mouse hold (off in Classic, and for a
    // screen that is asked directly).
    // A screen that holds another one gives it on.
    virtual void set_remake_input(bool on) noexcept { remake_input_ = on; }
    [[nodiscard]] bool remake_input() const noexcept { return remake_input_; }
    // It wants every small step of a touch pad (InputEvent::wheel_part), also those that make no whole row (`wheel` 0).
    [[nodiscard]] virtual bool takes_wheel_parts() const noexcept { return false; }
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
    // Which point of the original's picture with this number clicks here, right and down from its corner.
    [[nodiscard]] virtual std::int32_t pointer_hot(int /*number*/) const noexcept { return 0; }
    // By the screen stack: the size of the pointer in percent (Remake, #2425), for a screen that draws one itself.
    void set_pointer_size(int percent) noexcept { pointer_size_ = percent; }
    // By the screen stack: the system draws the pointer (the Remake's default) and not one of the original's pictures.
    void set_system_pointer(bool on) {
        if (on != system_pointer_) {
            system_pointer_ = on;
            pointer_changed();
        }
    }
    // Whether the original's pointer pictures have the dots of this screen, also where boxes have larger ones (#454):
    // in a battle they are as large as its cells and their middle counts.
    [[nodiscard]] virtual bool pointer_in_own_dots() const noexcept { return false; }
    // By the screen stack, before the first step of a new screen (after its fade): where the mouse stands, also when it
    // has not moved since the click that opened the screen. For a screen that shows at once what is under the pointer.
    virtual void first_look(render::Point /*pointer*/) {}
    // The same when everything that lay over this screen is gone, before its next step.
    virtual void look_back(render::Point /*pointer*/) {}
    // The pointer is no longer over the window; the next mouse event brings it back. A screen that does something for
    // as long as the pointer stays at a place (the battle scrolls at its edge) stops then.
    virtual void pointer_left() {}
    // Sound is possible again: a film that plays without it takes it up.
    virtual void sound_device_came() {}
    // Remake: Assets gives other pictures now (a mod was switched, #2945). A screen that can load its own again does;
    // every other one has the new ones when it opens the next time.
    virtual void pictures_changed() {}
    // The sound of a left click at a screen pixel; when it is heard: app/click_sounds.hpp.
    [[nodiscard]] virtual ClickSound click_sound(render::Point /*at*/) const { return ClickSound::field; }
    // Classic: the sound of a key that presses a field here (key_sounds.cpp).
    [[nodiscard]] virtual ClickSound key_sound(const InputEvent& event) const;
    // What a key does in the original where the remake's own use of it is a convenience (Classic,
    // ScreenStack::set_original_keys, docs/re/input-fields.md): Enter clicks at the pointer on every screen of the
    // original, and a question has no key but its letters.
    enum class KeyUse : std::uint8_t { own, click, nothing };
    [[nodiscard]] virtual KeyUse original_key_use(const InputEvent& /*key*/) const { return KeyUse::own; }
    // The same for a box that is one field over the whole screen with the key Escape: letters do nothing (#1397).
    // `functions`: F1 to F10 close it, too. In the original they give the open screen a value that is no field, so what
    // waits for anything goes on; that was tried window by window (docs/re/input-fields.md, #1560).
    [[nodiscard]] static KeyUse one_field_key(const InputEvent& key, bool functions = false) noexcept {
        const bool own = key.key == Key::escape || (functions && key.key == Key::function);
        return key.key == Key::enter ? KeyUse::click : own ? KeyUse::own : KeyUse::nothing;
    }
    // The same for a screen of the original whose fields have these keys (small letters, digits, signs): no other key
    // reaches it, neither the cursor and page keys nor Tab or a letter of the Remake's. `functions`: F1 to F10.
    [[nodiscard]] static KeyUse original_letters(const InputEvent& key, std::string_view letters, bool escape = true,
                                                 KeyUse functions = KeyUse::own) noexcept {
        switch (key.key) {
            case Key::enter:
                return KeyUse::click;
            case Key::escape:
                return escape ? KeyUse::own : KeyUse::nothing;
            case Key::character:
                return letters.find(key.character >= 'A' && key.character <= 'Z'
                                        ? static_cast<char>(key.character - 'A' + 'a')
                                        : key.character) != std::string_view::npos
                           ? KeyUse::own
                           : KeyUse::nothing;
            case Key::function:
                return functions;
            default:
                return KeyUse::nothing;
        }
    }
    // A message that the screen shows as a part of its own picture and that any click closes: draws it once more, onto
    // a picture of 640x480 in the middle; empty = none is open. The stack lays it enlarged over the one the screen has
    // drawn, with the switch "Larger boxes" (#1603).
    [[nodiscard]] virtual std::function<void(Surface&)> inner_box() const { return {}; }
    // The buttons that can be pressed now. The stack holds a click on one back until the mouse button is let go:
    // handle() gets the press and the release then. The first one that has the point wins. Screens that follow the
    // mouse button themselves have none here.
    [[nodiscard]] virtual std::vector<HeldButton> held_buttons() const { return {}; }
    // The places the keyboard can go to and press now (Remake, docs/design/play-without-mouse.md). The stack takes
    // the arrows, Tab, Enter and Space for them; a screen without places gets every key itself.
    [[nodiscard]] virtual MarkFields mark_fields() const { return {}; }
    // Which of its pages a window shows: a question inside it, the next scene, another list. Another number tells the
    // stack that Enter would do something else now, so it rests first (docs/design/play-without-mouse.md). Not needed
    // where mark_fields() or takes_text() changes with the page.
    [[nodiscard]] virtual std::int64_t shown_page() const { return 0; }
    // For a window without places: the line that Space or Enter changes step by step. While it stays the same, the same
    // key counts again at once; none (the default) = the window does not say, and every second press has to wait.
    [[nodiscard]] virtual std::optional<std::size_t> stepped_line() const { return std::nullopt; }
    // Enter only reads on here and decides nothing (news, a notice): whoever taps steadily gets a page per rest time,
    // where another window waits until the tapping has stopped.
    [[nodiscard]] virtual bool reads_on() const noexcept { return false; }
    // By the screen stack: the place the mark stood on last; it is there again when a box over this screen has
    // closed.
    [[nodiscard]] std::optional<std::size_t> marked() const noexcept { return marked_; }
    [[nodiscard]] std::optional<std::int64_t> marked_name() const noexcept { return marked_name_; }
    // Counts the calls of forget_mark(): the same place stands for something else after each.
    [[nodiscard]] std::uint32_t marks_forgotten() const noexcept { return marks_forgotten_; }
    // Where it lay then: is what it stood on gone, the line of a list nearest to it takes its place.
    [[nodiscard]] const std::optional<render::Rect>& marked_rect() const noexcept { return marked_rect_; }
    void set_marked(std::size_t place, std::optional<std::int64_t> name = {},
                    std::optional<render::Rect> rect = {}) noexcept {
        marked_ = place;
        marked_name_ = name;
        marked_rect_ = rect;
    }
    // The place in each area where the mark stood last (MarkFields::areas): Tab comes back to it.
    void note_area(std::size_t area, std::int64_t name) {
        area_marks_.resize(std::max(area_marks_.size(), area + 1));
        area_marks_[area] = name;
    }
    [[nodiscard]] std::optional<std::int64_t> area_mark(std::size_t area) const {
        return area < area_marks_.size() ? area_marks_[area] : std::nullopt;
    }
    // An arrow in a window whose places are no rows and columns (the stars of the map): the window moves the mark
    // itself with set_marked and says so.
    virtual bool walk_mark(MarkStep /*step*/) { return false; }
    // Page Up, Page Down, Home and End in a window with MarkFields::jumps: it moves the mark itself, as in walk_mark().
    virtual bool jump_mark(Key /*to*/) { return false; }
    // An arrow that is held goes on now (ScreenStack::hold_key): only where that costs nothing.
    [[nodiscard]] virtual bool walks_on() const { return false; }
    // A list longer than its window (MarkFields::list): moves it by `lines`, down when positive, and says by how many
    // it has moved; 0 at its end.
    virtual std::int32_t scroll_list(std::int32_t /*lines*/) { return 0; }
    // Scrolls until the entry with this name is in sight; false when the list does not have it.
    virtual bool show_entry(std::int64_t /*name*/) { return false; }
    // For a window without places whose keys light something (the main menu): a point of it, which Shift + Enter
    // explains as a right click there does. None = nothing is lit.
    [[nodiscard]] virtual std::optional<render::Point> lit_point() const { return std::nullopt; }
    // Whether the list has got another order since the last question (list_sorted).
    [[nodiscard]] bool take_sorted() noexcept { return std::exchange(sorted_, false); }
    // Whether the window has forgotten what it shows for the marked place since the last question (tell_mark_again).
    [[nodiscard]] bool take_tell_again() noexcept { return std::exchange(tell_again_, false); }
    // Where a right click explains a place whose middle is `at`: on a leader only his portrait does.
    [[nodiscard]] virtual render::Point explained_at(render::Point at) const { return at; }
    // A button that opens nothing but lets time pass lies here (the map's TURN, under the RETURN of the screens): in
    // the Remake a second click right after a screen closed does not reach it (ScreenStack).
    [[nodiscard]] virtual bool ends_turn_at(render::Point /*at*/) const { return false; }
    // Something goes on by itself here, and any press stops it: also one that comes while the program works.
    [[nodiscard]] virtual bool stops_at_any_press() const { return false; }
    // The map: it does not rest after a turn, a player who goes on quickly loses no click (ScreenStack::rest_window).
    [[nodiscard]] virtual bool known_before() const { return stops_at_any_press(); }
    // A right click here leaves the screen in place of explaining something: the guide of a campaign lets no such click
    // through (#1405). Coordinates as in handle().
    [[nodiscard]] virtual bool left_by_right_click(render::Point /*at*/) const { return false; }
    // The press at `press` began a drag of the screen's own (a bar, colonists, the panned map): in the Remake a button
    // under the pointer at its end is not clicked. The original clicks it (docs/re/input-fields.md).
    [[nodiscard]] virtual bool drag_from(render::Point /*press*/) const { return false; }
    // Classic only: what a press at a place that is no field of held_buttons() means. The Remake acts at the press
    // there.
    [[nodiscard]] virtual PressUse press_use(render::Point /*at*/, MouseButton /*button*/) const {
        return PressUse::waits;
    }
    // Classic only: whether the original has a field there. A key pressed while the left button is held waits as long
    // as the pointer is on one. Most windows have a field over the whole screen (docs/re/input-fields.md, #2473).
    [[nodiscard]] virtual bool has_field_at(render::Point /*at*/) const { return true; }
    // For the windows without that field: whether a field of held_buttons() is there.
    [[nodiscard]] bool button_field_at(render::Point at) const {
        return std::ranges::any_of(held_buttons(), [at](const HeldButton& b) { return b.field.contains(at); });
    }
    // Shows only what the program is working on and takes no input: Classic keeps a key for the window after it.
    [[nodiscard]] virtual bool only_works() const { return false; }
    // Network play: it goes on by itself when people at other computers have done something. A box over it would stop
    // them, because only the top screen has a clock, so what the program has to say waits or stands on this screen.
    [[nodiscard]] virtual bool waits_for_others() const { return false; }
    // A step of the clock while other screens lie over it, for people at other computers who must not wait until those
    // are closed (ScreenStack::go_on_covered).
    [[nodiscard]] virtual Covered goes_on_covered() { return {}; }
    // A box over which the screen below goes on moving and sees the pointer outside of the box (the star box and the
    // fleet panel over the galaxy map; under every other box the original's map stands still).
    struct LiveBox {
        render::Rect box{};                 // in the box's own frame
        std::optional<std::size_t> star{};  // the star it belongs to
    };
    [[nodiscard]] virtual std::optional<LiveBox> live_box() const { return std::nullopt; }
    // A place beside the live box that still belongs to it: a strip of the Remake that hangs on it takes the clicks
    // there, not the screen below (#1559). Coordinates as in handle().
    [[nodiscard]] virtual bool takes_beside(render::Point /*at*/) const { return false; }
    // A step of the clock while a live box is open above; `pointer` in canvas pixels, none when it is on the box.
    virtual void tick_below(std::optional<render::Point> /*pointer*/) {}
    // A box that puts its own fields in the place of the map's: the map below then shows no picture of its TURN button,
    // only the frame's (docs/re/galaxy-map.md "With a box open").
    [[nodiscard]] virtual bool disables_map() const noexcept { return false; }
    // A message box: the map below stands still in the one pass that draws its background anew, with its lines under
    // the nebulae (docs/re/galaxy-map.md "Wormhole lines").
    [[nodiscard]] virtual bool renews_map() const noexcept { return false; }
    // A box that is being dragged over the map: the map's background stands still below it, without the picture of the
    // TURN button and with every fleet icon at its first picture (0x84DB2, docs/re/star-system-popup.md "Interaction").
    [[nodiscard]] virtual bool holds_map() const noexcept { return false; }
    // A page that stands in the place of the menu it was opened from, as the original's settings page does (#540): a
    // menu right below that gives its place is not drawn while the page is open. A menu over the whole screen (opaque)
    // is drawn, and leaves its panel out while place_taken().
    [[nodiscard]] virtual bool takes_menu_place() const noexcept { return false; }
    [[nodiscard]] virtual bool gives_place() const noexcept { return false; }
    [[nodiscard]] bool place_taken() const noexcept { return place_taken_; }
    // By the screen stack: the picture fades out. As in the original it stands still then, whatever the click that
    // ended the screen has changed (docs/re/new-game.md "Fades between screens").
    void set_fading_out(bool on) noexcept { fading_out_ = on; }
    [[nodiscard]] bool fading_out() const noexcept { return fading_out_; }
    // By the screen stack: what is right above this screen.
    void set_box_above(const Screen* above) {
        covered_ = above != nullptr;
        place_taken_ = above != nullptr && gives_place() && above->takes_menu_place();
        box_above_ = above != nullptr ? above->live_box() : std::nullopt;
        held_map_ = above != nullptr && above->holds_map();
        disabled_ = above != nullptr && (above->disables_map() || above->after_disabling_ || held_map_);
        renewed_ = above != nullptr && above->renews_map();
    }
    // By the screen stack: this screen takes the place of `closed`. A message that answers a box with its own fields
    // stands over the same picture of the map as that box.
    void follow(const Screen& closed) {
        after_disabling_ = !live_box() && (closed.disables_map() || closed.after_disabling_);
    }
    // What a box does when the screen that hid it (Transition::below) has closed and it is on top again.
    virtual Transition uncovered() { return Transition::stay(); }
    // By the screen stack: a full screen that lay over this one has closed.
    virtual void shown_again() {}
    // By the screen stack: another screen opens above. A mouse button held now is let go up there, so a drag of this
    // screen's own ends here.
    virtual void other_opens() {}
    // By the screen stack: the window has lost the focus, so no button is held any more and none of the presses is a
    // click. Forget them; what was dragged stays where it is. No order, no closing (tests/ui/lost_press_test.cpp).
    virtual void press_lost() {}
    // The question it asks now that a click answers for good, as a number of its own; none = a click costs nothing
    // here. In the Remake the second half of a double click that opened the question is no answer
    // (docs/design/turn-moments.md).
    [[nodiscard]] virtual std::optional<std::int64_t> binding_question() const { return std::nullopt; }
    // By the screen stack after Transition::renew: the fade-out is over, the next scene of the same screen begins.
    virtual void renewed() {}
    // The part of the screen that the guide of a campaign asks for (ui/guide_places.hpp), in the coordinates of
    // handle(). A screen without it leaves the answer as it is.
    virtual void guide_place(const GuideAsk& /*ask*/, GuideAnswer& /*answer*/) const {}
    // The parts of the screen with a help text (ui/help_areas.hpp): a right click on one opens it and the screen does
    // not get the click. Coordinates as in handle().
    [[nodiscard]] virtual ScreenHelp help() const { return {}; }
    // Draws the screen at the original's coordinates. Must not fail: everything it needs is loaded before the screen
    // is created (a factory returns Expected).
    virtual void draw(Surface& surface) = 0;
    // What hangs at the pointer lies over a held button's picture too: drawn once more after it.
    virtual void draw_over_held(Surface& /*surface*/) {}
    // In the place of draw() while nobody sees the window (#1852): for a screen whose tick() waits for its picture.
    virtual void pass_unseen() {}

    // ---- Widescreen (docs/design/widescreen.md) ----
    // A wide screen uses the canvas up to its largest_canvas(): it draws into a surface of canvas_width() columns and
    // canvas_height() rows and gets mouse positions on it. All others draw and get input at the original's 640x480
    // coordinates, wherever their frame is.
    [[nodiscard]] virtual bool wide() const noexcept { return false; }
    // The window shows this screen as high as it is, also where that is no whole number of pixels: a painting without
    // patterns that would suffer (the main menu, the painted scenes). The height comes from the scale, not from rows:
    // its largest_canvas() keeps 480 rows. All others keep whole pixels and get more rows instead.
    [[nodiscard]] virtual bool fills_height() const noexcept { return false; }
    // The largest canvas a wide screen (or one with sides()) can fill, at least 640x480. On a larger one it stands in
    // the middle. A screen without cuts for more rows keeps the original's 480 (docs/design/tall-screens.md).
    [[nodiscard]] virtual render::Size largest_canvas() const noexcept {
        return {render::kMaxWideWidth, kScreenSize.h};
    }
    // Whether this screen shows more on `canvas` than on the smaller one `than`, and fills it (#454): only then a
    // smaller size of the picture, chosen by the player, counts for it. A fixed picture never does; the map always, a
    // battle as long as its field is not in sight, a list with more entries than lines. The answer must not change
    // while the player works with the screen. docs/design/tall-screens.md has the list of all screens.
    [[nodiscard]] virtual bool shows_more(render::Size /*canvas*/, render::Size /*than*/) const { return false; }
    // The size of its dots this screen asks for; none = the one of all screens. The app then gives it the whole window
    // at the largest whole step with such a canvas, and says whether another step is left on either side and how many
    // of the steps asked for this window has.
    [[nodiscard]] virtual std::optional<OwnSize> own_size() const { return std::nullopt; }
    virtual void own_size_room(bool /*larger*/, bool /*finer*/, std::int32_t /*steps*/) {}
    // Where the parts of the galaxy map stand, when this screen fills the picture with it.
    [[nodiscard]] virtual const MapLayout* shown_map() const noexcept { return nullptr; }
    // A screen that is not wide but whose background goes on to the edges of the canvas (ui/frame_sides.hpp): it draws
    // and gets input at 640x480 as every other one, in the middle of the canvas.
    [[nodiscard]] virtual const FrameSides* sides() const noexcept { return nullptr; }
    // For a screen with sides(): where its rows stand in a taller picture.
    [[nodiscard]] virtual FrameRows frame_rows() const noexcept { return {}; }
    // A painted scene of 640x480: in a widescreen window it stands in a metal frame before the star field
    // (ui::Backdrop, docs/design/widescreen.md "The painted scenes").
    [[nodiscard]] virtual bool framed() const noexcept { return false; }
    // True for a picture that stands on black (a video): no star field around it in a widescreen window.
    [[nodiscard]] virtual bool black_surround() const noexcept { return false; }
    // A film that uses the whole window (Remake): shown in place of what draw() draws, as long as nothing lies over it.
    [[nodiscard]] virtual std::optional<FilmFrame> film() const { return std::nullopt; }
    // It has nothing of its own to show for a moment (a turn goes on between two windows): the window keeps the picture
    // before, for a single dark one between two light ones is a flash (#2408). draw() is only asked for a picture then
    // when something lies over it.
    [[nodiscard]] virtual bool shows_nothing() const noexcept { return false; }
    // A scene painted in true colours under the texts of a 640x480 screen (#904). Asked before every drawing, also with
    // an empty frame when none may be shown; the picture lives until the next call. While there is one, draw() fills
    // the screen with the colour of set_scene_hole() and draws only its texts and menus.
    [[nodiscard]] virtual TrueScene true_scene(const SceneFrame& /*frame*/) { return {}; }
    virtual void set_scene_hole(std::uint8_t /*colour*/) {}
    // The size a wide screen draws in; for all others the size of the picture they are part of. Set by the screen
    // stack before anything else is called.
    [[nodiscard]] std::int32_t canvas_width() const noexcept { return canvas_.w; }
    [[nodiscard]] std::int32_t canvas_height() const noexcept { return canvas_.h; }
    // The screen becomes part of a picture of this size.
    void set_canvas(render::Size picture) { set_canvas(picture, BoxScale::over(picture, 1), false); }
    // The same with the scale of the boxes over that picture; `chosen`: its size is the player's, and a full screen
    // that shows more by it fills it, however large.
    void set_canvas(render::Size picture, const BoxScale& boxes, bool chosen) {
        const bool resized = whole_ != picture || boxes_ != boxes;
        whole_ = picture;
        boxes_ = boxes;
        chosen_ = chosen;
        on_boxes_ = boxes.factor > 1 && !wide() && !opaque();
        picture_ = on_boxes_ ? boxes.picture : picture;
        if (frame_place_) {  // the screen below has this size now
            frame_shift_ = frame_place_(
                chosen ? picture
                       : render::Size{std::min(picture.w, below_most_.w), std::min(picture.h, below_most_.h)});
        }
        const render::Size most = !wide() || (chosen && opaque()) ? picture_ : largest_canvas();
        const render::Size own{std::min(picture_.w, most.w), std::min(picture_.h, most.h)};
        if (own != canvas_) {
            canvas_ = own;
            canvas_changed();
        }
        if (resized) {
            picture_changed();
        }
    }
    // The picture this screen is part of, in its own dots, also for a box with larger ones.
    [[nodiscard]] render::Size whole_picture() const noexcept { return whole_; }
    // How boxes over this screen's picture stand on it.
    [[nodiscard]] const BoxScale& box_scale() const noexcept { return boxes_; }
    void set_canvas_width(std::int32_t width) { set_canvas({width, picture_.h}); }
    // Moves the frame of a popup from the middle of a larger canvas, e.g. beside the star it belongs to.
    void set_frame_shift(std::int32_t columns, std::int32_t rows = 0) noexcept { frame_shift_ = {columns, rows}; }
    // The same over a wide screen whose parts move with its size: asked again at every change of it (#2574). `most`:
    // the largest canvas of that screen.
    using FramePlace = std::function<render::Point(render::Size below)>;
    void set_frame_place(FramePlace place, render::Size most) {
        frame_place_ = std::move(place);
        below_most_ = most;
    }
    // A box over this one stands where this one stands.
    void share_frame_place(Screen& box) const {
        box.frame_shift_ = {frame_shift_.x, 0};
        box.frame_place_ = frame_place_;
        box.below_most_ = below_most_;
    }
    [[nodiscard]] std::int32_t frame_shift() const noexcept { return frame_shift_.x; }
    // Picture column and row of this screen's pixel (0, 0).
    [[nodiscard]] std::int32_t frame_x() const noexcept {
        return wide() ? (picture_.w - canvas_.w) / 2 : frame_left(picture_.w, frame_shift_.x);
    }
    [[nodiscard]] std::int32_t frame_y() const noexcept {
        return wide() ? (picture_.h - canvas_.h) / 2 : (frame_rows().all ? 0 : frame_top(picture_.h, frame_shift_.y));
    }
    // The size of the frame this screen draws into.
    [[nodiscard]] render::Size frame_size() const noexcept {
        return wide() ? canvas_ : render::Size{kScreenSize.w, frame_rows().height(picture_.h)};
    }
    // A pixel of the picture in this screen's own coordinates.
    [[nodiscard]] render::Point in_frame(render::Point at) const noexcept {
        at = on_boxes_ ? boxes_.to_box(at) : at;
        const FrameRows rows = frame_rows();
        const bool parted = rows.top > 0 || rows.bottom < kScreenSize.h;
        return {at.x - frame_x(), parted ? rows.in_screen(at.y, picture_.h) : at.y - frame_y()};
    }
    // The other way: this screen's pixel, or a part of the screen, in the picture.
    [[nodiscard]] render::Point in_picture(render::Point own) const noexcept {
        const render::Point at = in_boxes(own);
        return on_boxes_ ? boxes_.to_whole(at) : at;
    }
    [[nodiscard]] render::Rect in_picture(render::Rect own) const noexcept {
        const render::Rect at = in_boxes(own);
        return on_boxes_ ? boxes_.to_whole(at) : at;
    }
    // The same in the dots this screen is drawn with: on_boxes() = those of the boxes' picture, else the picture's.
    [[nodiscard]] render::Point in_boxes(render::Point own) const noexcept {
        const FrameRows rows = frame_rows();
        const bool parted = rows.top > 0 || rows.bottom < kScreenSize.h;
        return {own.x + frame_x(), parted ? rows.in_picture(own.y, picture_.h) : own.y + frame_y()};
    }
    [[nodiscard]] render::Rect in_boxes(render::Rect own) const noexcept {
        const render::Point at = in_boxes(render::Point{own.x, own.y});
        return {at.x, at.y, own.w, own.h};
    }
    [[nodiscard]] bool on_boxes() const noexcept { return on_boxes_; }

protected:
    virtual void canvas_changed() {}
    // The map below a box can change size even when the box's own canvas stays the same.
    virtual void picture_changed() {}
    // The other kind of pointer is shown from now on: another point of it may count.
    virtual void pointer_changed() {}
    [[nodiscard]] bool system_pointer() const noexcept { return system_pointer_; }
    [[nodiscard]] int pointer_size() const noexcept { return pointer_size_; }
    [[nodiscard]] const TextTools* text_tools() const noexcept { return text_tools_; }
    // A screen inside this one gets the same canvas.
    void share_canvas(Screen& inner) const { inner.set_canvas(wide() ? canvas_ : whole_, boxes_, chosen_); }

    // Another page of this window opens: the mark begins at its first place, not where it stood on the page before.
    void forget_mark() noexcept {
        marked_.reset();
        marked_name_.reset();
        marked_rect_.reset();
        area_marks_.clear();
        ++marks_forgotten_;
    }
    // The list has another order now: the mark stays with its entry, and the list scrolls to it.
    void list_sorted() noexcept { sorted_ = true; }
    // What the window shows for the place under the pointer or the mark is gone, but the mark still stands there: it
    // hears of it again before the next key counts.
    void tell_mark_again() noexcept { tell_again_ = true; }

    [[nodiscard]] const std::optional<LiveBox>& box_above() const noexcept { return box_above_; }

    // True while another screen lies on this one.
    [[nodiscard]] bool covered() const noexcept { return covered_; }
    [[nodiscard]] bool disabled_by_box() const noexcept { return disabled_; }
    [[nodiscard]] bool renewed_by_box() const noexcept { return renewed_; }
    [[nodiscard]] bool held_by_box() const noexcept { return held_map_; }

private:
    const TextTools* text_tools_ = nullptr;
    bool remake_input_ = false;
    std::optional<std::size_t> marked_{};
    std::optional<std::int64_t> marked_name_{};  // MarkFields::names
    std::optional<render::Rect> marked_rect_{};
    std::vector<std::optional<std::int64_t>> area_marks_{};
    std::uint32_t marks_forgotten_ = 0;
    bool sorted_ = false;
    bool tell_again_ = false;
    bool system_pointer_ = false;
    int pointer_size_ = 100;
    bool fading_out_ = false;
    std::optional<LiveBox> box_above_{};
    bool covered_ = false;
    bool place_taken_ = false;
    bool disabled_ = false;
    bool renewed_ = false;
    bool held_map_ = false;
    bool after_disabling_ = false;
    render::Size picture_ = kScreenSize;  // the whole picture; for a box with larger dots the boxes' one
    render::Size canvas_ = kScreenSize;   // what canvas_width() and canvas_height() say
    render::Size whole_ = kScreenSize;    // whole_picture()
    BoxScale boxes_{};
    bool on_boxes_ = false;  // this is a box with larger dots than the picture below it
    bool chosen_ = false;
    render::Point frame_shift_{};
    FramePlace frame_place_{};               // none: the shift stays as it was set
    render::Size below_most_ = kScreenSize;  // for it: the largest canvas of the screen below
};

}  // namespace openmoo2::ui
