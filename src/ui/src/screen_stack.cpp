// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/screen_stack.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/frame_sides.hpp"
#include "openmoo2/ui/wide_columns.hpp"

namespace openmoo2::ui {

std::int32_t frame_left(std::int32_t canvas_width, std::int32_t shift) noexcept {
    const std::int32_t room = std::max(canvas_width - kScreenSize.w, 0);
    return std::clamp(room / 2 + shift, 0, room);
}

std::int32_t frame_top(std::int32_t canvas_height, std::int32_t shift) noexcept {
    const std::int32_t room = std::max(canvas_height - kScreenSize.h, 0);
    return std::clamp(room / 2 + shift, 0, room);
}

// Whether a screen uses all columns of a wide canvas.
namespace {

// A place no field but one over the whole screen contains (held_everywhere).
constexpr render::Point kFarOff{-9000, -9000};

// The place of the mark: the one with its name; in windows without names its number; else the first. A name that is
// gone never leads to whatever has its number now, which could be another button: an entry of a list gives way to the
// nearest one, where a line has several places to the first of that line, everything else to the first place.
std::size_t place_of_mark(const Screen& s, const MarkFields& fields) {
    if (s.marked_name() && !fields.names.empty()) {
        if (const auto at = fields.named(*s.marked_name())) {
            return *at;
        }
        for (std::size_t a = 0; a < fields.areas.size(); ++a) {  // it stays in its area
            if (s.area_mark(a) == s.marked_name()) {
                return fields.areas[a].first;
            }
        }
        const auto& old = s.marked_rect();
        const bool entry = *s.marked_name() >= 0 && old && fields.list &&
                           fields.list->contains(render::Point{old->x + old->w / 2, old->y + old->h / 2});
        const std::size_t nearest = entry ? fields.nearest_in_list(*old) : 0;
        if (!entry || !fields.in_list(nearest)) {
            return std::min(fields.first, fields.places.size() - 1);
        }
        const render::Rect line = fields.row_of(fields.places[nearest]);
        const auto same_line = [&](const render::Rect& place) { return fields.row_of(place) == line; };
        return static_cast<std::size_t>(std::ranges::find_if(fields.places, same_line) - fields.places.begin());
    }
    return std::min(s.marked().value_or(fields.first), fields.places.size() - 1);
}

// Ticks between two questions for the places of a window while the player has no mark there.
constexpr std::int64_t kLookTicks = 10;

// A held arrow: ticks until its second step, and between the steps after that, the later ones closer together.
constexpr std::int64_t kWalkFirst = 24;
constexpr std::int64_t walk_pause(int steps) noexcept {
    return steps < 5 ? 6 : steps < 13 ? 3 : 2;
}
constexpr bool is_arrow(Key k) noexcept {
    return k == Key::left || k == Key::right || k == Key::up || k == Key::down;
}

// More lines than any list has.
constexpr std::int32_t kWholeList = 10000;

// The screen draws into all columns of the canvas: itself, or the sides of its frame.
bool fills_canvas(const Screen& s) {
    return s.wide() || s.sides() != nullptr;
}

// A painting that is shown at a scale of its own (the main menu has one too, but fades as in the original).
bool painted_scene(const Screen& s) {
    return s.fills_height() && s.framed();
}

}  // namespace

// The lowest screen drawn: the topmost opaque one and what lies on it.
std::size_t ScreenStack::visible_base() const noexcept {
    std::size_t first = screens_.empty() ? 0 : screens_.size() - 1;
    while (first > 0 && !screens_[first]->opaque()) {
        --first;
    }
    return first;
}

render::Size ScreenStack::picture_of(const Screen& base) const noexcept {
    if (!fills_canvas(base)) {
        return kScreenSize;
    }
    if (at_chosen(base)) {
        return canvas_;
    }
    const render::Size canvas = chosen_.now && chosen_.automatic.w > 0 ? chosen_.automatic : canvas_;
    const render::Size most = base.largest_canvas();
    return {std::min(canvas.w, most.w), std::min(canvas.h, most.h)};
}

bool ScreenStack::at_chosen(const Screen& base) const noexcept {
    const render::Size most = base.largest_canvas();
    const render::Size automatic = chosen_.automatic.w > 0 ? chosen_.automatic : canvas_;
    return chosen_.now && base.shows_more(canvas_, {std::min(automatic.w, most.w), std::min(automatic.h, most.h)});
}

BoxScale ScreenStack::box_scale() const noexcept {
    const bool larger = !screens_.empty() && at_chosen(*screens_[visible_base()]);
    return BoxScale::over(picture_size(), larger ? chosen_.box_factor : 1);
}

bool ScreenStack::shows_more(render::Size canvas, render::Size than, bool than_automatic) const {
    if (screens_.empty()) {
        return false;
    }
    const Screen& base = *screens_[visible_base()];
    const render::Size most = than_automatic ? base.largest_canvas() : than;
    return base.shows_more(canvas, {std::min(than.w, most.w), std::min(than.h, most.h)});
}

render::Size ScreenStack::picture_size() const noexcept {
    return screens_.empty() ? kScreenSize : picture_of(*screens_[visible_base()]);
}

const MapLayout* ScreenStack::shown_map() const noexcept {
    return screens_.empty() ? nullptr : screens_[visible_base()]->shown_map();
}

bool ScreenStack::fills_height() const noexcept {
    return !screens_.empty() && screens_[visible_base()]->fills_height();
}

std::optional<OwnSize> ScreenStack::own_size() const {
    return screens_.empty() ? std::nullopt : screens_[visible_base()]->own_size();
}

void ScreenStack::own_size_room(bool larger, bool finer, std::int32_t steps) {
    if (!screens_.empty()) {
        screens_[visible_base()]->own_size_room(larger, finer, steps);
    }
}

bool ScreenStack::framed() const noexcept {
    return !screens_.empty() && screens_[visible_base()]->framed();
}

std::optional<FilmFrame> ScreenStack::film() const {
    return screens_.empty() || !screens_.back()->opaque() ? std::nullopt : screens_.back()->film();
}

TrueScene ScreenStack::true_scene(const SceneFrame& frame) {
    return screens_.empty() ? TrueScene{} : screens_[visible_base()]->true_scene(frame);
}

void ScreenStack::set_scene_hole(std::uint8_t colour) {
    if (!screens_.empty()) {
        screens_[visible_base()]->set_scene_hole(colour);
    }
}

// Remake: what a button held now was pressed on stands elsewhere after another size, so the press is forgotten
// (#1920), with any button: a turn order of the right one, a map dragged with the middle one.
void ScreenStack::set_canvas(render::Size canvas, Chosen chosen) {
    const render::Size next{std::max(canvas.w / 2 * 2, kScreenSize.w), std::max(canvas.h, kScreenSize.h)};
    const bool moved = next != canvas_ || chosen.box_factor != chosen_.box_factor || chosen.now != chosen_.now;
    if (moved && !original()) {
        ++moves_;  // for the boxes over the screens, which hold presses of their own
        if (holding_ || slide_ || std::ranges::any_of(down_, [](bool down) { return down; })) {
            OPENMOO2_LOG_DEBUG("ui", "the picture has another size: a press is forgotten");
            forget_press();
        }
    }
    canvas_ = next;
    chosen_ = chosen;
    lay_out();
}

void ScreenStack::set_system_pointer(bool on) {
    if (on != system_pointer_) {
        OPENMOO2_LOG_DEBUG("ui", "the pointer is the system's: {}", on);
        system_pointer_ = on;
        lay_out();
    }
}

void ScreenStack::set_pointer_size(int percent) {
    if (percent != pointer_size_) {
        pointer_size_ = percent;
        lay_out();
    }
}

void ScreenStack::pointer_left() {
    mouse_at_.reset();
    for (const auto& screen : screens_) {  // also what lies under a box: the box may close by a key
        screen->pointer_left();
    }
}

// No click comes of it, whatever the system tells later: a release without its press is dropped by handle().
void ScreenStack::forget_press() {
    let_go();
    down_ = {};
    holding_ = false;
    kept_.reset();
    slide_.reset();
    scene_press_.reset();
    kept_keys_.clear();
    for (const auto& screen : screens_) {
        screen->press_lost();
    }
}

// Whether the event comes before the player can have seen the window: the first one after a turn or a loaded game.
bool ScreenStack::too_soon(const InputEvent& event) {
    const bool press = event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_down ||
                       event.type == InputEvent::Type::mouse_wheel;
    if (!press || !window_rests()) {
        return false;
    }
    if (screens_.back()->known_before()) {
        asked_on_map();
        return false;
    }
    OPENMOO2_LOG_DEBUG("ui", "screen '{}': pressed before anybody can have read it, does nothing",
                       screens_.back()->name());
    if (event.type == InputEvent::Type::mouse_down) {
        down_.at(static_cast<std::size_t>(event.button)) = false;
    }
    return true;
}

// Every screen gets the size of the picture it belongs to, and which pointer is shown. Where each may have a size of
// its own, a hidden one keeps its canvas until it is seen again: a list keeps its line, the map its place.
void ScreenStack::lay_out() {
    const std::size_t base = visible_base();
    render::Size picture = kScreenSize;
    BoxScale boxes;
    bool chosen = false;
    bool other = false;
    for (std::size_t i = 0; i < screens_.size(); ++i) {
        Screen& s = *screens_[i];
        if (i == 0 || s.opaque()) {
            picture = picture_of(s);
            chosen = at_chosen(s);
            boxes = BoxScale::over(picture, chosen ? chosen_.box_factor : 1);
            other = chosen_.other_canvases && i < base;
        }
        if (!other) {
            s.set_canvas(picture, boxes, chosen);
        }
        s.set_system_pointer(system_pointer_);
        s.set_pointer_size(pointer_size_);
    }
}

void ScreenStack::push(std::unique_ptr<Screen> screen) {
    if (!screen) {
        return;
    }
    OPENMOO2_LOG_INFO("ui", "screen '{}' opened ({} open)", screen->name(), screens_.size() + 1);
    for (const auto& below : screens_) {
        below->other_opens();
        if (!original()) {
            below->press_lost();  // Remake: a button held now is let go up there
        }
    }
    screens_.push_back(std::move(screen));
    screens_.back()->set_remake_input(!original());  // it may be asked for its fields before the first input
    fresh_ = screens_.back().get();
    window_changed();
    holding_ = false;
    kept_.reset();
    slide_.reset();
    lay_out();
}

std::int32_t ScreenStack::fade_step() const noexcept {
    // Step 1 shows at once, then one more every 12 / 7 ticks (two frames of 70 Hz at 60 ticks a second).
    return std::min(kFadeSteps, 1 + fade_ticks_ * 7 * fade_speed_ / 1200);
}

// The step of a running fade: 0 black, kFadeSteps full.
std::int32_t ScreenStack::fade_level() const noexcept {
    switch (phase_) {
        case Phase::out:
            return kFadeSteps - fade_step();
        case Phase::in:
            return fade_step();
        case Phase::none:
            break;
    }
    return kFadeSteps;
}

void ScreenStack::hold_key(const InputEvent& arrow) {
    if (is_arrow(arrow.key) && last_down_ == arrow.key && last_down_at_ == ticks_ && !original() && !finished()) {
        walk_ = Walk{.arrow = arrow, .window = window_, .next = ticks_ + kWalkFirst};
    }
}

// The next step of an arrow that is held goes the way of a press, so it can do no more than one.
void ScreenStack::walk_on() {
    if (!walk_) {
        return;
    }
    Walk walk = *walk_;
    if (walk.window != window_ || original() || !mark_allowed_ || !screens_.back()->walks_on()) {
        let_go();
        return;
    }
    if (ticks_ < walk.next) {
        return;
    }
    handle(walk.arrow);
    walk.next = ticks_ + walk_pause(++walk.steps);
    walk_ = walk;
}

// One input. In the Remake Enter and Space must be meant for what stands there now.
void ScreenStack::handle(const InputEvent& event) {
    if (event.type != InputEvent::Type::mouse_move) {
        let_go();
    }
    if (event.type == InputEvent::Type::key_down) {
        last_down_ = event.key;
        last_down_at_ = ticks_;
    }
    if (event.type != InputEvent::Type::key_down) {
        mouse_at_ = event.pos;  // also during a fade, which passes nothing on
    }
    if (event.type == InputEvent::Type::mouse_down) {
        down_.at(static_cast<std::size_t>(event.button)) = true;
        // What the first click of a series found, also when that click itself comes too soon (answers_unread).
        if (event.button == MouseButton::left && event.clicks <= 1 && !screens_.empty()) {
            asked_at_first_ = asked_now();
        }
    } else if (event.type == InputEvent::Type::mouse_up &&
               !std::exchange(down_.at(static_cast<std::size_t>(event.button)), false)) {
        return;
    }
    if (finished() || phase_ != Phase::none) {
        return;
    }
    if (too_soon(event)) {
        return;
    }
    if (event.type == InputEvent::Type::key_down && key_waits()) {
        if (kept_keys_.size() < kKeptKeys) {
            kept_keys_.push_back(event);
        }
        return;
    }
    if (original() && event.type == InputEvent::Type::key_down) {
        pass_key(event);
        return;
    }
    if (clicking_ || original()) {
        pass_on(event);
        return;
    }
    if (event.type != InputEvent::Type::key_down) {
        pass_on(event);
        if (event.type != InputEvent::Type::mouse_move) {
            look_again();
        }
        return;
    }
    const bool explains = mark_explains(event) && !screens_.back()->takes_text() &&
                          (!fields_now().places.empty() || screens_.back()->lit_point());
    const Screen& top = *screens_.back();
    const bool held = holding_ || slide_;
    if ((explains && !mark_allowed_) ||
        (mark_explains(event) && held && !top.takes_lines() && !top.stops_at_any_press())) {
        return;  // the mark explains nothing now, and the window would take the press for Enter (#2687)
    }
    if (mark_explains(event) && !explains && !top.takes_lines() && !top.stops_at_any_press() &&
        (!top.takes_text() || fields_now().chosen)) {
        return;  // nothing here has an explanation, and what the window has lit must not be pressed (#2557)
    }
    const bool types =
        (event.key == Key::space && top.takes_text()) || (event.key == Key::enter && event.shift && top.takes_lines());
    if (!types && ((event.key == Key::enter && !explains) || event.key == Key::space)) {
        press(event);
        counts_ = false;
        return;
    }
    counts_ = false;
    rest_.moved();
    steps_.reset();
    const bool pages =
        event.key == Key::home || event.key == Key::end || event.key == Key::page_up || event.key == Key::page_down;
    const MarkFields now = pages ? fields_now() : MarkFields{};
    moving_ = mark_step(event).has_value() || now.list || now.jumps;  // through a long list the mark goes along
    pass_on(event);
    moving_ = false;
    look_again();
}

// Enter and Space go on only when what they press has stood there for the rest time. That holds for every window, with
// and without places, and for the questions inside of one.
void ScreenStack::press(const InputEvent& event) {
    follow_mark();
    look_again();
    if (finished() || phase_ != Phase::none) {
        return;
    }
    const bool shows_mark = !by_keys_ && mark_presses(event) && !holding_ && !slide_ &&
                            !screens_.back()->takes_text() && !fields_now().places.empty() &&
                            !fields_now().anywhere;  // there the first key presses at once
    const bool stops = screens_.back()->stops_at_any_press();
    if (!stops) {
        stops_from_ = ticks_ + kMarkRestTicks;
    }
    if (!shows_mark && !counts_ && steps_ != event.key && (stops ? ticks_ < stops_from_ : rest_.too_soon(ticks_))) {
        OPENMOO2_LOG_DEBUG("ui", "screen '{}': a key pressed too soon does nothing", screens_.back()->name());
        by_keys_ = true;
        return;
    }
    steps_.reset();
    const Pressed before = what_is_pressed();
    pass_on(event);
    if (finished() || original()) {
        return;
    }
    look_again();
    const Pressed after = what_is_pressed();
    if (shows_mark || !(after.sight == before.sight)) {
        return;  // it has its rest already
    }
    if (!after.sight.places) {  // the window does not say what a second press would do
        rest_.pressed(ticks_, screens_.back()->reads_on());
        steps_ = after.line && after.line == before.line ? std::optional{event.key} : std::nullopt;
    } else if (after.step && after.step == before.step) {
        return;  // a player steps here as fast as he likes
    } else if (after == before) {
        rest_.pressed(ticks_, true);
    } else {
        begin_rest();
    }
}

// The places of the top screen, none while the mark may not be shown.
MarkFields ScreenStack::fields_now() const {
    return mark_allowed_ ? screens_.back()->mark_fields() : MarkFields{};
}

ScreenStack::Sight ScreenStack::sight_of(const MarkFields& fields) const {
    const Screen& top = *screens_.back();
    return {.window = window_,
            .name = std::string{top.name()},
            .page = top.shown_page(),
            .forgotten = top.marks_forgotten(),
            .text = top.takes_text(),
            .places = !fields.places.empty(),
            .anywhere = fields.anywhere};
}

ScreenStack::Pressed ScreenStack::what_is_pressed() const {
    MarkFields fields = fields_now();
    const Screen& top = *screens_.back();
    Pressed out;
    out.sight = sight_of(fields);
    if (fields.places.empty()) {
        out.line = top.stepped_line();
    } else {
        out.mark = place_of_mark(top, fields);
        if (std::ranges::find(fields.steps, fields.places[*out.mark]) != fields.steps.end()) {
            out.step = fields.places[*out.mark];
        }
        out.places = std::move(fields.places);
        out.names = std::move(fields.names);
    }
    return out;
}

void ScreenStack::window_changed() noexcept {
    told_ = nullptr;
    ++window_;
    begin_rest();
}

void ScreenStack::begin_rest() noexcept {
    steps_.reset();
    rest_.begin(ticks_, !screens_.empty() && screens_.back()->reads_on());
}

bool ScreenStack::keys_held_back() const {
    const bool held = down_[static_cast<std::size_t>(MouseButton::left)] && field_under_pointer();
    return original() && (held || screens_.back()->only_works() || scene_just_ended());
}

bool ScreenStack::field_under_pointer() const {
    const Screen& top = *screens_.back();
    const render::Point at = mouse_at_ ? unzoomed(*mouse_at_) : pointer_;
    const render::Point p = top.in_frame(at);
    if (const auto live = top.live_box();
        live && screens_.size() > 1 && !live->box.contains(p) && !top.takes_beside(p)) {
        const Screen& below = *screens_[screens_.size() - 2];
        return below.has_field_at(below.in_frame(at));
    }
    return top.has_field_at(p);
}

void ScreenStack::pass_key(const InputEvent& event) {
    const std::uint64_t before = window_;
    pass_on(event);
    if (window_ != before && down_[static_cast<std::size_t>(MouseButton::left)] && !finished() &&
        phase_ == Phase::none && waits_everywhere()) {
        hold_here();
    }
}

bool ScreenStack::key_waits() const {
    return keys_held_back() || (original() && !kept_keys_.empty());
}

void ScreenStack::give_kept_key(std::uint64_t stood) {
    if (kept_keys_.empty() || window_ != stood || finished() || phase_ != Phase::none || keys_held_back()) {
        return;
    }
    const InputEvent event = kept_keys_.front();
    OPENMOO2_LOG_DEBUG("ui", "screen '{}': a key that waited counts now", screens_.back()->name());
    if (kept_key_) {
        giving_key_ = true;
        kept_key_(event);
        giving_key_ = false;
    }
    kept_keys_.erase(kept_keys_.begin());
    pass_key(event);
}

void ScreenStack::look_again(bool ask) {
    if (finished() || phase_ != Phase::none || original()) {
        return;
    }
    ask = ask || window_ != seen_.window;
    Sight now = sight_of(ask ? fields_now() : MarkFields{});
    if (ask) {
        places_now_ = now.places;
        anywhere_now_ = now.anywhere;
    } else {
        now.places = places_now_;
        now.anywhere = anywhere_now_;
    }
    if (!(now == seen_)) {
        seen_ = std::move(now);
        begin_rest();
    }
}

// Zoom and frame offsets, keys, help, buttons that act on release, then the top screen.
void ScreenStack::pass_on(const InputEvent& event) {
    if (finished() || phase_ != Phase::none) {
        return;
    }
    screens_.back()->set_remake_input(!original());
    screens_.back()->set_text_tools(text_tools_ && !original() ? text_tools_() : nullptr);
    InputEvent e = event;
    if (e.type != InputEvent::Type::key_down && !clicking_) {
        const bool moved = e.type != InputEvent::Type::mouse_move || (e.pos != hand_ && !e.rests);
        hand_ = e.pos;
        if (by_keys_ && !moved) {
            if (marked_place()) {
                return;  // the hand rests: the mark stays
            }
        } else if (std::exchange(by_keys_, false)) {
            OPENMOO2_LOG_DEBUG("ui", "screen '{}': the mouse takes the mark away", screens_.back()->name());
            told_ = nullptr;
            if (e.type != InputEvent::Type::mouse_move) {
                point_at(hand_);
                if (finished() || phase_ != Phase::none) {
                    return;
                }
            }
        }
    }
    // Pointer places become the top screen's pixels; a key may count as a click of the original.
    by_mouse_ = e.type != InputEvent::Type::key_down && !clicking_;
    if (e.type != InputEvent::Type::key_down) {
        raw_pointer_ = e.pos;
        e.pos = unzoomed(e.pos);
        pointer_ = e.pos;
        e.pos = screens_.back()->in_frame(e.pos);
    } else if (original_keys_ && original_keys_()) {
        const Screen::KeyUse use = screens_.back()->original_key_use(e);
        if (use == Screen::KeyUse::click) {
            OPENMOO2_LOG_DEBUG("ui", "screen '{}': key counts as a click at the pointer", screens_.back()->name());
            InputEvent click;
            click.pos = raw_pointer_;
            click.button = MouseButton::left;
            click.type = InputEvent::Type::mouse_down;
            pass_on(click);
            click.type = InputEvent::Type::mouse_up;
            pass_on(click);
        }
        if (use != Screen::KeyUse::own) {
            return;
        }
    } else if (mark_key(e)) {
        return;
    }
    // A box that is pulled aside has the mouse for itself until its button is let go: no help opens, and no button is
    // clicked where the pointer is then, in Classic either (#986, docs/re/star-system-popup.md "Interaction").
    if (e.type != InputEvent::Type::key_down && screens_.back()->holds_map()) {
        if (e.type == InputEvent::Type::mouse_up && e.button == MouseButton::left) {
            slide_.reset();
        }
        apply(screens_.back()->handle(e));
        return;
    }
    const bool button_event = e.type == InputEvent::Type::mouse_down || e.type == InputEvent::Type::mouse_up;
    if (original() && button_event && e.button == MouseButton::middle) {
        return;  // the original does not know it (docs/re/input-fields.md, #2437)
    }
    // The help areas come before everything else a right click does (docs/re/help-areas.md).
    // Not during a drag: the box would get the release of the left button, and the screen would go on dragging.
    const bool dragging = slide_ && screens_.back()->drag_from(*slide_);
    // Another button pressed while one is held takes neither that click away nor ends a drag; its release is dropped
    // with it (Classic: seen in the original on a star and on GAME, #2437).
    if (e.button != MouseButton::left && button_event) {
        bool& dropped = dropped_.at(static_cast<std::size_t>(e.button));
        if (e.type == InputEvent::Type::mouse_down) {
            dropped = holding_ || (original() ? slide_.has_value() : dragging);
            if (dropped) {
                return;
            }
        } else if (std::exchange(dropped, false)) {
            return;
        }
    }
    // As a quick second click of the left button over a film (below): it counts only when it is held for longer.
    if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::right &&
        scene_ended_within(scene_press_wait_)) {
        OPENMOO2_LOG_DEBUG("ui", "screen '{}': a right click that comes too soon after a film",
                           screens_.back()->name());
        right_from_ = nullptr;
        early_right_ = true;
        return;
    }
    if (help_ && e.type == InputEvent::Type::mouse_down && e.button == MouseButton::right && !dragging) {
        if (open_help(e.pos)) {
            return;
        }
    }
    if (original() && button_event && e.button == MouseButton::right && right_waits(e)) {
        return;
    }
    // A double click on a RETURN that lies over TURN would end the turn, as in the original: not in the Remake.
    if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left) {
        const bool ends = !clicking_ && ignores_click(pointer_);
        const bool unread = answers_unread(e);
        swallow_release_ = ends || unread;
        if (swallow_release_) {
            OPENMOO2_LOG_DEBUG("ui", "screen '{}': a second click is ignored, it would {}", screens_.back()->name(),
                               ends ? "end the turn" : "answer a question not read yet");
            return;
        }
    } else if (e.type == InputEvent::Type::mouse_up && e.button == MouseButton::left &&
               std::exchange(swallow_release_, false)) {
        return;
    }
    // Classic: a click that has ended a film or a scene does nothing in the window that follows (take_scene_press).
    if (e.type == InputEvent::Type::mouse_up && e.button == MouseButton::left && std::exchange(scene_press_, {}) &&
        original() && waits_everywhere()) {
        slide_.reset();
        return;
    }
    // The second click of a double click over a film as well, unless it is held for longer.
    if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left &&
        scene_ended_within(scene_press_wait_)) {
        OPENMOO2_LOG_DEBUG("ui", "screen '{}': a click that comes too soon after a film", screens_.back()->name());
        scene_press_ = scene_end_;
        holding_ = false;
        kept_.reset();
        slide_.reset();
        return;
    }
    // The original's buttons wait for the release and act where the pointer is then (docs/re/input-fields.md).
    if (e.type == InputEvent::Type::mouse_down) {
        const auto pressed = e.button == MouseButton::left ? button_at(pointer_) : std::nullopt;
        holding_ = pressed && !pressed->button.own;
        kept_.reset();
        if (e.button == MouseButton::left) {
            slide_ = holding_ ? std::nullopt : std::optional{e.pos};
            fields_at_press_ = button_fields();
            message_at_press_ = message_open();
            scene_press_ = original() && !waits_everywhere() ? std::optional{ticks_} : std::nullopt;
            held_from_ = pointer_;
            slide_screen_ = screens_.back().get();
            on_bar_ = original() && !holding_ && screens_.back()->press_use(e.pos, e.button) == PressUse::follows;
        }
        if (holding_) {
            held_field_ = pressed->button.field;
            held_asked_ = asked_now();
            note_kept();
            InputEvent moved = e;
            moved.type = InputEvent::Type::mouse_move;
            apply(screens_.back()->handle(moved));
            return;
        }
    } else if (e.type == InputEvent::Type::mouse_up && e.button == MouseButton::left && holding_) {
        release_held(e);
        return;
    } else if (e.type == InputEvent::Type::mouse_up && e.button == MouseButton::left && slide_) {
        // A press beside every button: the screen ends what it began, then the button under the pointer is clicked.
        const Screen* const clicked = screens_.back().get();
        const bool slid = slide_screen_ == clicked;
        const render::Point press = *slide_;
        slide_.reset();
        const bool dragged = !original() && slid && clicked->drag_from(press);
        apply(screens_.back()->handle(e));
        if (slid && !dragged && !finished() && phase_ == Phase::none && screens_.back().get() == clicked) {
            // A button the screen follows itself has had both ends of a click on it: no second one.
            const auto under = button_at(pointer_);
            // Nor one that the press itself has brought: a question under the finger, the window behind a warning. One
            // click is one step, as in the original.
            // Classic only where the press met no field at all and for a message this click has opened: the red boxes
            // of the planets list (#2054) and of the ship design (#2437) stay, seen in the original.
            const bool appeared =
                under &&
                (original() ? fields_at_press_.empty() || (message_open() && !message_at_press_)
                            : std::ranges::find(fields_at_press_, under->button.field) == fields_at_press_.end());
            if (under && !appeared && !(under->button.own && under->button.field.contains(press))) {
                click_at_pointer(e);
            }
        }
        return;
    } else if (e.type == InputEvent::Type::mouse_move && takes_bar(e)) {
        return;
    } else if (e.type == InputEvent::Type::mouse_move && holding_) {
        note_kept();
        if (const auto from = button_at(held_from_); from && from->button.still) {
            return;
        }
    }
    const Screen* const top = screens_.back().get();
    const bool typing = e.type == InputEvent::Type::key_down && top->takes_text();
    const bool scene = original() && e.type == InputEvent::Type::mouse_down && !waits_everywhere();
    apply(screens_.back()->handle(e));
    if (scene && !finished() && waits_everywhere()) {
        scene_end_ = ticks_;  // this press has ended the film or scene
        early_right_ = e.button == MouseButton::right;
        scene_wait_ = early_right_ ? kSceneEndTicksRight : kSceneEndTicks;
        scene_press_wait_ = early_right_ ? kSceneEndTicksRight : kScenePressTicks;
        scene_held_wait_ = early_right_ ? kSceneEndTicksRight : kSceneHeldTicks;
    }
    // Remake: the wheel has moved what lies under a resting pointer.
    if (e.type == InputEvent::Type::mouse_wheel && !original() && !finished() && phase_ == Phase::none &&
        screens_.back().get() == top) {
        InputEvent look = e;
        look.type = InputEvent::Type::mouse_move;
        look.wheel = look.wheel_part = 0;
        look.rests = true;
        apply(screens_.back()->handle(look));
    }
    // A key that has led out of a text in the same window lights the place it has come to.
    if (typing && !by_keys_ && mark_allowed_ && !original() && !finished() && phase_ == Phase::none &&
        screens_.back().get() == top && !top->takes_text()) {
        const MarkFields fields = top->mark_fields();
        by_keys_ = fields.places.empty() && fields.chosen;
    }
}

