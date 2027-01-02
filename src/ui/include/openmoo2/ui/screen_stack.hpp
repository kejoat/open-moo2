// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The open screens, bottom to top (docs/design/ui-screens.md): input and ticks go to the top screen, drawing starts at
// the highest opaque screen and goes up, transitions are applied after the handler returns. The app owns one stack.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/box_zoom.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The open screens, top last: input, clock, fades and drawing.
class ScreenStack {
public:
    // Fixed clock of the screens (animations, blinking); the app calls tick() this often per second of real time.
    static constexpr std::int32_t kTicksPerSecond = 60;

    void push(std::unique_ptr<Screen> screen);
    // Does what a screen's answer to an event would do (a key of the program that acts for the top screen, #234);
    // ignored during a fade, like input. Never from inside a screen's own function.
    void request(Transition transition);
    // Network play: what waits for others below the top screen goes on, and the screens above it stay as they are
    // (Screen::goes_on_covered). Not during a fade. Never from inside a screen's own function.
    void go_on_covered();
    // Closes every screen and starts again with `base` (a loaded game). Never from inside a screen's own function.
    void reset(std::unique_ptr<Screen> base);

    [[nodiscard]] bool empty() const noexcept { return screens_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return screens_.size(); }
    // Whether a screen of this name is open, on top or below others.
    [[nodiscard]] bool has(std::string_view name) const noexcept {
        return std::ranges::any_of(screens_, [&](const auto& screen) { return screen->name() == name; });
    }
    // The names of the open screens, bottom to top.
    [[nodiscard]] std::vector<std::string_view> names() const {
        std::vector<std::string_view> out;
        for (const auto& screen : screens_) {
            out.push_back(screen->name());
        }
        return out;
    }
    // The screen of this name, null when it is not open.
    [[nodiscard]] const Screen* find(std::string_view name) const noexcept {
        const auto at = std::ranges::find_if(screens_, [&](const auto& screen) { return screen->name() == name; });
        return at == screens_.end() ? nullptr : at->get();
    }
    [[nodiscard]] Screen* find(std::string_view name) noexcept {
        const auto at = std::ranges::find_if(screens_, [&](const auto& screen) { return screen->name() == name; });
        return at == screens_.end() ? nullptr : at->get();
    }
    [[nodiscard]] Screen* top() noexcept { return screens_.empty() ? nullptr : screens_.back().get(); }
    // The screen that fills the picture, below every box; null when none is open.
    [[nodiscard]] const Screen* base() const noexcept {
        return screens_.empty() ? nullptr : screens_[visible_base()].get();
    }
    // The screen right under the top one, null when there is none.
    [[nodiscard]] Screen* under() noexcept {
        return screens_.size() < 2 ? nullptr : screens_[screens_.size() - 2].get();
    }
    // No box is enlarged for now: the guide of a campaign marks a place in it (#532).
    void set_plain_boxes(bool on) noexcept { plain_boxes_ = on; }
    // Whether a screen with this name is open, wherever it lies.
    [[nodiscard]] bool holds(std::string_view name) const noexcept {
        return std::ranges::any_of(screens_, [name](const auto& s) { return s->name() == name; });
    }
    // True after a screen asked to quit, or when the last screen closed.
    [[nodiscard]] bool finished() const noexcept { return quit_ || screens_.empty(); }

    // Opens the help box for a record of the player's help archive (set by the app; none = no help boxes).
    using HelpOpener = std::function<std::unique_ptr<Screen>(std::size_t record, HelpLook look)>;
    void set_help_opener(HelpOpener opener) { help_ = std::move(opener); }

    // Asked at every key: do the keys work as in the original (Classic)? Screen::original_key_use then decides.
    void set_original_keys(std::function<bool()> asked) { original_keys_ = std::move(asked); }
    // Asked at every input: what text fields work with (Screen::set_text_tools); null = Classic, or none was set.
    void set_text_tools(std::function<const TextTools*()> asked) { text_tools_ = std::move(asked); }

