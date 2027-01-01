// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The input side of the ship design screen (docs/re/ship-design-screen.md "Editing", issue #246): what a click or key
// does to the working copy, and the open replacement box.
#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdlib>
#include <format>
#include <initializer_list>
#include <iterator>
#include <tuple>
#include <utility>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/key_sounds.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"
#include "openmoo2/ui/wide_columns.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {
namespace {

using BoxKind = DesignBoxHit::Kind;
using render::Point;
using render::Rect;

// Row pitch, list tops and click fields of the screen.
constexpr int kRowPitch = 13;
constexpr int kWeaponRows = 169, kSpecialRows = 319;  // top of the first row
constexpr Rect kNameField{18, 17, 135, 24};
constexpr Rect kShieldField{437, 56, 191, 40}, kComputerField{437, 97, 191, 27};
constexpr Point kLeftAt{17, 82}, kRightAt{94, 82};
constexpr int kPlusX = 19, kMinusX = 55;
constexpr std::size_t kHNoComputer = 80, kHNoShield = 82;
// The name field: 14 typed characters at most (names of the lists may have 15), and the text stays inside the field.
constexpr std::size_t kTypedNameMax = 14;
constexpr int kNameWidth = 134;
constexpr int kNameTextX = 28;  // of its first letter
constexpr int kPastName = 14;   // Remake: the mouse reaches one letter behind the longest name (#2570)
// The screen's loop makes a pass every two timer ticks (measured against the PC's timer, #277). A held count button
// acts at the 5th pass of the press (plus) or the 6th (minus) and then in every pass; the name cursor is lit for two
// passes and dark for two; the lights and the pulse step once a pass (the pulse is read from the pass counter).
constexpr int kRepeatWaitPlus = 5, kRepeatWaitMinus = 6, kRepeatEvery = 1;
constexpr int kWarningFrameTicks = 1;
constexpr int kCursorTicks = 2;
constexpr int kPulseTicks = 1;
constexpr int kPulseMost = 3;

// A rectangle from its two corners, both inside.
Rect corners(int x0, int y0, int x1, int y1) {
    return {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
}

// The pulse of the original's highlighted lines: -2 up to 3 and back; held at its brightest in the calm look.
int pulse_of(int ticks) {
    if (access_look().calm) {
        return kPulseMost;
    }
    const int step = (ticks / kPulseTicks) % 10;
    return step <= 5 ? step - 2 : 8 - step;
}

// Halves the light of what is behind an open box.
void darken(Surface& surface) {
    if (const render::BlendTable* table = surface.blend_table()) {
        // The original's rectangle ends one column early.
        for (std::int32_t y = 0; y < surface.height(); ++y) {
            for (std::int32_t x = 0; x < surface.width() - 1; ++x) {
                surface.pixels().put({x, y}, table->apply(0, surface.pixels().at({x, y})));
            }
        }
    }
}

// Scrolls a sorted list so that the chosen line is in sight, from its top where that is enough.
void show_line(DesignListScroll& scroll, int rows, int line) {
    scroll = DesignListScroll(rows, kDesignWeaponTrack);
    scroll.show(line < DesignListScroll::kVisible ? 0 : line);
}

// A message of the data with one word filled in.
std::string text_message(const std::string& format, const std::string& a) {
    return format_game_text(format, std::array<FormatArg, 1>{a});
}

}  // namespace

// The screen edits a copy; `open` fetches another design slot, `store` keeps the built design.
ShipDesignScreen::ShipDesignScreen(sim::DesignEditor design, std::shared_ptr<const ShipDesignArt> art, Open open,
                                   Store store)
    : design_(std::move(design)),
      art_(std::move(art)),
      open_(std::move(open)),
      store_(std::move(store)),
      start_(design_.spec()) {}

void ShipDesignScreen::set_memory(std::shared_ptr<DesignScreenMemory> memory) {
    memory_ = std::move(memory);
    design_.set_name_changed(memory_->name_changed);
}

// Under the mark's light a line does not pulse: its dark steps could not be read there.
int ShipDesignScreen::pulse() const {
    return by_mark_ ? kPulseMost : pulse_of(ticks_);
}

// A larger canvas continues the background and spreads the parts.
void ShipDesignScreen::canvas_changed() {
    places_ = DesignPlaces::for_canvas(frame_size());
    wide_background_ =
        !places_.original_size() && art_->background
            ? std::make_shared<const render::Sprite>(make_wide_design_background(*art_->background, places_))
            : nullptr;
    under_ = {};
    darkened_ = {};
    if (picture_) {
        picture_->move(picture_place());
    }
}

bool ShipDesignScreen::can_build() const {
    return store_ && design_.view().can_build;
}

// What a click can hit on the main screen, and where.
std::vector<ShipDesignScreen::Field> ShipDesignScreen::fields() const {
    std::vector<Field> out{{{kLeftAt.x, kLeftAt.y, 21, 14}, {Part::left}},
                           {{kRightAt.x, kRightAt.y, 21, 14}, {Part::right}}};
    constexpr std::array<std::pair<int, int>, 6> kSizes{
        {{54, 69}, {70, 84}, {85, 102}, {103, 117}, {118, 132}, {133, 149}}};
    for (std::size_t k = 0; k < kSizes.size(); ++k) {
        out.push_back(
            {corners(kDesignSizeListX, kSizes[k].first, 227, kSizes[k].second), {Part::size, static_cast<int>(k)}});
    }
    // Weapon rows: the count buttons, then the row itself.
    const sim::ShipDesignView view = design_.view();
    for (int row = 0; row < sim::kDesignPartSlots; ++row) {
        const int y = kWeaponRows + kRowPitch * row;
        const bool filled = row < static_cast<int>(view.weapons.size());
        if (filled) {
            const sim::DesignWeaponLine& w = view.weapons[static_cast<std::size_t>(row)];
            out.push_back({{kPlusX, y, 11, 9}, {Part::plus, w.slot}, !w.can_add});
            out.push_back({{kMinusX, y, 11, 9}, {Part::minus, w.slot}, w.count <= 1});
        }
        if (filled || design_.weapon_known()) {
            out.push_back({corners(77, y, 556 + places_.right_x(), y + kRowPitch), {Part::weapon, row}});
        }
    }
    // Special rows.
    for (int row = 0; row < sim::kDesignPartSlots; ++row) {
        const int y = kSpecialRows + places_.specials_y() + kRowPitch * row;
        if (row < static_cast<int>(view.specials.size()) || design_.special_known()) {
            out.push_back({corners(17, y, 623 + places_.right_x(), y + kRowPitch), {Part::special, row}});
        }
    }
    // The two read-outs on the right are wider on a wide canvas.
    const auto panel = [this](Rect field) {
        field.x += places_.shield_x();
        field.w += places_.right_x() - places_.shield_x();
        return field;
    };
    out.push_back({panel(kShieldField), {Part::shield}});
    out.push_back({panel(kComputerField), {Part::computer}});
    out.push_back({name_field(), {Part::name}});
    out.push_back({{kDesignClearAt.x + places_.clear_x(), kDesignClearAt.y + places_.down(), 68, 23}, {Part::clear}});
    out.push_back(
        {{kDesignCancelAt.x + places_.cancel_x(), kDesignCancelAt.y + places_.down(), 68, 23}, {Part::cancel}});
    if (can_build()) {
        out.push_back(
            {{kDesignBuildAt.x + places_.build_x(), kDesignBuildAt.y + places_.down(), 70, 23}, {Part::build}});
    }
    if (const auto fill = places_.fill_at(); fill && fill_ && art_->fill) {
        out.push_back(
            {{fill->x + kDesignFillButton.x, fill->y + kDesignFillButton.y, kDesignFillButton.w, kDesignFillButton.h},
             {Part::fill}});
    }
    return out;
}

// The part of the screen under a point.
ShipDesignScreen::Hit ShipDesignScreen::hit(Point at) const {
    const std::vector<Field> all = fields();
    const auto found = std::ranges::find_if(all, [at](const Field& f) { return !f.dull && f.rect.contains(at); });
    return found == all.end() ? Hit{} : found->hit;
}

// The places of the keyboard. Of the empty rows, which all do the same, only the first one is a place.
MarkFields ShipDesignScreen::mark_fields() const {
    if (typing_ || !warning_.empty() || !notice_.empty()) {
        return {};
    }
    if (picture_) {  // the keys close it, wherever the mark stands
        MarkFields out;
        out.anywhere = true;
        return out;
    }
    if (box_open()) {
        return box_mark_fields();
    }
    constexpr std::int64_t kPerPart = 100;  // names: the part times this and its index
    const std::vector<Field> all = fields();
    const sim::ShipDesignView view = design_.view();
    MarkFields out;
    // One area: all fields of these parts.
    const auto area = [&](std::initializer_list<Part> parts) {
        const std::size_t begin = out.places.size();
        for (const Field& f : all) {
            const bool empty_row = (f.hit.part == Part::weapon && f.hit.index > std::ssize(view.weapons)) ||
                                   (f.hit.part == Part::special && f.hit.index > std::ssize(view.specials));
            if (std::ranges::find(parts, f.hit.part) == parts.end() || empty_row) {
                continue;
            }
            if (out.places.size() == begin) {
                out.begin_area();
            }
            Rect place = f.rect;
            if (f.hit.part == Part::weapon || f.hit.part == Part::special) {
                place.h = kRowPitch;  // the field reaches into the next row
                out.lit_rows.push_back({17, place.y, 607 + places_.right_x(), kRowPitch});
            }
            out.add(place, static_cast<std::int64_t>(f.hit.part) * kPerPart + f.hit.index);
            if (f.hit.part == Part::left || f.hit.part == Part::right || f.hit.part == Part::plus ||
                f.hit.part == Part::minus) {
                out.steps.push_back(place);
            }
        }
    };
    // Tab comes to this part of the last area first.
    const auto begins_on = [&](Part part, int index) {
        const auto at = out.named(static_cast<std::int64_t>(part) * kPerPart + index);
        if (at && *at >= out.areas.back().begin) {
            out.areas.back().first = *at;
        }
    };
    area({Part::name, Part::left, Part::right, Part::size});
    begins_on(Part::size, view.hull);
    area({Part::shield, Part::computer});
    area({Part::weapon, Part::plus, Part::minus});
    begins_on(Part::weapon, 0);
    area({Part::special});
    area({Part::fill, Part::clear, Part::cancel, Part::build});
    begins_on(Part::cancel, 0);  // BUILD replaces the old design for good
    out.first = out.named(static_cast<std::int64_t>(Part::weapon) * kPerPart).value_or(out.areas.front().first);
    return out;
}

// Button or field sound by what is under the pointer.
ClickSound ShipDesignScreen::click_sound(Point at) const {
    if (!warning_.empty() || !notice_.empty() || picture_) {
        return ClickSound::field;
    }
    if (box_open()) {
        const DesignBoxHit h = box_hit(at);
        return h.kind == BoxKind::none ? ClickSound::none
               : h.kind == BoxKind::cancel || h.kind == BoxKind::accept || h.kind == BoxKind::up ||
                       h.kind == BoxKind::down
                   ? ClickSound::button
                   : ClickSound::field;
    }
    switch (hit(at).part) {
        case Part::none:
            return ClickSound::none;
        case Part::left:
        case Part::right:
        case Part::plus:
        case Part::minus:
        case Part::clear:
        case Part::cancel:
        case Part::build:
        case Part::fill:
            return ClickSound::button;
        default:
            return ClickSound::field;
    }
}

// A message is one field with the key Escape; the box of a weapon has more keys than the others.
ClickSound ShipDesignScreen::key_sound(const InputEvent& event) const {
    if (!warning_.empty() || !notice_.empty()) {
        return original_key_sound("notice-box", event);
    }
    return original_key_sound(weapon_ ? "ship-design-weapon" : box_open() ? "ship-design-box" : "ship-design", event);
}

// Opens the box with the running lights.
void ShipDesignScreen::warn(std::string text) {
    warning_ = std::move(text);
    warning_tick_ = 0;
}

// Closes the open box and brings back the picture under it.
void ShipDesignScreen::close_box() {
    part_.reset();
    special_.reset();
    weapon_.reset();
    picture_.reset();
    OPENMOO2_LOG_DEBUG("ui", "ship design: box closed");
    box_pressed_ = {};
    if (remake_input()) {
        holding_ = false;  // closed by a key while a line is held: the release is no click in the editor
    }
    if (darkened_.width() > 0) {
        under_ = std::move(darkened_);
        darkened_ = {};
    }
    design_.set_name_changed(false);
    forget_mark();  // that of the box
    if (const auto below = std::exchange(mark_below_, std::nullopt)) {
        set_marked(0, below);
    }
}

// A box is open: the mark begins in it.
void ShipDesignScreen::box_opened() {
    mark_below_ = marked_name();
    forget_mark();
}

// Ends typing the name; `keep` takes the typed text.
void ShipDesignScreen::stop_typing(bool keep) {
    if (typing_ && keep) {
        design_.set_name(*typing_);
    }
    typing_.reset();
}

Transition ShipDesignScreen::build() {
    OPENMOO2_LOG_DEBUG("ui", "ship design: build asked, allowed {}", can_build());
    return can_build() ? store_(design_) : Transition::stay();
}

bool ShipDesignScreen::press_fill() {
    if (!fill_ || typing_ || box_open() || !notice_.empty() || !warning_.empty()) {
        return false;
    }
    OPENMOO2_LOG_DEBUG("ui", "ship design: the rest of the ship is filled");
    fill_(design_);
    return true;
}

// Shows the design of a slot as it is stored now.
bool ShipDesignScreen::show_slot(int slot) {
    auto other = open_ ? open_(slot) : std::nullopt;
    if (!other) {
        return false;
    }
    design_ = std::move(*other);
    start_ = design_.spec();
    OPENMOO2_LOG_DEBUG("ui", "ship design: showing design slot {}", slot);
    return true;
}

bool ShipDesignScreen::shows_slot() const {
    return open_ && !design_.is_refit() && !typing_ && !box_open() && notice_.empty() && warning_.empty();
}

// Where the mouse reaches the name: the original's field ends before the last letters of a long one.
Rect ShipDesignScreen::name_field() const {
    Rect field = kNameField;
    if (text_tools() != nullptr) {
        field.w = kNameTextX - field.x + kNameWidth + kPastName;
    }
    return field;
}

bool ShipDesignScreen::drag_from(Point press) const {
    return text_tools() != nullptr && typing_ && name_field().contains(press);
}

// Remake: a key or the mouse in the open name field.
bool ShipDesignScreen::edit_name(const InputEvent& e) {
    if (!typing_ || text_tools() == nullptr || !art_->fonts) {
        return false;
    }
    render::TextStyle field;
    field.font = 4;
    field.hspace = 2;
    const TextWidth width = name_width(*art_->fonts, field);
    bool mine = false;
    if (e.type == InputEvent::Type::key_down) {
        const TextRule rule{.signs = text_tools()->names,
                            .room = [&width](const std::string& name, std::size_t, std::string_view) {
                                return name.size() < kTypedNameMax && width(name) <= kNameWidth;
                            }};
        mine = edit_.key(*typing_, e, rule, text_tools()) != TextEdit::Did::nothing;
    } else {
        mine = edit_.mouse(e, name_field(), *typing_,
                           [&](Point at) { return sign_at(*typing_, at.x - kNameTextX, width); });
    }
    if (mine) {
        ticks_ = 0;  // the cursor is seen where it goes
    }
    return mine;
}

// Keys: typing the name, then an open box, then the screen.
Transition ShipDesignScreen::key(const InputEvent& e) {
    if (edit_name(e)) {
        return Transition::stay();
    }
    if (typing_) {
        char c = 0;
        if (e.key == Key::enter) {
            stop_typing(true);
        } else if (e.key == Key::escape) {
            stop_typing(false);
        } else if (e.key == Key::backspace) {
            // Before anything was typed it empties the field, later it takes one character.
            if (typing_fresh_ || e.ctrl) {
                typing_->clear();
            } else if (!typing_->empty()) {
                typing_->pop_back();
            }
            typing_fresh_ = false;
        } else if (e.key == Key::space) {
            c = ' ';
        } else if (e.key == Key::character) {
            c = e.shift && e.character >= 'a' && e.character <= 'z' ? static_cast<char>(e.character - 'a' + 'A')
                                                                    : e.character;
        }
        if (c != 0) {
            typing_fresh_ = false;
        }
        if (c >= ' ' && c <= '~' && c != '_' && typing_->size() < kTypedNameMax) {
            render::TextStyle field;
            field.font = 4;
            field.hspace = 2;
            // The text so far must fit, the new character may stand out a little.
            if (!art_->fonts || render::text_width(*art_->fonts, field, *typing_) <= kNameWidth) {
                typing_->push_back(c);
            }
        }
        return Transition::stay();
    }
    if (box_open()) {
        if (e.key == Key::escape) {
            close_box();
        } else if (e.key == Key::up || (e.key == Key::character && e.character == '-')) {  // - and + as in the original
            box_release({.kind = BoxKind::up});
        } else if (e.key == Key::down || (e.key == Key::character && e.character == '+')) {
            box_release({.kind = BoxKind::down});
        } else if (weapon_ && e.key == Key::character) {
            constexpr std::string_view kFilterKeys = "bmos";
            const std::size_t f = kFilterKeys.find(e.character);
            if (f != std::string_view::npos) {
                box_click({.kind = BoxKind::filter, .index = static_cast<int>(f)});
            } else if (e.character == 'a') {
                accept_weapon();
            }
        }
        return Transition::stay();
    }
    if (e.key == Key::escape) {
        return Transition::pop();
    }
    if (e.key != Key::character) {
        return Transition::stay();
    }
    if (e.character == 'l') {
        OPENMOO2_LOG_DEBUG("ui", "ship design: all parts cleared");
        design_.clear();
    } else if (e.character == 'b') {
        return build();
    } else if (e.character >= '1' && e.character <= '5' && open_ && design_.spec() == start_) {
        // A convenience of the remake: the number keys show the design slot of that number while nothing was changed.
        show_slot(e.character - '1');
    }
    return Transition::stay();
}

// The count buttons and the name act at the press, everything else for the field under the pointer at the release
// (act()).
Transition ShipDesignScreen::click(Point at) {
    const Hit h = hit(at);
    const bool name_again = typing_ && h.part == Part::name;
    if (!name_again) {
        stop_typing(true);
    }
    switch (h.part) {
        case Part::name:
            if (!typing_) {
                typing_ = design_.name();
                typing_fresh_ = true;
                edit_ = TextEdit{true};
            }
            return Transition::stay();
        case Part::plus:
        case Part::minus:
            pressed_ = h;
            held_ = 0;
            holding_ = true;  // let go on another button it clicks that one, as in the original
            return act(h);
        default:
            holding_ = true;
            held_size_ = -1;
            hold(at);
            return Transition::stay();
    }
}

// The size of the part held under the pointer is remembered while it moves on.
void ShipDesignScreen::hold(Point at) {
    if ((pressed_.part == Part::plus || pressed_.part == Part::minus) && hit(at) == pressed_) {
        return;  // it goes on counting
    }
    pressed_ = hit(at);
    if (pressed_.part == Part::plus || pressed_.part == Part::minus) {
        pressed_ = {};
    } else if (pressed_.part == Part::size) {
        held_size_ = pressed_.index;
    }
}

// What a release (or a count button) does.
Transition ShipDesignScreen::act(const Hit& h) {
    switch (h.part) {
        case Part::left:
            OPENMOO2_LOG_DEBUG("ui", "ship design: picture stepped back");
            design_.step_picture(-1);
            break;
        case Part::right:
            design_.step_picture(1);
            break;
        case Part::size:
            OPENMOO2_LOG_DEBUG("ui", "ship design: hull size {} clicked", h.index);
            if (!design_.set_hull(h.index)) {
                notice_ = art_->texts.refit_size;
                OPENMOO2_LOG_DEBUG("ui", "ship design: hull size {} refused while refitting", h.index);
            }
            break;
        case Part::plus:
            design_.add_weapon(h.index);
            break;
        case Part::minus:
            design_.remove_weapon(h.index);
            break;
        case Part::weapon:
            open_weapon(design_.slot_for_weapon_row(h.index));
            break;
        case Part::special:
            open_special(design_.slot_for_special_row(h.index));
            break;
        case Part::shield:
            open_part(false);
            break;
        case Part::computer:
            open_part(true);
            break;
        case Part::clear:
            design_.clear();
            break;
        case Part::cancel:
            OPENMOO2_LOG_DEBUG("ui", "ship design: left without building");
            return Transition::pop();
        case Part::build:
            return build();
        case Part::fill:
            press_fill();
            break;
        default:
            break;
    }
    return Transition::stay();
}

// The left button is not held any more, and nothing was clicked.
void ShipDesignScreen::press_lost() {
    pressed_ = {};
    box_pressed_ = {};
    holding_ = false;
    held_size_ = -1;
    edit_.end_drag();
}

// All input: message boxes first, then keys, wheel, drags, press and release.
Transition ShipDesignScreen::handle(const InputEvent& event) {
    using Type = InputEvent::Type;
    if (event.type != Type::key_down) {
        pointer_ = event.pos;
        by_mark_ = event.by_mark;
    }
    if (!warning_.empty() || !notice_.empty()) {
        if (event.type == Type::mouse_down || event.type == Type::key_down) {
            warning_.clear();
            notice_.clear();
            OPENMOO2_LOG_DEBUG("ui", "ship design: message box closed");
        }
        return Transition::stay();
    }
    if (picture_input(event)) {
        return Transition::stay();
    }
    if (event.type == Type::key_down) {
        return key(event);
    }
    if (edit_name(event)) {
        return Transition::stay();
    }
    if (event.type == Type::mouse_wheel) {
        for (int n = std::abs(event.wheel); n > 0 && box_open(); --n) {
            box_release({.kind = event.wheel > 0 ? BoxKind::up : BoxKind::down});
        }
        return Transition::stay();
    }
    if (event.type == Type::mouse_move && box_pressed_.kind == BoxKind::bar) {
        // Beside the bar it stays where it is.
        if (const DesignBoxHit at = box_hit(event.pos); at.kind == BoxKind::bar) {
            box_click(at);
        }
        return Transition::stay();
    }
    if (event.type == Type::mouse_move && holding_) {
        if (box_open()) {
            box_pressed_ = box_hit(event.pos);
        } else {
            hold(event.pos);
        }
        return Transition::stay();
    }
    if (event.button != MouseButton::left || (event.type != Type::mouse_down && event.type != Type::mouse_up)) {
        return Transition::stay();
    }
    if (event.type == Type::mouse_down) {
        if (box_open()) {
            box_pressed_ = box_hit(event.pos);
            holding_ = box_pressed_.kind != BoxKind::bar;  // the bar follows the pointer at once
            if (!holding_) {
                box_click(box_pressed_);
            }
            return Transition::stay();
        }
        return click(event.pos);
    }
    const bool held = std::exchange(holding_, false);
    if (box_open()) {
        box_pressed_ = {};
        if (const DesignBoxHit on = box_hit(event.pos); held && on.kind != BoxKind::bar) {
            box_click(on);
        }
        return Transition::stay();
    }
    if (held) {
        hold(event.pos);
    }
    const Hit h = std::exchange(pressed_, {});
    const int size = std::exchange(held_size_, -1);
    if (!held) {
        return Transition::stay();
    }
    if (size >= 0 && h.part == Part::size) {
        return act(h);
    }
    if (size >= 0 && !design_.set_hull(size, false)) {  // let go beside the list: the new size with the old name
        notice_ = art_->texts.refit_size;
    }
    // The name and the count buttons have acted at the press.
    const bool done = h.part == Part::name || h.part == Part::plus || h.part == Part::minus;
    return done ? Transition::stay() : act(h);
}

// Where the window with the picture stands beside or over the open box.
Rect ShipDesignScreen::picture_place() const {
    const Point moved{places_.middle(), places_.down() / 2};
    DesignBoxPlace at = weapon_ ? own_box_place(*weapon_) : own_box_place(*special_);
    for (Rect* const r : {&at.box, &at.list}) {
        r->x += moved.x;
        r->y += moved.y;
    }
    return design_picture_place({places_.width, places_.height}, at.box, at.list);
}

// Opens the window for the line under a point, in place of one that is open.
bool ShipDesignScreen::open_picture(Point at) {
    if (!own_boxes_ || !picture_source_ || (!weapon_ && !special_)) {
        return false;
    }
    const DesignBoxHit on = box_hit(at);
    if (on.kind != BoxKind::row) {
        return false;
    }
    const auto line = static_cast<std::size_t>(on.index);
    const int part = weapon_ ? weapon_->rows[line].weapon : special_->options[line].special;
    if (part <= 0) {
        return false;
    }
    const sim::DesignRules& rules = design_.design_rules();
    const auto id = static_cast<std::size_t>(part);
    const int tech = weapon_ ? rules.weapon[id][0] : rules.special[id][0];
    if (picture_ && picture_->tech() == tech) {
        return false;  // the same line once more closes it
    }
    auto picture = picture_source_(tech);
    OPENMOO2_LOG_DEBUG("ui", "ship design: picture of technology {} asked, {}", tech, picture ? "shown" : "none");
    if (!picture) {
        return false;
    }
    picture_.emplace(std::move(*picture), tech, picture_place());
    return true;
}

// The window with the picture takes every click and key while it is open: they only close it or show another one.
bool ShipDesignScreen::picture_input(const InputEvent& event) {
    using Type = InputEvent::Type;
    const bool press = event.type == Type::mouse_down;
    if (press && event.button == MouseButton::right && open_picture(event.pos)) {
        return true;
    }
    if (!picture_ || (!press && event.type != Type::key_down)) {
        return false;
    }
    const bool closes = press ? event.button == MouseButton::left || event.button == MouseButton::right
                              : event.key == Key::escape || event.key == Key::enter || event.key == Key::space;
    if (closes) {
        picture_.reset();
        OPENMOO2_LOG_DEBUG("ui", "ship design: picture closed");
    }
    return true;
}

// A pass of the screen loop: a held count button repeats.
Transition ShipDesignScreen::tick() {
    if (picture_) {  // in the pace of the encyclopedia
        picture_->tick((!pictures_move_ || pictures_move_()) && !access_look().calm);
    }
    memory_->name_changed = design_.name_changed();
    if (!passes_.tick()) {
        return Transition::stay();
    }
    ++ticks_;
    ++warning_tick_;
    if (pressed_.part == Part::plus || pressed_.part == Part::minus) {
        const int wait = pressed_.part == Part::plus ? kRepeatWaitPlus : kRepeatWaitMinus;
        if (++held_ >= wait && (held_ - wait) % kRepeatEvery == 0 && hit(pointer_) == pressed_) {
            return act(pressed_);
        }
    }
    return Transition::stay();
}

// ---- the boxes ----

// The read-outs behind an open box leave out the part it replaces; a refit price stays.
void ShipDesignScreen::leave_out(int cost, int space) {
    behind_ = {};
    if (pointer_.x >= 0) {
        const Hit h = hit(pointer_);
        behind_.hover_weapon = h.part == Part::weapon ? h.index : -1;
        behind_.hover_special = h.part == Part::special ? h.index : -1;
        behind_.hover_shield = h.part == Part::shield;
        behind_.hover_computer = h.part == Part::computer;
        behind_.pulse = pulse();
    }
    behind_.behind_box = true;
    behind_.weapon_fits = design_.any_weapon_fits();
    behind_.special_fits = design_.any_special_fits();
    behind_view_ = design_.view();
    behind_view_.space_used -= space;
    if (!behind_view_.refit) {
        behind_view_.cost -= cost;
    }
    behind_view_.can_build = behind_view_.can_build && store_;
}

// The box of the shields or computers; refused when there is nothing to choose.
void ShipDesignScreen::open_part(bool computer) {
    if (computer ? !design_.computer_box_opens() : !design_.shield_box_opens()) {
        OPENMOO2_LOG_DEBUG("ui", "ship design: the {} box does not open, nothing to choose",
                           computer ? "computer" : "shield");
        warn(art_->texts.h_string(computer ? kHNoComputer : kHNoShield));
        return;
    }
    const auto load = computer ? std::pair{design_.computer_cost(), 0} : design_.shield_load();
    leave_out(load.first, load.second);
    const sim::ShipDesignView view = design_.view();
    OPENMOO2_LOG_DEBUG("ui", "ship design: {} box opened", computer ? "computer" : "shield");
    part_ = DesignPartBox{.own = own_boxes_,
                          .computer = computer,
                          .current = computer ? view.computer : view.shield,
                          .options = computer ? design_.computer_options() : design_.shield_options()};
    box_opened();
}

// The box of one special slot.
void ShipDesignScreen::open_special(int slot) {
    const auto [cost, space] = design_.special_load(slot);
    leave_out(design_.special_at(slot) > 0 ? cost : 0, design_.special_at(slot) > 0 ? space : 0);
    special_ = DesignSpecialBox{.own = own_boxes_, .slot = slot, .current = design_.special_at(slot)};
    fill_special_rows();
    OPENMOO2_LOG_DEBUG("ui", "ship design: special box of slot {} opened", slot);
    box_opened();
}

// The list of the special systems: as the original has it, or sorted.
void ShipDesignScreen::fill_special_rows() {
    DesignSpecialBox& b = *special_;
    b.sort = own_boxes_ ? memory_->special_sort : DesignSort{};
    b.options = design_.special_options(b.slot);
    if (fill_) {
        b.options.insert(b.options.begin(), sim::DesignSpecialOption{.special = kDesignFillLine});
    }
    const ShipDesignTexts& tx = art_->texts;
    sort_design_rows(b.options, b.fill_line() ? 2 : 1, b.sort, [&](const sim::DesignSpecialOption& o) {
        const auto id = static_cast<std::size_t>(o.special);
        switch (b.sort.column.value_or(DesignColumn::name)) {
            case DesignColumn::cost:
                return DesignSortKey{.number = o.cost};
            case DesignColumn::space:
                return DesignSortKey{.number = o.space};
            case DesignColumn::text:
                return design_words_key(tx.description(id), tx.data);
            default:
                return design_words_key(tx.name(kDesignNameSpecial + id), tx.data);
        }
    });
    const auto rows = static_cast<int>(b.options.size());
    b.scroll = DesignListScroll(rows, own_boxes_ ? kDesignWeaponTrack : kDesignSpecialTrack);
    if (const auto line = std::ranges::find(b.options, b.current, &sim::DesignSpecialOption::special);
        own_boxes_ && b.current > 0 && line != b.options.end()) {
        show_line(b.scroll, rows, static_cast<int>(line - b.options.begin()));
    }
}

void ShipDesignScreen::sort_list(DesignColumn column) {
    DesignSort& sort = weapon_ ? memory_->weapon_sort : memory_->special_sort;
    sort.press(column);
    OPENMOO2_LOG_DEBUG("ui", "ship design: the {} sorted by column {}, turned {}",
                       weapon_ ? "weapons are" : "special systems are",
                       sort.column ? static_cast<int>(*sort.column) : -1, sort.turned);
    if (weapon_) {
        fill_weapon_rows(false);
    } else if (special_) {
        fill_special_rows();
    }
}

// The box of one weapon slot.
void ShipDesignScreen::open_weapon(int slot) {
    const auto [cost, space] = design_.weapon_load(slot);
    const int weapon = design_.weapon_at(slot);
    leave_out(weapon > 0 ? cost : 0, weapon > 0 ? space : 0);
    weapon_ = DesignWeaponBox{
        .own = own_boxes_, .slot = slot, .filter = memory_->filter, .choice = design_.weapon_choice(slot, weapon)};
    fill_weapon_rows(true);
    OPENMOO2_LOG_DEBUG("ui", "ship design: weapon box of slot {} opened", slot);
    box_opened();
}

// The list for the current filters. When it does not show the chosen weapon any more, "no weapon" is chosen.
void ShipDesignScreen::fill_weapon_rows(bool first_time) {
    DesignWeaponBox& b = *weapon_;
    const DesignSort before = std::exchange(b.sort, own_boxes_ ? memory_->weapon_sort : DesignSort{});
    const auto row_of = [&](int weapon) {
        const auto at = std::ranges::find(b.rows, weapon, &DesignWeaponRow::weapon);
        return at == b.rows.end() ? -1 : static_cast<int>(at - b.rows.begin());
    };
    int bar_row = row_of(b.choice.weapon);
    b.rows.clear();
    if (fill_) {
        b.rows.push_back({.weapon = kDesignFillLine});
    }
    for (const sim::DesignWeaponOption& o : design_.weapon_options(b.slot, b.filter)) {
        b.rows.push_back({.weapon = o.weapon, .fits = o.fits});
    }
    const int chosen = row_of(b.choice.weapon);
    const auto rows = static_cast<int>(b.rows.size());
    if (first_time) {
        b.scroll = DesignListScroll(rows, kDesignWeaponTrack);
        if (chosen > (b.fill_line() ? 1 : 0)) {
            b.scroll.show(chosen);
        }
    } else {
        // The original puts the bar where the chosen row was, or where the slot's weapon stood before the sorting.
        const int own = design_.weapon_at(b.slot);
        if (own > 0 && row_of(own) > 0) {
            bar_row = static_cast<int>(
                std::ranges::count_if(b.rows, [&](const DesignWeaponRow& r) { return r.weapon < own; }));
        }
        b.scroll.refill(rows, bar_row);
    }
    if (chosen < 0) {
        b.choice.weapon = 0;
    }
    refresh_weapon_rows();
    if (!b.sort.column && !before.column) {
        return;
    }
    // Sorted by what the lines show now; a change of the arc or of a modification later leaves them where they are.
    const ShipDesignTexts& tx = art_->texts;
    sort_design_rows(b.rows, b.fill_line() ? 2 : 1, b.sort, [&](const DesignWeaponRow& r) {
        const auto id = static_cast<std::size_t>(r.weapon);
        switch (*b.sort.column) {
            case DesignColumn::damage:
                return r.damage.text ? DesignSortKey{} : DesignSortKey{.number = r.damage.high};
            case DesignColumn::cost:
                return DesignSortKey{.number = r.cost};
            case DesignColumn::space:
                return DesignSortKey{.number = r.space};
            case DesignColumn::text: {
                const auto& notes = art_->boxes.weapon_notes;
                return notes && id < notes->size() ? design_words_key((*notes)[id], tx.data) : DesignSortKey{};
            }
            case DesignColumn::name:
                break;
        }
        return design_words_key(tx.name(kDesignNameWeapon + id), tx.data);
    });
    show_line(b.scroll, rows, row_of(b.choice.weapon));
}

// Cost, space and damage of every listed weapon.
void ShipDesignScreen::refresh_weapon_rows() {
    DesignWeaponBox& b = *weapon_;
    b.kind = design_.weapon_kind(b.choice.weapon);
    b.allowed_mods = design_.allowed_mods(b.choice.weapon);
    for (DesignWeaponRow& row : b.rows) {
        if (row.weapon <= 0) {
            continue;
        }
        // The chosen weapon shows the numbers of its present arc, rack and modifications, the others those of a plain
        // one.
        const sim::DesignWeaponChoice c =
            row.weapon == b.choice.weapon ? b.choice : sim::DesignWeaponChoice{.weapon = row.weapon, .arc = 1};
        std::tie(row.cost, row.space) = design_.choice_load(c);
        row.damage = design_.choice_damage(c);
    }
}

// A click on a weapon row: the chosen one again takes it, another one is chosen.
void ShipDesignScreen::choose_weapon(int row) {
    DesignWeaponBox& b = *weapon_;
    const int weapon = b.rows[static_cast<std::size_t>(row)].weapon;
    if (weapon == kDesignFillLine) {
        close_box();
        press_fill();
        return;
    }
    if (weapon == b.choice.weapon || weapon == 0) {
        b.choice.weapon = weapon;
        accept_weapon();
        return;
    }
    b.choice = design_.weapon_choice(b.slot, weapon);
    refresh_weapon_rows();
}

// Stores the box's weapon in the slot.
void ShipDesignScreen::accept_weapon() {
    OPENMOO2_LOG_DEBUG("ui", "ship design: slot {} gets weapon {}, arc {}, rack {}, modifications {}", weapon_->slot,
                       weapon_->choice.weapon, weapon_->choice.arc, weapon_->choice.rack, weapon_->choice.mods);
    design_.store_weapon(weapon_->slot, weapon_->choice);
    close_box();
}

// The part of the open box under a point.
DesignBoxHit ShipDesignScreen::box_hit(Point at) const {
    at.x -= places_.middle();  // the boxes stand in the middle
    at.y -= places_.down() / 2;
    return part_ ? part_->hit(at) : special_ ? special_->hit(at) : weapon_ ? weapon_->hit(at) : DesignBoxHit{};
}

// The places of the open box: its list, the filters, the arcs or racks, the modifications, the buttons.
MarkFields ShipDesignScreen::box_mark_fields() const {
    constexpr std::int32_t kLitLeft = 19, kLitRight = 621, kLitScrolled = 603;  // the ground of the lists
    constexpr std::int64_t kPerKind = 10'000;  // names: the kind times this and the number of the part, or the index
    const std::vector<DesignBoxField> all = part_ ? part_->fields() : special_ ? special_->fields() : weapon_->fields();
    const auto part_of = [this](int row) {
        const auto k = static_cast<std::size_t>(row);
        return part_ ? part_->options[k].type : special_ ? special_->options[k].special : weapon_->rows[k].weapon;
    };
    const auto name_of = [](BoxKind kind, int index) {
        return static_cast<std::int64_t>(kind) * kPerKind + index + 1;  // the line that fills has the number -1
    };
    MarkFields out;
    const auto area = [&](std::initializer_list<BoxKind> kinds) {
        const std::size_t begin = out.places.size();
        for (const DesignBoxField& f : all) {
            if (std::ranges::find(kinds, f.hit.kind) == kinds.end()) {
                continue;
            }
            if (out.places.size() == begin) {
                out.begin_area();
            }
            const bool row = f.hit.kind == BoxKind::row;
            const Rect place{f.rect.x + places_.middle(), f.rect.y + places_.down() / 2, f.rect.w, f.rect.h};
            out.add(place, name_of(f.hit.kind, row ? part_of(f.hit.index) : f.hit.index));
            if (row) {  // from the edge of the list to the other one, or to its scroll bar; the names stand high
                constexpr std::int32_t kLettersUp = 2;
                const std::int32_t right = open_list_scrolls() ? kLitScrolled : kLitRight;
                out.lit_rows.push_back({kLitLeft + places_.middle(), place.y - kLettersUp, right - kLitLeft, place.h});
            }
        }
    };
    const auto begins_on = [&](BoxKind kind, int index) {
        const auto at = out.named(name_of(kind, index));
        if (at && *at >= out.areas.back().begin) {
            out.areas.back().first = *at;
        }
    };
    area({BoxKind::row});
    if (!out.places.empty()) {
        const Rect& top = out.places.front();
        const Rect& last = out.places.back();
        out.list = Rect{top.x, top.y, top.w, last.y + last.h - top.y};
        out.lines = static_cast<std::int32_t>(out.places.size());
        begins_on(BoxKind::row, part_      ? part_->current
                                : special_ ? design_.special_at(special_->slot)
                                           : weapon_->choice.weapon);
    }
    area({BoxKind::heading});
    area({BoxKind::filter});
    area({BoxKind::rack});
    if (weapon_) {  // the chosen arc or rack
        begins_on(BoxKind::rack, weapon_->racks() ? weapon_->choice.rack
                                                  : std::countr_zero(static_cast<unsigned>(weapon_->choice.arc) | 16U));
    }
    area({BoxKind::mod});
    area({BoxKind::accept, BoxKind::cancel});
    begins_on(BoxKind::accept, 0);
    out.first = out.areas.front().first;
    return out;
}

std::int32_t ShipDesignScreen::scroll_list(std::int32_t lines) {
    DesignListScroll* const list = open_list();
    if (list == nullptr) {
        return 0;
    }
    const int before = list->first();
    for (int n = std::min(std::abs(lines), list->rows()); n > 0; --n) {
        if (lines > 0) {
            list->down();
        } else {
            list->up();
        }
    }
    return list->first() - before;
}

// "a" or "an" for the refusal text.
std::string ShipDesignScreen::article(const std::string& word) const {
    constexpr std::string_view kVowels = "aeiou";
    const bool vowel =
        !word.empty() && kVowels.find(static_cast<char>(std::tolower(static_cast<unsigned char>(word.front())))) !=
                             std::string_view::npos;
    return vowel ? "an" : "a";
}

// A press in an open box.
void ShipDesignScreen::box_click(const DesignBoxHit& h) {
    switch (h.kind) {
        case BoxKind::outside:
            close_box();
            return;
        case BoxKind::cancel:
        case BoxKind::accept:
        case BoxKind::up:
        case BoxKind::down:
            box_release(h);
            return;
        case BoxKind::bar:
            (special_ ? special_->scroll : weapon_->scroll).drag_to(h.index);
            return;
        case BoxKind::heading:
            sort_list(static_cast<DesignColumn>(h.index));
            return;
        default:
            break;
    }
    const ShipDesignTexts& tx = art_->texts;
    if (part_ && h.kind == BoxKind::row) {
        // A shield or computer is taken at once.
        const int type = part_->options[static_cast<std::size_t>(h.index)].type;
        part_->computer ? design_.pick_computer(type) : design_.pick_shield(type);
        OPENMOO2_LOG_DEBUG("ui", "ship design: {} {} picked", part_->computer ? "computer" : "shield", type);
        close_box();
    } else if (special_ && h.kind == BoxKind::row) {
        // A special: taken, or why not.
        const sim::DesignSpecialOption o = special_->options[static_cast<std::size_t>(h.index)];
        if (o.special == kDesignFillLine) {
            close_box();
            press_fill();
            return;
        }
        const std::string name = tx.name(kDesignNameSpecial + static_cast<std::size_t>(o.special));
        switch (design_.pick_special(special_->slot, o.special)) {
            case sim::DesignPick::done:
                OPENMOO2_LOG_DEBUG("ui", "ship design: special {} added to slot {}", o.special, special_->slot);
                close_box();
                break;
            case sim::DesignPick::taken:
                OPENMOO2_LOG_DEBUG("ui", "ship design: special {} refused, already on the ship", o.special);
                warn(text_message(tx.special_taken, name));
                break;
            case sim::DesignPick::excluded: {
                OPENMOO2_LOG_DEBUG("ui", "ship design: special {} refused, excluded by {}", o.special, o.excluded_by);
                const std::string other = tx.name(kDesignNameSpecial + static_cast<std::size_t>(o.excluded_by));
                warn(name == other
                         ? text_message(tx.special_taken_short, name)
                         : format_game_text(tx.special_excluded,
                                            std::array<FormatArg, 4>{article(name), name, article(other), other}));
                break;
            }
            case sim::DesignPick::refused:
                break;
        }
    } else if (weapon_) {
        DesignWeaponBox& b = *weapon_;
        switch (h.kind) {
            case BoxKind::row:
                choose_weapon(h.index);
                break;
            case BoxKind::filter: {
                const std::array<bool*, 4> switches{&b.filter.beams, &b.filter.missiles, &b.filter.bombs,
                                                    &b.filter.specials};
                bool& on = *switches[static_cast<std::size_t>(h.index)];
                on = !on;
                memory_->filter = b.filter;
                fill_weapon_rows(false);
                OPENMOO2_LOG_DEBUG(
                    "ui", "ship design: weapon list filtered (beams {}, missiles {}, bombs {}, others {}), {} rows",
                    b.filter.beams, b.filter.missiles, b.filter.bombs, b.filter.specials, b.rows.size());
                break;
            }
            case BoxKind::rack:
                if (b.racks()) {
                    b.choice.rack = h.index;
                    refresh_weapon_rows();
                } else {
                    b.choice.arc = 1 << h.index;
                    refresh_weapon_rows();
                }
                break;
            case BoxKind::panel:
                // Only beams can be turned: bombs and the special weapons say so anywhere in the arc panel, torpedoes
                // answer nothing.
                if (h.index == 0 && b.kind >= 3) {
                    OPENMOO2_LOG_DEBUG("ui", "ship design: weapon {} has no firing arc to choose", b.choice.weapon);
                    notice_ =
                        text_message(tx.no_arc, tx.name(kDesignNameWeapon + static_cast<std::size_t>(b.choice.weapon)));
                }
                break;
            case BoxKind::mod:
                b.choice.mods = sim::DesignEditor::toggle_mod(b.choice.mods, h.index);
                refresh_weapon_rows();
                break;
            default:
                break;
        }
    }
}

// Buttons that act when let go.
void ShipDesignScreen::box_release(const DesignBoxHit& h) {
    DesignListScroll* const scroll = open_list();
    if (h.kind == BoxKind::cancel) {
        close_box();
    } else if (h.kind == BoxKind::accept && weapon_) {
        accept_weapon();
    } else if (h.kind == BoxKind::up && scroll != nullptr) {
        scroll->up();
    } else if (h.kind == BoxKind::down && scroll != nullptr) {
        scroll->down();
    }
}

// The open message, for "Larger boxes".
std::function<void(Surface&)> ShipDesignScreen::inner_box() const {
    if (!art_->fonts) {
        return {};
    }
    if (!warning_.empty() && art_->warning) {
        return [this](Surface& to) { draw_warning_box(to, *art_->warning, *art_->fonts, warning_, light_frame()); };
    }
    if (!notice_.empty() && art_->notice) {
        return [this](Surface& to) { draw_notice_box(to, *art_->notice, *art_->fonts, notice_, kNoticeTextBaseMap); };
    }
    return {};
}

// The frame of the warning's lights: 0..6 and back.
std::size_t ShipDesignScreen::light_frame() const noexcept {
    constexpr int kLast = static_cast<int>(kWarningBoxFrames) - 1;
    const int step = (warning_tick_ / kWarningFrameTicks) % (2 * kLast);
    return static_cast<std::size_t>(step <= kLast ? step : 2 * kLast - step);
}

// The screen, an open box over its darkened picture, then the message boxes.
void ShipDesignScreen::draw(Surface& surface) {
    if (box_open()) {
        behind_.under = &under_;
        behind_.places = places_;
        behind_.wide_background = wide_background_.get();
        behind_.fill = fills();
        draw_ship_design(surface, *art_, behind_view_, behind_);
        darken(surface);
        darkened_ = surface.pixels();
        if (art_->fonts) {
            const DesignBoxLook look{.hover = box_hit(pointer_), .pressed = box_pressed_, .pulse = pulse()};
            in_middle(surface, [&](Surface& frame) {
                if (part_) {
                    part_->draw(frame, art_->boxes, *art_->fonts, art_->texts, look);
                } else if (special_) {
                    special_->draw(frame, art_->boxes, *art_->fonts, art_->texts, look);
                } else {
                    weapon_->draw(frame, art_->boxes, *art_->fonts, art_->texts, look);
                }
            });
        }
        if (picture_) {
            picture_->draw(surface, art_->boxes);
        }
    } else {
        ShipDesignLook look;
        const Hit h = hit(pointer_);
        look.under = &under_;
        look.places = places_;
        look.wide_background = wide_background_.get();
        look.typing = typing_;
        look.edit = edit_;
        look.cursor = access_look().calm || (ticks_ / kCursorTicks) % 2 == 0;
        look.hover_weapon = h.part == Part::weapon ? h.index : -1;
        look.hover_special = h.part == Part::special ? h.index : -1;
        look.hover_shield = h.part == Part::shield;
        look.hover_computer = h.part == Part::computer;
        look.weapon_fits = look.hover_weapon < 0 || design_.any_weapon_fits();
        look.special_fits = look.hover_special < 0 || design_.any_special_fits();
        look.pulse = pulse();
        look.held_size = held_size_;
        look.fill = fills();
        if (h == pressed_) {
            const auto row_y = [&](int slot) {
                int row = 0;
                for (const sim::DesignWeaponLine& w : design_.view().weapons) {
                    row += w.slot < slot ? 1 : 0;
                }
                return kWeaponRows + kRowPitch * row;
            };
            switch (h.part) {
                case Part::left:
                    look.pressed = art_->arrow_left;
                    look.pressed_at = kLeftAt;
                    break;
                case Part::right:
                    look.pressed = art_->arrow_right;
                    look.pressed_at = kRightAt;
                    break;
                case Part::plus:
                    look.pressed = art_->plus_down;
                    look.pressed_at = {kPlusX, row_y(h.index)};
                    break;
                case Part::minus:
                    look.pressed = art_->minus_down;
                    look.pressed_at = {kMinusX, row_y(h.index)};
                    break;
                case Part::clear:
                    look.pressed = art_->clear;
                    look.pressed_at = {kDesignClearAt.x + places_.clear_x(), kDesignClearAt.y + places_.down()};
                    break;
                case Part::cancel:
                    look.pressed = art_->cancel;
                    look.pressed_at = {kDesignCancelAt.x + places_.cancel_x(), kDesignCancelAt.y + places_.down()};
                    break;
                case Part::build:
                    look.pressed = art_->build;
                    look.pressed_at = {kDesignBuildAt.x + places_.build_x(), kDesignBuildAt.y + places_.down()};
                    break;
                case Part::fill: {
                    const Point corner = places_.fill_at().value_or(Point{});
                    look.pressed = art_->fill_down;
                    look.pressed_at = {corner.x + kDesignFillButton.x, corner.y + kDesignFillButton.y};
                    break;
                }
                default:
                    break;
            }
        }
        sim::ShipDesignView view = design_.view();
        view.can_build = view.can_build && store_;
        draw_ship_design(surface, *art_, view, look);
    }
    if (!notice_.empty() && art_->notice && art_->fonts) {
        in_middle(surface, [&](Surface& frame) {
            draw_notice_box(frame, *art_->notice, *art_->fonts, notice_, kNoticeTextBaseMap);
        });
    }
    if (!warning_.empty() && art_->warning && art_->fonts) {
        in_middle(surface, [&](Surface& frame) {
            draw_warning_box(frame, *art_->warning, *art_->fonts, warning_, light_frame());
        });
    }
}

}  // namespace openmoo2::ui