bool ScreenStack::takes_bar(const InputEvent& moved) {
    if (!original() || on_bar_ || !(holding_ || slide_) || slide_screen_ != screens_.back().get() ||
        screens_.back()->press_use(moved.pos, MouseButton::left) != PressUse::follows) {
        return false;
    }
    OPENMOO2_LOG_DEBUG("ui", "screen '{}': the held button takes hold of a bar", screens_.back()->name());
    on_bar_ = true;
    holding_ = false;
    kept_.reset();
    slide_ = moved.pos;
    InputEvent press = moved;
    press.type = InputEvent::Type::mouse_down;
    press.button = MouseButton::left;
    apply(screens_.back()->handle(press));
    return true;
}

bool ScreenStack::right_waits(const InputEvent& event) {
    const Screen* const top = screens_.back().get();
    if (event.type == InputEvent::Type::mouse_down) {
        const bool waits =
            !top->stops_at_any_press() && top->press_use(event.pos, MouseButton::right) == PressUse::waits;
        right_from_ = waits ? top : nullptr;
        return right_from_ != nullptr;
    }
    if (std::exchange(right_from_, nullptr) != top) {
        return false;
    }
    if (top->press_use(event.pos, MouseButton::right) == PressUse::waits) {
        click_at_pointer(event);
    }
    return true;
}