    void handle(const InputEvent& event);
    void tick();
    // Playing without a mouse (Remake, docs/design/play-without-mouse.md): the first arrow, Tab, Enter or Space on a
    // screen with places (Screen::mark_fields) shows the mark, the next ones move it and press. The mouse takes it
    // away. While `on` is false the mark is not shown and gets no key (a guide holds the keys).
    void allow_mark(bool on) noexcept { mark_allowed_ = on; }
    // An arrow that has just been handled is held down: from now on tick() walks on, slowly at first, where the top
    // screen allows it (Screen::walks_on). It ends with let_go(), with every other key or click, and when the window
    // changes or something moves in it.
    void hold_key(const InputEvent& arrow);
    void let_go() noexcept { walk_.reset(); }
    // Enter and Space press only what has stood there for kMarkRestTicks (Remake): a second quick press, meant for what
    // was there before, does nothing. rest_keys(): something above the screens has just taken such a press.
    // next_key_counts(): the next event is the program's own (a guide) and counts at once.
    void rest_keys() noexcept {
        rest_.begin(ticks_);
        stops_from_ = ticks_ + kMarkRestTicks;
    }
    void next_key_counts() noexcept { counts_ = true; }
    // Called with the pixel of the picture a key is about to click (its sound).
    void on_mark_press(std::function<void(render::Point)> told) { mark_press_ = std::move(told); }
    // Classic: told of a key that had to wait, right before it counts (key_sound).
    void on_kept_key(std::function<void(const InputEvent&)> told) { kept_key_ = std::move(told); }
    // Whether the player goes by keys now, and the marked place of the top screen in that screen's coordinates.
    [[nodiscard]] bool by_keys() const noexcept { return by_keys_; }
    [[nodiscard]] std::optional<render::Rect> marked_place() const;
    // Cursor number the top screen wants at `at` (kPointerNone with no screen).
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept;
    // The point of that picture that clicks on the top screen (Screen::pointer_hot).
    [[nodiscard]] std::int32_t pointer_hot(int number) const noexcept {
        return screens_.empty() ? 0 : screens_.back()->pointer_hot(number);
    }
    // Which pointer the player sees: the system's (true) or the original's pictures. May change at any time.
    void set_system_pointer(bool on);
    // The size of the original's pictures in percent of their 24 dots (Remake, ui::original_pointer_percent).
    void set_pointer_size(int percent);
    // How many dots of the picture a pixel of the original's pointer takes: as large as in a box (box_scale()).
    [[nodiscard]] std::int32_t pointer_factor() const noexcept {
        return screens_.empty() || screens_.back()->pointer_in_own_dots() ? 1 : box_scale().factor;
    }
    // The pointer has left the window, or the window has lost the focus: no event comes until it is back.
    void pointer_left();
    // Every open screen is told that sound is possible again.
    void sound_device_came() {
        for (const auto& screen : screens_) {
            screen->sound_device_came();
        }
    }
    // Every open screen is told that there are other pictures.
    void pictures_changed() {
        for (const auto& screen : screens_) {
            screen->pictures_changed();
        }
    }
    // The window has lost the focus: a mouse button held now clicks nothing when it is let go, here or elsewhere.
    void forget_press();
    // A turn is over or a game is loaded (Remake): for kMarkRestTicks keys and clicks do nothing in the window that
    // comes now, they were meant for the picture before. Windows a player opens or clicks through never rest. The same
    // when the question of a window changes by itself (tick_top).
    void rest_window() noexcept {
        rests_until_ = ticks_ + kMarkRestTicks;
        begin_rest();
    }
    // The player has asked for what opens next, on the map: it does not rest.
    void asked_on_map() noexcept {
        if (!screens_.empty() && screens_.back()->known_before() && !screens_.back()->stops_at_any_press()) {
            rests_until_ = 0;
        }
    }
    // The map of a new turn (Remake): its TURN does nothing for as long, so a double click ends one turn and whoever
    // goes on pressing gets a turn per rest. turn_rests(): asked where a key ends the turn.
    void rest_turn() noexcept { turn_rests_until_ = ticks_ + kMarkRestTicks; }
    [[nodiscard]] bool turn_rests() const { return ticks_ < turn_rests_until_ && !original(); }
    // How often the picture has got another size in the Remake: what was pressed before that is not there any more.
    [[nodiscard]] std::uint32_t moves() const noexcept { return moves_; }
    // Do the keys work as in the original (Classic)?
    [[nodiscard]] bool original() const { return original_keys_ && original_keys_(); }
    // A left press dropped before the player can read the window is silent.
    [[nodiscard]] ClickSound press_sound(const InputEvent& press) const;
    // The sound a left click at `at` makes on the top screen.
    [[nodiscard]] ClickSound click_sound(render::Point at) const;
    // The number of the window on top: another one for every window that comes there.
    [[nodiscard]] std::uint64_t window_number() const noexcept { return window_; }
    // A box is pulled aside now: its release clicks nothing, wherever the pointer is.
    [[nodiscard]] bool box_pulled() const { return !screens_.empty() && screens_.back()->holds_map(); }
    // Classic: the sound of a key, asked before it is handled: that of the field it presses. The Remake's are silent.
    [[nodiscard]] ClickSound key_sound(const InputEvent& event) const;
    // Whether the screen that fills the picture wants the whole height of the window (Screen::fills_height).
    [[nodiscard]] bool fills_height() const noexcept;
    // The size of its own that this screen asks for (Screen::own_size), and what the window leaves it.
    [[nodiscard]] std::optional<OwnSize> own_size() const;
    void own_size_room(bool larger, bool finer, std::int32_t steps);
    // Widescreen: how large a canvas a wide screen can have (even columns, at least 640x480 = the original's screen,
    // the default). May change at any time, e.g. with the window.
    void set_canvas(render::Size canvas) { set_canvas(canvas, {}); }
    // With a size of the picture chosen by the player (#454).
    struct Chosen {
        bool now = false;             // the canvas is one of that size; else it is the automatic one
        std::int32_t box_factor = 1;  // how many times larger the dots of boxes are than those of this canvas
        bool other_canvases = false;  // screens that show more get another canvas than the others
        // The canvas of the automatic size, for a screen that opens over one of the chosen size and shows no more by
        // it.
        render::Size automatic{};
    };
    void set_canvas(render::Size canvas, Chosen chosen);
    // Whether the screen that fills the picture shows more on `canvas` than on `than` (Screen::shows_more);
    // `than_automatic`: that is the canvas of the automatic size, where a screen has its largest canvas.
    [[nodiscard]] bool shows_more(render::Size canvas, render::Size than, bool than_automatic) const;
    // How boxes stand on the picture, and what else lies over it (tooltips, the tutorial).
    [[nodiscard]] BoxScale box_scale() const noexcept;
    [[nodiscard]] render::Size canvas() const noexcept { return canvas_; }
    void set_canvas_width(std::int32_t columns) { set_canvas({columns, canvas_.h}); }
    // The picture draw() makes now: the canvas, at most Screen::largest_canvas(), when the lowest visible screen is
    // wide, else 640x480. The mouse positions given to handle(), pointer_cursor() and click_sound() are its pixels.
    [[nodiscard]] render::Size picture_size() const noexcept;
    [[nodiscard]] std::int32_t picture_width() const noexcept { return picture_size().w; }
    // The galaxy map that is seen, under boxes, too (Screen::shown_map); null = another picture.
    [[nodiscard]] const MapLayout* shown_map() const noexcept;
    // Whether the screen that fills the picture stands in a frame (Screen::framed).
    [[nodiscard]] bool framed() const noexcept;
    // The film that fills the window now (Screen::film): that of the top screen, none when it is no full screen.
    [[nodiscard]] std::optional<FilmFrame> film() const;
    // The scene in true colours of the screen that fills the picture (Screen::true_scene), and the colour draw() leaves
    // open for it.
    [[nodiscard]] TrueScene true_scene(const SceneFrame& frame);
    void set_scene_hole(std::uint8_t colour);
    // Draws into `surface`, which gets picture_size(); with no screen open it is filled with index 0.
    void draw(Surface& surface);
    // In its place while nobody sees the window: the screens are laid out and told as for a picture, none is drawn
    // (#1852). Screen::pass_unseen for the one on top.
    void pass_unseen(Surface& surface);
    // The fade of the whole picture: 10 = normal, 9 .. 0 while the old screen fades out, 1 .. 10 while the new one
    // fades in. A step lasts two frames of the original's 70 Hz screen = 1.714 ticks; 10 steps a fade, input is
    // ignored.
    [[nodiscard]] std::int32_t fade_level() const noexcept;
    [[nodiscard]] bool fading() const noexcept { return phase_ != Phase::none; }
    static constexpr std::int32_t kFadeSteps = 10;
    // Comfort settings (#161): fade speed in percent of the original's (100 = as the original, 0 = no fades: a
    // transition is applied at once) and animation speed in percent (scales the clock of the top screen, except for
    // screens that keep their own time, e.g. videos).
    void set_fade_speed(std::int32_t percent) noexcept { fade_speed_ = percent < 0 ? 0 : percent; }
    void set_animation_speed(std::int32_t percent) noexcept { animation_speed_ = percent < 1 ? 1 : percent; }
    // Painted scenes in a window that shows them at another scale than the other screens (Remake, widescreen.md): a way
    // in or out that is a hard cut in the original gets a fade-out, so that the scale changes while the picture is
    // black.
    void set_scene_fades(bool on) noexcept { scene_fades_ = on; }

private:
    void apply(Transition transition);                                     // at once or after the fade-out
    void carry_out(Transition transition);                                 // at once
    [[nodiscard]] bool crosses_scene(const Transition& transition) const;  // from or to a painted scene
    void pass_below(const Transition& transition);
    // Number of the lowest visible screen: the highest opaque one.
    [[nodiscard]] std::size_t visible_base() const noexcept;
    void lay_out();
    // The size of the picture that `base`, its lowest screen, makes on the canvas.
    [[nodiscard]] render::Size picture_of(const Screen& base) const noexcept;
    // Whether the canvas has a size the player has chosen and this screen shows more by it.
    [[nodiscard]] bool at_chosen(const Screen& base) const noexcept;
    void tick_under_box();  // the screen below a live box goes on
    void tick_top();        // the top screen goes on; it rests when that has changed its question
    void tell_boxes();      // every screen hears which live box is right above it, and of a fade-out
    // The screen that has the button under a canvas pixel, and the button in that screen's coordinates.
    struct Held {
        const Screen* screen = nullptr;
        HeldButton button{};
    };
    [[nodiscard]] std::optional<Held> button_at(render::Point at) const;
    [[nodiscard]] bool ends_drag(const Held& on) const;  // held since a drag's start on another field (Remake)
    void release_held(InputEvent event);                 // the click that was held back
    bool holding_ = false;                               // the left button went down on a button and is still held
    void note_kept();
    // The mark (field_mark.hpp).
    bool mark_key(const InputEvent& event);  // true: the key was the mark's
    // A whole click on a place of the top screen; the right button explains it.
    void press_place(const render::Rect& own, MouseButton button = MouseButton::left);
    void move_mark(MarkStep step);  // to the next place; a long list scrolls at its last line
    bool move_in_areas(MarkStep step, const MarkFields& fields);
    void turn_list(Key key, MarkFields fields);  // Page Up, Page Down, Home and End in a long list
    void explain_lit(render::Point at);
    bool open_help(render::Point at);
    void mark_place(const MarkFields& fields, std::size_t place);
    // What the top screen shows, as far as the keys are concerned.
    struct Sight {
        std::uint64_t window = 0;  // counts the changes of the top screen
        std::string name{};
        std::int64_t page = 0;
        std::uint32_t forgotten = 0;
        bool text = false;
        bool places = false;
        bool anywhere = false;
        [[nodiscard]] bool operator==(const Sight&) const = default;
    };
    // The same with all that a press itself may change.
    struct Pressed {
        Sight sight{};
        std::vector<render::Rect> places{};
        std::vector<std::int64_t> names{};
        std::optional<std::size_t> mark{};
        std::optional<std::size_t> line{};
        std::optional<render::Rect> step{};  // the marked place, when it is one of MarkFields::steps
        [[nodiscard]] bool operator==(const Pressed&) const = default;
    };
    [[nodiscard]] MarkFields fields_now() const;  // none while the mark is not allowed
    [[nodiscard]] Sight sight_of(const MarkFields& fields) const;
    [[nodiscard]] Pressed what_is_pressed() const;
    void window_changed() noexcept;  // another screen is on top
    // Begins the rest when the top screen shows something else. `ask`: its places are asked for anew, else what
    // follow_mark() has seen of them counts.
    void look_again(bool ask = true);
    void begin_rest() noexcept;
    void press(const InputEvent& event);  // Enter or Space, if it can be meant for what stands there
    void pass_on(const InputEvent& event);
    void follow_mark();                                     // the top screen hears where the mark stands
    void point_at(render::Point at, bool by_mark = false);  // it hears of a pointer there, moved by no hand
    [[nodiscard]] render::Point shown_at(render::Point at) const noexcept;  // the other way of unzoomed()
    bool by_keys_ = false;
    // The arrow that is held: hold_key().
    struct Walk {
        InputEvent arrow{};
        std::uint64_t window = 0;
        std::int64_t next = 0;  // the tick of its next step
        int steps = 0;
    };
    std::optional<Walk> walk_{};
    void walk_on();
    Key last_down_ = Key::other;  // the last key handled, and when
    std::int64_t last_down_at_ = -1;
    bool mark_allowed_ = true;
    bool clicking_ = false;         // the mouse events come from the mark
    render::Point hand_{-1, -1};    // where the real pointer is, as handle() got it
    const Screen* told_ = nullptr;  // the screen that has heard of the mark, and where; never read through
    render::Point told_at_{};
    std::optional<std::int64_t> told_name_{};  // and what stands there
    bool moving_ = false;                      // the mark goes where the player takes it
    PressRest rest_{};                         // how long Enter and Space press nothing
    // The same where any press stops something (Screen::stops_at_any_press): only a key pressed in the window before
    // is no wish to stop. A run of turns opens such a box anew for each turn, which begins no rest (#2600).
    std::int64_t stops_from_ = 0;
    bool counts_ = false;       // next_key_counts()
    std::uint64_t window_ = 0;  // Sight::window
    Sight seen_{};
    bool places_now_ = false;  // Sight::places and Sight::anywhere as they were asked for last
    bool anywhere_now_ = false;
    std::optional<Key> steps_{};  // the key that may be pressed again at once (Screen::stepped_line)
    std::function<void(render::Point)> mark_press_{};
    void click_at_pointer(InputEvent event);  // press and release for the screen on top
    void note_closed();                       // a screen went away: see Screen::ends_turn_at
    [[nodiscard]] bool window_rests() const { return ticks_ < rests_until_ && !original(); }
    [[nodiscard]] bool too_soon(const InputEvent& event);  // rest_window()
    // A click there comes so soon after one that closed a screen that it is ignored: it would end the turn (Remake).
    [[nodiscard]] bool ignores_click(render::Point at) const;
    [[nodiscard]] bool turn_ends_at(render::Point at) const;  // Screen::ends_turn_at, also beside a live box
    // The left button went down beside every button and is still held: it clicks the button it is let go on.
    std::optional<render::Point> slide_{};
    std::vector<render::Rect> fields_at_press_{};  // the buttons that were there when the left button went down
    // The fields of every button that a click can reach now.
    [[nodiscard]] std::vector<render::Rect> button_fields() const;
    [[nodiscard]] bool waits_everywhere() const;  // the top screen's press beside everything waits for its release
    [[nodiscard]] bool message_open() const;      // the top screen has one field over everything
    bool message_at_press_ = false;               // and had it when the left button went down
    // Classic: the left button went down at this tick on a film or a scene, which acts at the press. Held on for
    // kSceneEndTicks it counts in the window that follows, a shorter click does nothing there (in the original that
    // window stands 0.3 to 0.5 s after the press; seen 2026-12-29, docs/re/input-fields.md, #2437).
    std::optional<std::int64_t> scene_press_{};
    static constexpr std::int64_t kSceneEndTicks = 20;
    // After a press of the right button that window stands sooner, 0.18 to 0.24 s later (seen 2026-12-30, #2437).
    static constexpr std::int64_t kSceneEndTicksRight = 12;
    void take_scene_press();
    // The tick of the press that ended the last film or scene. After a left press the window stands after 0.27 s in the
    // original (median of 80 trials, 0.22 to 0.56 s; 2026-12-30, #2486). A new press of either button counts there from
    // 0.07 s before that on; an earlier one, also the one that ended the film, only when it is held for longer: let go
    // after 0.35 s it did nothing in every trial.
    std::optional<std::int64_t> scene_end_{};
    static constexpr std::int64_t kScenePressTicks = 12;
    static constexpr std::int64_t kSceneHeldTicks = 22;
    std::int64_t scene_wait_ = kSceneEndTicks;          // how long after it keys wait
    std::int64_t scene_press_wait_ = kScenePressTicks;  // from when on a new press counts
    std::int64_t scene_held_wait_ = kSceneHeldTicks;    // until when an earlier one must be held
    bool early_right_ = false;                          // the right button went down before that and is still held
    [[nodiscard]] bool scene_just_ended() const;        // for keys
    [[nodiscard]] bool scene_ended_within(std::int64_t ticks) const;
    void hold_here();  // the button held now counts in the top window, where it is let go
    // Classic: a key waits while the left button is held over a field; the click comes first, then the keys in their
    // order, one a tick, each for the window that has stood for a tick then (seen in the original 2026-12-29 and 30,
    // #2473). It keeps ten (docs/re/input-fields.md, #1504; not counted with the button held).
    std::vector<InputEvent> kept_keys_{};
    static constexpr std::size_t kKeptKeys = 10;
    std::function<void(const InputEvent&)> kept_key_{};
    bool giving_key_ = false;                   // kept_key_ is being told
    [[nodiscard]] bool keys_held_back() const;  // nothing takes a key now
    [[nodiscard]] bool key_waits() const;       // a key pressed now comes later: those before it wait, too
    [[nodiscard]] bool field_under_pointer() const;
    void give_kept_key(std::uint64_t stood);  // the next one, when the window with this number is still on top
    void pass_key(const InputEvent& event);
    const Screen* slide_screen_ = nullptr;
    bool swallow_release_ = false;  // the release of a press that was not passed on
    const Screen* right_from_ =
        nullptr;           // Classic: the right button went down on this screen and waits for its release
    bool on_bar_ = false;  // Classic: the held left button has taken hold of a bar
    // Classic: whether the held button comes onto a bar now, which then follows it.
    [[nodiscard]] bool takes_bar(const InputEvent& moved);
    // Classic: the right button counts when it is let go, too; true when the event was used up.
    [[nodiscard]] bool right_waits(const InputEvent& event);
    std::array<bool, 3> dropped_{};  // per button: its press was dropped, so is its release
    // What the top screen asked at the first click of the last series: window, page, question (binding_question).
    struct Asked {
        std::uint64_t window = 0;
        std::int64_t page = 0;
        std::int64_t question = 0;
        friend bool operator==(const Asked&, const Asked&) = default;
    };
    std::optional<Asked> asked_at_first_{};
    render::Rect held_field_{};          // the button the left press went down on
    std::optional<Asked> held_asked_{};  // and what was asked then
    // Whether the left press is a further click of a series that began before the question it would answer was there.
    [[nodiscard]] bool answers_unread(const InputEvent& press) const;
    [[nodiscard]] std::optional<Asked> asked_now() const;  // by the top screen
    std::uint32_t moves_ = 0;                              // moves()
    // Held now by a press that came here: a release without one is dropped (its press was, or the focus was lost).
    std::array<bool, 3> down_{};
    std::int64_t rests_until_ = 0;       // rest_window()
    std::int64_t turn_rests_until_ = 0;  // rest_turn()
    bool by_mouse_ = false;              // the last input was the mouse's
    std::int64_t ticks_ = 0;
    std::int64_t closed_at_ = -1000;  // the tick at which a click last closed a screen
    // The double-click time: 30 ticks of 1/60 second.
    static constexpr std::int64_t kSecondClickTicks = 30;
    std::optional<render::Point> kept_{};  // the pointer on the last button held that stays chosen (HeldButton::stays)
    void draw_one(Screen& s, Surface& surface);
    void draw_box(Screen& s, Surface& surface);  // the same, or larger with that switch (#297)
    void draw_inner_box(Surface& surface);
    // The pointer as the top screen sees it while its box is shown enlarged (#297).
    [[nodiscard]] render::Point unzoomed(render::Point at) const noexcept;
    bool plain_boxes_ = false;
    std::optional<BoxZoom> zoom_{};
    const Screen* zoomed_ = nullptr;
    render::Point pointer_{-1, -1};      // canvas pixels
    render::Point held_from_{-1, -1};    // where the left button went down
    render::Point raw_pointer_{-1, -1};  // the same as handle() got it
    void tell_fresh();
    std::optional<render::Point> mouse_at_{};  // the last place of the mouse, none before its first event
    const Screen* fresh_ = nullptr;            // opened, no step yet
    const Screen* looked_ = nullptr;           // the top screen that heard last where the mouse stands
    std::function<bool()> original_keys_{};
    std::function<const TextTools*()> text_tools_{};

    // The fade between two screens.
    enum class Phase : std::uint8_t { none, out, in };
    [[nodiscard]] std::int32_t fade_step() const noexcept;

    std::vector<std::unique_ptr<Screen>> screens_;
    bool renew_ = false;  // the hidden box gets a call of uncovered
    [[nodiscard]] std::size_t left_out() const;
    std::size_t hidden_ = 0;  // number + 1 of a box that is not drawn while something is open over it; 0 = none
    HelpOpener help_{};
    render::Size canvas_ = kScreenSize;
    bool system_pointer_ = false;
    int pointer_size_ = 100;
    Chosen chosen_{};
    Surface frame_;  // what a popup over a wide screen draws into
    bool quit_ = false;
    Phase phase_ = Phase::none;
    std::int32_t fade_ticks_ = 0;
    Transition pending_{};  // the transition waiting for the end of the fade-out
    std::int32_t fade_speed_ = 100;
    bool scene_fades_ = false;
    std::int32_t animation_speed_ = 100;
    std::int32_t animation_credit_ = 0;  // percent points collected towards the next screen tick
};

}  // namespace openmoo2::ui