std::optional<ScreenStack::Asked> ScreenStack::asked_now() const {
    const Screen& top = *screens_.back();
    const auto question = top.binding_question();
    if (!question) {
        return std::nullopt;
    }
    return Asked{.window = window_, .page = top.shown_page(), .question = *question};
}

// The first click of a series says what the player meant; a double or triple click has no other target.
bool ScreenStack::answers_unread(const InputEvent& press) const {
    if (original() || clicking_ || press.clicks <= 1) {
        return false;
    }
    const std::optional<Asked> now = asked_now();
    return now && now != asked_at_first_;
}

// Playing without a mouse: a key moves the mark or presses the marked place.
bool ScreenStack::mark_key(const InputEvent& event) {
    const Screen& top = *screens_.back();
    const auto step = mark_step(event);
    const bool presses = mark_presses(event);
    const bool plain = !event.ctrl && !event.alt;
    const bool explains = mark_explains(event);
    const bool ends = plain && (event.key == Key::home || event.key == Key::end);
    const bool pages = ends || (plain && (event.key == Key::page_up || event.key == Key::page_down));
    const bool back = plain && event.key == Key::escape;
    // While a mouse button is held the mark presses nothing. A window that binds must not get the key either: it would
    // take a choice of its own where the mark stands on the refusal (#2272).
    if (presses && (holding_ || slide_) && mark_allowed_ && !original() && top.binding_question() &&
        !top.mark_fields().places.empty()) {
        return true;
    }
    if (!(step || presses || explains || pages || back) || !mark_allowed_ || holding_ || slide_) {
        return false;
    }
    if (top.takes_text()) {  // a list under a text field: the arrows are the window's, and light its line
        const bool tab = step == MarkStep::next || step == MarkStep::previous;  // may lead into a list first
        const MarkFields fields = top.mark_fields();
        by_keys_ = by_keys_ || (fields.places.empty() && (tab || ((step || pages) && fields.chosen)));
        return false;
    }
    const MarkFields fields = top.mark_fields();
    if (step && event.shift && event.key != Key::tab && !fields.areas.empty()) {
        return false;  // moves the map itself
    }
    if (fields.anywhere && (presses || back)) {
        by_keys_ = true;
        follow_mark();
        press_place({0, 0, top.frame_size().w, top.frame_size().h});
        return true;
    }
    if (back) {
        return false;
    }
    if (pages && fields.jumps && !fields.list && !fields.places.empty()) {
        by_keys_ = true;
        follow_mark();
        if (!finished() && phase_ == Phase::none && screens_.back().get() == &top) {
            screens_.back()->jump_mark(event.key);
            follow_mark();
        }
        return true;
    }
    if (pages && fields.list && !fields.places.empty()) {
        by_keys_ = true;
        follow_mark();
        turn_list(event.key, top.mark_fields());
        return true;
    }
    if (pages) {
        if (ends || fields.chosen) {
            by_keys_ = by_keys_ || fields.chosen;
            return false;
        }
        const auto& place = event.key == Key::page_up ? fields.page_up : fields.page_down;
        if (!place) {
            return false;
        }
        by_keys_ = true;
        follow_mark();
        press_place(*place);
        return true;
    }
    if (const auto lit = explains && fields.places.empty() ? top.lit_point() : std::nullopt) {
        by_keys_ = true;
        explain_lit(*lit);
        return true;
    }
    if (fields.places.empty()) {  // the window's own key; the next window has its mark at once
        by_keys_ = true;
        return false;
    }
    if (!by_keys_) {  // the first key only shows the mark
        by_keys_ = true;
        if ((fields.own_light || fields.at_once) &&
            step) {  // the window has shown it from the start: from there the key moves at once
            mark_place(fields, fields.first);
            follow_mark();
            move_mark(*step);
            return true;
        }
        follow_mark();
        if (presses) {
            rest_.pressed(ticks_);
        }
        return true;
    }
    follow_mark();
    if (finished() || phase_ != Phase::none || screens_.back().get() != &top) {
        return true;
    }
    const std::size_t at = place_of_mark(top, fields);
    if (step) {
        move_mark(*step);
    } else if (explains) {
        const render::Rect& own = fields.places[at];
        const render::Point spot = top.explained_at({own.x + own.w / 2, own.y + own.h / 2});
        if (!top.left_by_right_click(spot)) {
            OPENMOO2_LOG_DEBUG("ui", "screen '{}': key explains place {}", top.name(), at);
            // Where a help text belongs but none can be shown, the click would be the window's, and may close it.
            if (!open_help(spot) && !top.help().record_at(spot)) {
                press_place({spot.x, spot.y, 1, 1}, MouseButton::right);
            }
        }
    } else {
        OPENMOO2_LOG_DEBUG("ui", "screen '{}': key presses place {} of {}", top.name(), at, fields.places.size());
        press_place(fields.places[at]);
    }
    return true;
}

void ScreenStack::mark_place(const MarkFields& fields, std::size_t place) {
    screens_.back()->set_marked(place, fields.names.empty() ? std::nullopt : std::optional{fields.names[place]},
                                fields.places[place]);
}

// The next place that way. At the last line in sight a longer list moves on by one line; at its true end the mark goes
// round, and the list with it.
void ScreenStack::move_mark(MarkStep step) {
    Screen& top = *screens_.back();
    MarkFields fields = top.mark_fields();
    std::size_t at = place_of_mark(top, fields);
    if (!fields.areas.empty() && move_in_areas(step, fields)) {
        return;
    }
    // In a window with areas only the places of this one count; a list lies in one of them.
    const std::size_t area = fields.areas.empty() ? 0 : fields.area_of(at);
    const auto here = [&top, area] {
        MarkFields all = top.mark_fields();
        return area < all.areas.size() ? all.inside(area) : all;
    };
    fields = here();
    at = place_of_mark(top, fields);
    const bool down = step == MarkStep::down || step == MarkStep::next;
    if (step == MarkStep::left || step == MarkStep::right || !fields.list) {
        mark_place(fields, next_place(fields.places, at, step));
        follow_mark();
        return;
    }
    if (fields.in_list(at) && fields.last_line(at, step) && top.scroll_list(down ? 1 : -1) != 0) {
        const render::Rect stood = fields.places[at];
        const std::int64_t name = fields.names[at];
        fields = here();
        if (const auto still = fields.named(name)) {
            at = next_place(fields.places, *still, step);
        } else {
            at = fields.nearest_in_list(stood);  // a list of one line
        }
        mark_place(fields, at);
        follow_mark();
        return;
    }
    const render::Rect from = fields.places[at];
    at = next_place(fields.places, at, step);
    const bool round = down ? fields.places[at].y < from.y : fields.places[at].y > from.y;
    if (round && fields.in_list(at) && step != MarkStep::next && step != MarkStep::previous &&
        top.scroll_list(down ? -kWholeList : kWholeList) != 0) {
        fields = here();
        at = fields.end_of_list(from, !down);
    }
    mark_place(fields, at);
    follow_mark();
}

// Tab goes to the next area, to the place where the mark stood there last. An arrow can be the area's own (ZOOM) or the
// window's (from star to star); else it goes on in move_mark. True when that was all.
bool ScreenStack::move_in_areas(MarkStep step, const MarkFields& fields) {
    Screen& top = *screens_.back();
    const std::size_t area = fields.area_of(place_of_mark(top, fields));
    if (step == MarkStep::next || step == MarkStep::previous) {
        const std::size_t count = fields.areas.size();
        const std::size_t to = (area + (step == MarkStep::next ? 1 : count - 1)) % count;
        const auto stood = top.area_mark(to);
        const auto still = stood ? fields.named(*stood) : std::nullopt;
        mark_place(fields, still && fields.area_of(*still) == to ? *still : fields.areas[to].first);
        OPENMOO2_LOG_DEBUG("ui", "screen '{}': the mark goes to area {} of {}", top.name(), to, count);
        follow_mark();
        return true;
    }
    const auto& own = step == MarkStep::up     ? fields.areas[area].up
                      : step == MarkStep::down ? fields.areas[area].down
                                               : std::nullopt;
    if (own) {
        press_place(*own);
        told_at_ = kFarOff;  // the pointer is told of the mark again
        follow_mark();
        return true;
    }
    if (top.walk_mark(step)) {
        follow_mark();
        return true;
    }
    return false;
}

// A page or the whole way; the mark stays at its height, and goes to the last line when the list is at its end.
void ScreenStack::turn_list(Key key, MarkFields fields) {
    Screen& top = *screens_.back();
    const bool down = key == Key::page_down || key == Key::end;
    const bool whole = key == Key::home || key == Key::end;
    const std::size_t at = place_of_mark(top, fields);
    const bool on_line = fields.in_list(at);
    const render::Rect stood = fields.places[at];
    const std::int32_t lines = whole ? kWholeList : std::max(fields.lines, std::int32_t{1});
    const std::int32_t moved = top.scroll_list(down ? lines : -lines);
    OPENMOO2_LOG_DEBUG("ui", "screen '{}': list moved by {} lines", top.name(), moved);
    if (on_line) {
        fields = top.mark_fields();
        mark_place(fields, whole || moved == 0 ? fields.end_of_list(stood, down) : fields.nearest_in_list(stood));
    }
    follow_mark();
}

// Opens the help text of a point of the top screen; false = it has none, or it cannot be shown.
bool ScreenStack::open_help(render::Point at) {
    const ScreenHelp areas = screens_.back()->help();
    const auto record = areas.record_at(at);
    auto box = record && help_ ? help_(*record, areas.look) : nullptr;
    if (!box) {
        return false;
    }
    OPENMOO2_LOG_DEBUG("ui", "help record {} of screen '{}'", *record, screens_.back()->name());
    push(std::move(box));
    return true;
}

// A right click at a point of the top screen, without moving the pointer: the window goes on lighting what it lit.
void ScreenStack::explain_lit(render::Point at) {
    if (open_help(at)) {
        return;
    }
    InputEvent click;
    click.type = InputEvent::Type::mouse_down;
    click.button = MouseButton::right;
    click.pos = at;
    click.by_mark = true;
    apply(screens_.back()->handle(click));
}

// Sends the click the way of the mouse, so no rule of a screen has a second way.
void ScreenStack::press_place(const render::Rect& own, MouseButton button) {
    const std::size_t open = screens_.size();
    const Screen* const clicked = screens_.back().get();
    InputEvent click;
    click.pos = shown_at(clicked->in_picture(render::Point{own.x + own.w / 2, own.y + own.h / 2}));
    click.button = button;
    click.by_mark = true;
    clicking_ = true;  // a key was meant: the guard against a second click does not count, for its sound neither
    if (mark_press_ && button == MouseButton::left) {
        mark_press_(click.pos);
    }
    for (const auto type : {InputEvent::Type::mouse_move, InputEvent::Type::mouse_down, InputEvent::Type::mouse_up}) {
        click.type = type;
        pass_on(click);
        if (finished() || phase_ != Phase::none || screens_.size() != open || told_ == nullptr ||
            screens_.back().get() != clicked) {
            break;  // what opens with the press knows nothing of its release
        }
    }
    clicking_ = false;
    holding_ = false;
    kept_.reset();
    slide_.reset();
    right_from_ = nullptr;
    on_bar_ = false;
    swallow_release_ = false;
    follow_mark();
}

void ScreenStack::point_at(render::Point at, bool by_mark) {
    InputEvent moved;
    moved.by_mark = by_mark;
    moved.type = InputEvent::Type::mouse_move;
    moved.pos = at;
    moved.rests = !by_mark;  // no hand has moved
    const bool was = std::exchange(clicking_, true);
    pass_on(moved);
    clicking_ = was;
}

// After every step and key: a window that has come up gets the mark, one without places the real pointer.
void ScreenStack::follow_mark() {
    if (!by_keys_ || clicking_ || finished() || phase_ != Phase::none) {
        return;
    }
    if (original()) {  // another game was opened: Classic has no mark
        by_keys_ = false;
        return;
    }
    Screen& top = *screens_.back();
    MarkFields fields = mark_allowed_ ? top.mark_fields() : MarkFields{};
    const bool sorted = top.take_sorted();
    const bool again = top.take_tell_again();
    if (sorted && told_ == &top && top.marked_name() && !fields.places.empty() && !fields.named(*top.marked_name()) &&
        top.show_entry(*top.marked_name())) {
        fields = top.mark_fields();
    }
    places_now_ = !fields.places.empty();
    anywhere_now_ = fields.anywhere;
    if (fields.places.empty()) {
        told_at_ = kFarOff;  // its places come back: it hears of the mark again
        if (std::exchange(told_, &top) != &top && raw_pointer_ != hand_) {
            point_at(hand_);
        }
        return;
    }
    const std::size_t place = place_of_mark(top, fields);
    mark_place(fields, place);
    if (!fields.areas.empty()) {
        top.note_area(fields.area_of(place), fields.names[place]);
    }
    const render::Rect& own = fields.places[place];
    const render::Point at = shown_at(top.in_picture(render::Point{own.x + own.w / 2, own.y + own.h / 2}));
    if (told_ == &top && told_at_ != kFarOff) {
        const bool same_name = told_name_ == top.marked_name();
        if (!sorted && !again && told_at_ == at && same_name) {
            return;
        }
        if (!moving_ && !(same_name && told_name_)) {
            begin_rest();  // the mark stands on something else, and the player has not taken it there
        }
    }
    told_ = &top;
    told_name_ = top.marked_name();
    told_at_ = at;
    point_at(at, true);
}

std::optional<render::Rect> ScreenStack::marked_place() const {
    if (!by_keys_ || !mark_allowed_ || original() || screens_.empty() || !screens_.back()->marked()) {
        return std::nullopt;
    }
    const MarkFields fields = screens_.back()->mark_fields();
    if (fields.places.empty()) {
        return std::nullopt;
    }
    return fields.places[place_of_mark(*screens_.back(), fields)];
}

// The button at a place: of the top screen, else of the screen below a live box.
std::optional<ScreenStack::Held> ScreenStack::button_at(render::Point at) const {
    const auto search = [at](const Screen& s) -> std::optional<Held> {
        const render::Point p = s.in_frame(at);
        for (const HeldButton& b : s.held_buttons()) {
            if (b.field.contains(p)) {
                return Held{&s, b};
            }
        }
        return std::nullopt;
    };
    if (screens_.empty()) {
        return std::nullopt;
    }
    const Screen& top = *screens_.back();
    // An enlarged message inside the screen covers most of it: a click anywhere belongs to the message alone.
    if (access_look().large_boxes && top.inner_box()) {
        return Held{&top, held_everywhere()};
    }
    if (auto found = search(top)) {
        return found;
    }
    // Beside a live box the buttons of the screen below still work (the box passes the click on).
    if (const auto live = top.live_box();
        live && screens_.size() > 1 && !live->box.contains(top.in_frame(at)) && !top.takes_beside(top.in_frame(at))) {
        if (auto below = search(*screens_[screens_.size() - 2])) {
            return below;
        }
    }
    // Classic: every other place is a field as well, as in the original (#2437); but not in the note between turns that
    // go on by themselves, which stands too short for a release.
    if (original() && !top.stops_at_any_press() &&
        top.press_use(top.in_frame(at), MouseButton::left) == PressUse::waits) {
        return Held{&top, held_everywhere()};
    }
    return std::nullopt;
}

std::vector<render::Rect> ScreenStack::button_fields() const {
    const Screen& top = *screens_.back();
    std::vector<render::Rect> out;
    const auto add = [&out](const Screen& s) {
        for (const HeldButton& b : s.held_buttons()) {
            out.push_back(b.field);
        }
    };
    add(top);
    if (top.live_box() && screens_.size() > 1) {
        add(*screens_[screens_.size() - 2]);
    }
    const bool waits = original() && waits_everywhere();
    if (waits || (access_look().large_boxes && top.inner_box())) {
        out.push_back(held_everywhere().field);
    }
    return out;
}

bool ScreenStack::waits_everywhere() const {
    return screens_.back()->press_use(kFarOff, MouseButton::left) == PressUse::waits;
}

bool ScreenStack::message_open() const {
    return std::ranges::any_of(screens_.back()->held_buttons(),
                               [](const HeldButton& b) { return b.field.contains(kFarOff); });
}

bool ScreenStack::scene_just_ended() const {
    return scene_ended_within(scene_wait_);
}

// Classic: a press has ended a film or scene less than so many ticks ago, and a window with a field over all follows.
bool ScreenStack::scene_ended_within(std::int64_t ticks) const {
    return original() && scene_end_ && ticks_ - *scene_end_ < ticks && waits_everywhere();
}

void ScreenStack::take_scene_press() {
    if (!down_[static_cast<std::size_t>(MouseButton::left)]) {
        scene_press_.reset();  // let go during a fade
    }
    early_right_ = early_right_ && original() && down_[static_cast<std::size_t>(MouseButton::right)];
    if (early_right_ && !scene_ended_within(scene_held_wait_) &&
        waits_everywhere()) {  // still held: pressed for the window now
        early_right_ = false;
        InputEvent press;
        press.type = InputEvent::Type::mouse_down;
        press.button = MouseButton::right;
        press.pos = raw_pointer_;
        pass_on(press);
        return;
    }
    const std::int64_t wait = scene_press_ == scene_end_ ? scene_held_wait_ : kSceneEndTicks;
    if (!scene_press_ || !original() || ticks_ - *scene_press_ < wait || !waits_everywhere()) {
        return;
    }
    OPENMOO2_LOG_DEBUG("ui", "screen '{}': the button held since the scene before counts here",
                       screens_.back()->name());
    scene_press_.reset();
    hold_here();
}

void ScreenStack::hold_here() {
    slide_ = screens_.back()->in_frame(pointer_);
    slide_screen_ = screens_.back().get();
    held_from_ = pointer_;
    fields_at_press_ = button_fields();
    message_at_press_ = message_open();
    on_bar_ = false;
}

// Whether a click there ends the turn: on the top screen, or beside a live box, which passes the click on.
bool ScreenStack::turn_ends_at(render::Point at) const {
    const Screen& top = *screens_.back();
    if (top.ends_turn_at(top.in_frame(at))) {
        return true;
    }
    const auto live = top.live_box();
    if (!live || screens_.size() < 2 || live->box.contains(top.in_frame(at))) {
        return false;
    }
    const Screen& below = *screens_[screens_.size() - 2];
    return below.ends_turn_at(below.in_frame(at));
}

bool ScreenStack::ignores_click(render::Point at) const {
    return !original() && (ticks_ - closed_at_ < kSecondClickTicks || turn_rests()) && turn_ends_at(at);
}

// Remembers the last place over a button that stays chosen.
void ScreenStack::note_kept() {
    if (const auto held = button_at(pointer_); held && held->button.stays) {
        kept_ = pointer_;
    }
}

// Whether a drag of the screen's own began on another button.
bool ScreenStack::ends_drag(const Held& on) const {
    const auto from = original() ? std::nullopt : button_at(held_from_);
    return from && from->button.field != on.button.field && from->screen->drag_from(from->screen->in_frame(held_from_));
}

// The release that follows a press on a button.
void ScreenStack::release_held(InputEvent event) {
    holding_ = false;
    const auto kept = std::exchange(kept_, std::nullopt);
    const auto on = button_at(pointer_);
    const Screen* const clicked = screens_.back().get();
    // Remake: the button is gone, or asks something else (a key has closed a panel or a menu): the press is forgotten,
    // as after another size of the picture.
    const auto from = button_at(held_from_);
    if (!original() && (!from || from->button.field != held_field_ || asked_now() != held_asked_)) {
        OPENMOO2_LOG_DEBUG("ui", "screen '{}': changed under a held button, nothing clicked", screens_.back()->name());
        forget_press();
        return;
    }
    // A drag that began on a field of the screen's own (the map of a battle) does not click another button at its end.
    if (on && ends_drag(*on)) {
        OPENMOO2_LOG_DEBUG("ui", "screen '{}': release ends a drag, no button clicked", screens_.back()->name());
        apply(screens_.back()->handle(event));
        return;
    }
    if (kept && !(on && on->button.stays)) {  // the chosen one of a group counts wherever the button is let go
        InputEvent choice = event;
        choice.pos = clicked->in_frame(*kept);
        choice.off_group = true;
        const render::Point at = std::exchange(pointer_, *kept);
        click_at_pointer(choice);  // press and release: some screens act on the release
        pointer_ = at;
        if (finished() || phase_ != Phase::none || screens_.back().get() != clicked) {
            return;
        }
    }
    if (!on) {  // let go beside the button: nothing (else) happens
        OPENMOO2_LOG_DEBUG("ui", "screen '{}': button let go beside it, nothing clicked", screens_.back()->name());
        apply(screens_.back()->handle(event));
        return;
    }
    click_at_pointer(event);
}

// Press and release at the pointer, for as long as the clicked screen stays.
void ScreenStack::click_at_pointer(InputEvent event) {
    const Screen* const clicked = screens_.back().get();
    const std::size_t open = screens_.size();
    // Where the pointer is without the enlarged box, which may be gone after the click.
    const render::Point real = unzoomed(raw_pointer_) == pointer_ ? raw_pointer_ : pointer_;
    event.type = InputEvent::Type::mouse_down;
    event.pos = clicked->in_frame(pointer_);
    apply(screens_.back()->handle(event));
    if (!finished() && phase_ == Phase::none &&
        screens_.size() < open) {  // the screen below learns where the pointer is
        pointer_ = real;
        event.type = InputEvent::Type::mouse_move;
        event.pos = screens_.back()->in_frame(pointer_);
        apply(screens_.back()->handle(event));
        return;
    }
    if (finished() || phase_ != Phase::none || screens_.back().get() != clicked) {
        return;  // a screen that opens with the click knows nothing of its release
    }
    event.type = InputEvent::Type::mouse_up;
    event.pos = screens_.back()->in_frame(pointer_);
    apply(screens_.back()->handle(event));
}

// Tells every screen what lies on it, and whether the picture fades out.
void ScreenStack::tell_boxes() {
    for (std::size_t i = 0; i < screens_.size(); ++i) {
        screens_[i]->set_fading_out(phase_ == Phase::out);
        const std::size_t above = i + 1 == left_out() ? i + 2 : i + 1;
        screens_[i]->set_box_above(above < screens_.size() ? screens_[above].get() : nullptr);
    }
}

// The number of a hidden box between the map and a live window over it (F9 of Classic's map with a star box open): the
// map lies right below that window then. 0 = none, for the lowest screen is no box.
std::size_t ScreenStack::left_out() const {
    return hidden_ > 1 && hidden_ + 1 == screens_.size() && screens_.back()->live_box() ? hidden_ - 1 : 0;
}

// The screen below a live box goes on animating.
void ScreenStack::tick_under_box() {
    if (screens_.size() < 2) {
        return;
    }
    const Screen& top = *screens_.back();
    if (const auto live = top.live_box()) {
        tell_boxes();
        const bool on_box = live->box.contains(top.in_frame(pointer_));
        const std::size_t box = left_out();
        screens_[(box != 0 ? box : screens_.size() - 1) - 1]->tick_below(on_box ? std::nullopt
                                                                                : std::optional{pointer_});
    }
}

// A change asked for from outside; not during a fade or after quit.
void ScreenStack::request(Transition transition) {
    if (!finished() && phase_ == Phase::none) {
        apply(std::move(transition));
    }
}

// The topmost screen under the top one that has something to do does it; the change happens at its own place.
void ScreenStack::go_on_covered() {
    if (finished() || phase_ != Phase::none) {
        return;
    }
    for (std::size_t at = screens_.size() - 1; at-- > 0;) {
        Covered covered = screens_[at]->goes_on_covered();
        const Transition::Kind kind = covered.next.kind;
        if (covered.closes) {
            hidden_ = 0;
            while (screens_.size() > at + 1) {
                OPENMOO2_LOG_INFO("ui", "screen '{}' closed: the game goes on without it", screens_.back()->name());
                screens_.pop_back();
            }
            window_changed();
            holding_ = false;
            slide_.reset();
            return apply(std::move(covered.next));
        }
        if (kind == Transition::Kind::stay) {
            continue;
        }
        if (kind == Transition::Kind::restart || kind == Transition::Kind::quit) {
            return apply(std::move(covered.next));
        }
        OPENMOO2_LOG_INFO("ui", "screen '{}' goes on below '{}': {}", screens_[at]->name(), screens_.back()->name(),
                          covered.next.next ? covered.next.next->name() : "closed");
        const auto place = screens_.begin() + static_cast<std::ptrdiff_t>(at);
        if (covered.next.next) {
            covered.next.next->set_remake_input(!original());
        }
        if (kind == Transition::Kind::push) {
            screens_.insert(place + 1, std::move(covered.next.next));
        } else if (kind == Transition::Kind::replace) {
            *place = std::move(covered.next.next);
        } else if (kind == Transition::Kind::pop) {
            screens_.erase(place);
        }
        hidden_ = 0;
        lay_out();
        return;
    }
}

// Closes all screens and opens the given one.
void ScreenStack::reset(std::unique_ptr<Screen> base) {
    hidden_ = 0;
    while (!screens_.empty()) {
        screens_.pop_back();  // from the top: a popup may refer to the screen below it
    }
    phase_ = Phase::none;
    fade_ticks_ = 0;
    pending_ = {};
    window_changed();
    holding_ = false;
    kept_.reset();
    closed_at_ = -1000;
    swallow_release_ = false;
    OPENMOO2_LOG_DEBUG("ui", "all screens closed for a new first screen");
    push(std::move(base));
}

// Only a close by the mouse arms the guard against a second click.
void ScreenStack::note_closed() {
    if (by_mouse_) {
        closed_at_ = ticks_;
    }
}

// Before its first step a new screen hears where the mouse stands; with keys alone the mark says it (follow_mark).
void ScreenStack::tell_fresh() {
    Screen& top = *screens_.back();
    const bool fresh = std::exchange(fresh_, nullptr) == &top;
    const bool told = std::exchange(looked_, &top) == &top && !fresh;
    if (told || !mouse_at_ || by_keys_) {
        return;
    }
    const render::Point pointer = top.in_frame(unzoomed(*mouse_at_));
    if (fresh) {
        top.first_look(pointer);
    } else {
        top.look_back(pointer);
    }
}

// A step of the top screen. When it asks something else after it (Screen::binding_question), its buttons have changed
// without the player: a click or letter meant for those before does nothing (Remake, #2479).
void ScreenStack::tick_top() {
    const std::uint64_t window = window_;
    const std::optional<Asked> before = asked_now();
    apply(screens_.back()->tick());
    if (original() || finished() || phase_ != Phase::none || window != window_) {
        return;
    }
    if (const std::optional<Asked> now = asked_now(); now && now != before) {
        OPENMOO2_LOG_DEBUG("ui", "screen '{}': asks something else by itself, rests", screens_.back()->name());
        rest_window();
    }
}

// One clock tick: the fade, else the top screen.
void ScreenStack::tick() {
    ++ticks_;
    tick_access_clock();
    follow_mark();
    look_again(ticks_ % kLookTicks == 0);
    if (phase_ != Phase::none) {
        ++fade_ticks_;
        if (1 + fade_ticks_ * 7 * fade_speed_ / 1200 >
            kFadeSteps) {  // the last level (black / full) has been shown for a step
            fade_ticks_ = 0;
            if (phase_ == Phase::out) {
                const bool fade_in = pending_.fade_in;
                Transition t = std::move(pending_);
                pending_ = {};
                phase_ = fade_in ? Phase::in : Phase::none;
                carry_out(std::move(t));
            } else {
                phase_ = Phase::none;
            }
            begin_rest();  // only now the picture is whole
        }
        return;
    }
    if (finished()) {
        return;
    }
    walk_on();
    if (finished() || phase_ != Phase::none) {
        return;
    }
    take_scene_press();
    if (finished() || phase_ != Phase::none) {
        return;
    }
    tell_fresh();
    const std::uint64_t window = window_;
    if (animation_speed_ == 100 || !screens_.back()->scales_with_animation_speed()) {
        tick_under_box();
        tick_top();
        give_kept_key(window);
        return;
    }
    // Animation speed: the top screen gets animation_speed_ / 100 clock steps per tick (at most 8, so a very high
    // setting cannot stall a frame); a transition ends the burst.
    animation_credit_ += animation_speed_;
    for (int n = 0; n < 8 && animation_credit_ >= 100 && !finished() && phase_ == Phase::none; ++n) {
        animation_credit_ -= 100;
        const std::size_t depth = screens_.size();
        tick_under_box();
        tick_top();
        if (screens_.size() != depth) {
            animation_credit_ = 0;
            break;
        }
    }
    give_kept_key(window);
}

// Draws from the lowest visible screen upwards.
void ScreenStack::draw(Surface& surface) {
    lay_out();  // a chain of screens may have gone on to one that uses the canvas in another way
    surface.set_size(picture_size());
    if (screens_.empty()) {
        surface.fill(0);
        return;
    }
    tell_boxes();
    for (std::size_t i = visible_base(); i < screens_.size(); ++i) {
        if (i + 1 == hidden_ && i + 1 < screens_.size()) {
            continue;
        }
        Screen& s = *screens_[i];
        if (s.place_taken() && !s.opaque()) {
            continue;  // a page of settings stands in the place of this menu
        }
        if (s.opaque() || s.wide() || i == 0) {
            draw_one(s, surface);
        } else {
            draw_over(surface, box_scale(), [&](Surface& boxes) { draw_box(s, boxes); });
        }
    }
    draw_inner_box(surface);
}

void ScreenStack::pass_unseen(Surface& surface) {
    lay_out();
    surface.set_size(picture_size());
    if (!screens_.empty()) {
        tell_boxes();
        screens_.back()->pass_unseen();
    }
}

// The message inside the top screen, enlarged like a box of its own.
void ScreenStack::draw_inner_box(Surface& surface) {
    if (!access_look().large_boxes || plain_boxes_) {
        return;
    }
    if (const auto box = screens_.back()->inner_box()) {
        surface.clear_clip();
        draw_over(surface, box_scale(), [&](Surface& boxes) {
            static_cast<void>(draw_zoomed_box(boxes, [&](Surface& target) { in_middle(target, box); }));
        });
    }
}

// A box, enlarged if the player wants it and it is one that can be.
void ScreenStack::draw_box(Screen& s, Surface& surface) {
    if (&s == screens_.back().get() && access_look().large_boxes && !plain_boxes_ && is_zoomable_box(s.name())) {
        zoom_ = draw_zoomed_box(surface, [&](Surface& target) { draw_one(s, target); });
        zoomed_ = &s;
        return;
    }
    draw_one(s, surface);
}

// One screen with its held buttons, in its frame on a wide canvas.
void ScreenStack::draw_one(Screen& s, Surface& surface) {
    const auto draw_screen = [&](Surface& target) {
        s.draw(target);
        const bool pressing = holding_ || (slide_ && !screens_.empty() && !screens_.back()->holds_map() &&
                                           (original() || !screens_.back()->drag_from(*slide_)));
        const auto held = pressing ? button_at(pointer_) : std::nullopt;  // after draw(): it may colour the pictures
        const auto kept = holding_ && kept_ && !(held && held->button.stays) ? button_at(*kept_) : std::nullopt;
        for (const auto& shown : {kept, held}) {
            if (!shown || shown->screen != &s || ends_drag(*shown)) {
                continue;
            }
            target.clear_clip();
            draw_over(target, shown->button.on_boxes ? s.box_scale() : BoxScale{}, [&](Surface& on) {
                if (shown->button.other != nullptr) {
                    on.draw(*shown->button.other, shown->button.other_at);
                }
                if (shown->button.picture != nullptr) {
                    on.draw(*shown->button.picture, shown->button.at);
                }
            });
            s.draw_over_held(target);
        }
        if (&s == screens_.back().get()) {
            if (by_keys_ && mark_allowed_ && !original()) {
                const MarkFields fields = s.mark_fields();
                if (const auto place = fields.places.empty() ? fields.chosen : marked_place()) {
                    target.clear_clip();
                    draw_field_mark(target, fields, *place);
                }
            }
        }
    };
    const FrameSides* const sides = s.sides();
    if (sides != nullptr) {
        sides->fit(surface.pixels().size(), s.frame_rows());
    }
    const render::Size size = s.frame_size();
    if (surface.pixels().size() == size) {
        draw_screen(surface);
        return;
    }
    const render::Point corner{s.frame_x(), s.frame_y()};
    frame_.take_frame(surface, corner, size);
    draw_screen(frame_);
    frame_.give_frame(surface, corner);
    if (sides != nullptr) {
        sides->put_around(surface, frame_.pixels());
    }
}

// A place over an enlarged box, in the box's own pixels.
render::Point ScreenStack::unzoomed(render::Point at) const noexcept {
    if (!zoom_ || screens_.empty() || zoomed_ != screens_.back().get() || !access_look().large_boxes || plain_boxes_) {
        return at;
    }
    const BoxScale boxes = box_scale();
    return boxes.to_whole(zoom_source(*zoom_, boxes.to_box(at)));
}

// Where a pixel of the picture is seen while its box is enlarged: the middle of the larger dot.
render::Point ScreenStack::shown_at(render::Point at) const noexcept {
    if (!zoom_ || screens_.empty() || zoomed_ != screens_.back().get() || !access_look().large_boxes || plain_boxes_) {
        return at;
    }
    const BoxScale boxes = box_scale();
    const render::Point in = boxes.to_box(at);
    if (!zoom_->box.contains(in)) {
        return at;
    }
    const std::int32_t half = zoom_->factor / 2;
    return boxes.to_whole(render::Point{zoom_->dest.x + (in.x - zoom_->box.x) * zoom_->factor + half,
                                        zoom_->dest.y + (in.y - zoom_->box.y) * zoom_->factor + half});
}

// What the top screen says about the pointer at a place.
int ScreenStack::pointer_cursor(render::Point at) const noexcept {
    if (screens_.empty()) {
        return kPointerNone;
    }
    const Screen& top = *screens_.back();
    return top.pointer_cursor(top.in_frame(unzoomed(at)));
}

ClickSound ScreenStack::press_sound(const InputEvent& press) const {
    if (screens_.empty() || (window_rests() && !screens_.back()->known_before()) || answers_unread(press)) {
        return ClickSound::none;
    }
    return click_sound(press.pos);
}

ClickSound ScreenStack::click_sound(render::Point at) const {
    if (screens_.empty()) {
        return ClickSound::none;
    }
    const Screen& top = *screens_.back();
    const render::Point p = unzoomed(at);
    if (!clicking_ && ignores_click(p)) {
        return ClickSound::none;
    }
    if (scene_ended_within(scene_press_wait_) || (scene_press_ && original() && waits_everywhere())) {
        return ClickSound::none;  // its release does nothing
    }
    // Beside a live box the screen below gets the click (button_at).
    if (const auto live = top.live_box();
        live && screens_.size() > 1 && !live->box.contains(top.in_frame(p)) && !top.takes_beside(top.in_frame(p))) {
        const Screen& below = *screens_[screens_.size() - 2];
        return below.click_sound(below.in_frame(p));
    }
    return top.click_sound(top.in_frame(p));
}

ClickSound ScreenStack::key_sound(const InputEvent& event) const {
    if (screens_.empty() || phase_ != Phase::none || !original() || (!giving_key_ && key_waits()) ||
        screens_.back()->takes_text()) {
        return ClickSound::none;
    }
    const Screen::KeyUse use = screens_.back()->original_key_use(event);
    if (use == Screen::KeyUse::nothing) {
        return ClickSound::none;
    }
    // Enter clicks at the pointer; some screens do that themselves.
    return use == Screen::KeyUse::click || event.key == Key::enter ? click_sound(raw_pointer_)
                                                                   : screens_.back()->key_sound(event);
}

// A box passes input on: it closes, or stays while the screen below opens something.
void ScreenStack::pass_below(const Transition& t) {
    if (screens_.size() < 2) {
        return;
    }
    InputEvent e = t.event;
    if (e.type != InputEvent::Type::key_down) {
        const Screen& box = *screens_.back();
        e.pos = screens_[screens_.size() - 2]->in_frame(box.in_picture(e.pos));
    }
    if (t.pass == BoxPass::close || t.pass == BoxPass::none) {
        OPENMOO2_LOG_INFO("ui", "screen '{}' closed", screens_.back()->name());
        screens_.pop_back();
        window_changed();
        note_closed();
        apply(screens_.back()->handle(e));
        return;
    }
    OPENMOO2_LOG_DEBUG("ui", "screen '{}': box hands the input to the screen below", screens_.back()->name());
    Transition next = screens_[screens_.size() - 2]->handle(e);
    if (next.kind == Transition::Kind::stay) {
        return;
    }
    if (next.kind == Transition::Kind::push) {
        hidden_ = t.pass == BoxPass::keep ? 0 : screens_.size();
        renew_ = t.pass == BoxPass::hide;
    } else {
        screens_.pop_back();  // the screen below ends or is replaced: this box belonged to it
        window_changed();
    }
    apply(std::move(next));
}

// Whether the change goes from a painted scene to another kind of full screen, or the other way.
bool ScreenStack::crosses_scene(const Transition& t) const {
    if (screens_.empty()) {
        return false;
    }
    const std::size_t base = visible_base();
    const Screen* next = screens_[base].get();
    switch (t.kind) {
        case Transition::Kind::push:
        case Transition::Kind::replace:
        case Transition::Kind::restart:
            if (t.next && t.next->opaque()) {
                next = t.next.get();
            }
            break;
        case Transition::Kind::pop:
            if (base > 0 && base + 1 == screens_.size()) {  // the full screen itself closes
                std::size_t below = base - 1;
                while (below > 0 && !screens_[below]->opaque()) {
                    --below;
                }
                next = screens_[below].get();
            }
            break;
        case Transition::Kind::stay:
        case Transition::Kind::renew:
        case Transition::Kind::below:
        case Transition::Kind::quit:
            break;
    }
    return painted_scene(*next) != painted_scene(*screens_[base]);
}

// Does what a screen asked for, at once or after the picture has faded out.
void ScreenStack::apply(Transition t) {
    if (scene_fades_ && fade_speed_ != 0 && !t.fade_out && crosses_scene(t)) {
        OPENMOO2_LOG_DEBUG("ui", "screen '{}': fades out, the scale of the picture changes", screens_.back()->name());
        t.fade_out = true;
    }
    if (fade_speed_ == 0) {
        t.fade_out = false;  // fades switched off: the transition happens at once
        t.fade_in = false;
    }
    if (t.fade_out && t.kind != Transition::Kind::stay && t.kind != Transition::Kind::quit) {
        phase_ = Phase::out;
        fade_ticks_ = 0;
        pending_ = std::move(t);
        return;
    }
    carry_out(std::move(t));
}

// Carries out what a screen asked for.
void ScreenStack::carry_out(Transition t) {
    switch (t.kind) {
        case Transition::Kind::stay:
            return;
        case Transition::Kind::push:
            push(std::move(t.next));
            return;
        case Transition::Kind::pop:
        case Transition::Kind::replace: {
            OPENMOO2_LOG_INFO("ui", "screen '{}' closed", screens_.back()->name());
            if (t.kind == Transition::Kind::replace && t.next) {
                t.next->follow(*screens_.back());
            }
            const bool full = screens_.back()->opaque();
            screens_.pop_back();
            window_changed();
            holding_ = false;
            slide_.reset();
            if (t.kind == Transition::Kind::pop) {
                note_closed();
                if (full && !screens_.empty()) {
                    screens_.back()->shown_again();
                }
            }
            if (t.kind == Transition::Kind::replace) {
                push(std::move(t.next));
            } else if (hidden_ != 0 && hidden_ == screens_.size()) {
                hidden_ = 0;
                if (renew_) {
                    apply(screens_.back()->uncovered());
                }
            }
            return;
        }
        case Transition::Kind::renew:
            screens_.back()->renewed();
            return;
        case Transition::Kind::below:
            pass_below(t);
            return;
        case Transition::Kind::restart:
            hidden_ = 0;
            while (!screens_.empty()) {  // from the top: a popup may still name the screen below it
                OPENMOO2_LOG_INFO("ui", "screen '{}' closed", screens_.back()->name());
                screens_.pop_back();
            }
            push(std::move(t.next));
            push(std::move(t.above));
            note_closed();
            return;
        case Transition::Kind::quit:
            OPENMOO2_LOG_INFO("ui", "screen '{}' asked to quit", screens_.back()->name());
            quit_ = true;
            return;
    }
}

}  // namespace openmoo2::ui
