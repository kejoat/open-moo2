// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tutorial_layer.hpp"

#include <algorithm>
#include <cstdlib>
#include <span>
#include <utility>
#include <vector>

#include "openmoo2/core/font_letters.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/races_screen.hpp"
#include "openmoo2/ui/wide_colony.hpp"
#include "openmoo2/ui/wide_landscape.hpp"
#include "openmoo2/ui/wide_lists.hpp"
#include "openmoo2/ui/wide_paintings.hpp"
#include "openmoo2/ui/wide_races.hpp"

namespace openmoo2::ui {
namespace {

// Padding and list height of the tutorial box.
constexpr std::int32_t kTextPad = 10;
constexpr std::int32_t kListPad = 8;
constexpr std::array<std::int32_t, 3> kUsualWidths{kTutorialBoxWidth, kTutorialNarrowWidth, kTutorialColumnWidth};
// What a guide's box may be where the usual widths find no room: a low, wide one.
constexpr std::array<std::int32_t, 6> kFitWidths{
    kTutorialBoxWidth, kTutorialNarrowWidth, kTutorialColumnWidth, 440, 560, 620};

// The metal dialog's picture, cut to `size`: the border stays, the middle of the dialog repeats between it.
PixelImage cut_frame(const PixelImage& frame, render::Size size) {
    const MetalPanel whole{};
    const render::Rect list = whole.list();
    const auto source = [](std::int32_t out, std::int32_t length, std::int32_t full, std::int32_t lead,
                           std::int32_t tail) {
        if (out >= length - tail) {
            return full - (length - out);
        }
        return out < lead ? out : lead + (out - lead) % (full - lead - tail);
    };
    const std::int32_t right = frame.size.w - list.x - list.w;
    const std::int32_t bottom = frame.size.h - list.y - list.h;
    PixelImage out(size);
    for (std::int32_t y = 0; y < size.h; ++y) {
        const std::int32_t sy = source(y, size.h, frame.size.h, list.y, bottom);
        for (std::int32_t x = 0; x < size.w; ++x) {
            out.set(x, y, frame.at(source(x, size.w, frame.size.w, list.x, right), sy));
        }
    }
    return out;
}

// Whether a box would cover, or nearly touch, a place.
bool meets(const render::Rect& a, const render::Rect& b) {
    // Room for a mark around a place.
    return !render::intersect(a, {b.x - 3, b.y - 3, b.w + 6, b.h + 6}).empty();
}

// A box of one width: its size and where its buttons are in it.
struct Shape {
    MetalPanel panel{};
    render::Rect box{};  // at 0, 0
    std::vector<render::Rect> buttons{};
};

// The size of a box of one width and the fields of its buttons.
Shape shape_of(TutorialSize size, std::size_t buttons) {
    const std::int32_t width = size.width;
    const std::int32_t high = static_cast<std::int32_t>(size.lines) * kTutorialLinePitch + kListPad;
    Shape out;
    out.panel.extra = {width - kMetalPanelSize.w, high - out.panel.list().h};
    out.box = out.panel.rect();
    for (std::size_t i = 0; i < buttons; ++i) {
        const std::int32_t centre =
            static_cast<std::int32_t>(2 * i + 1) * out.box.w / static_cast<std::int32_t>(2 * buttons);
        out.buttons.push_back(out.panel.button(centre, std::min(kTutorialButtonWidth, width / 2 - 10)));
    }
    return out;
}

// Whether a box at a place stays on the screen and off everything that must stay free.
bool fits(const Shape& shape, render::Point at, render::Size screen, const std::optional<render::Rect>& frame,
          const TutorialKeep& keep) {
    const render::Rect box{at.x, at.y, shape.box.w, shape.box.h};
    if (at.x < 0 || at.y < 0 || at.x + box.w > screen.w || at.y + box.h > screen.h) {
        return false;
    }
    if (frame && meets(box, *frame)) {
        return false;
    }
    if (!keep.columns.empty() && std::ranges::none_of(keep.columns, [&](const render::Rect& c) {
            return box.x >= c.x + kTutorialGap && box.x + box.w <= c.x + c.w - kTutorialGap;
        })) {
        return false;
    }
    if (std::ranges::any_of(keep.box, [&](const render::Rect& r) { return meets(box, r); })) {
        return false;
    }
    return std::ranges::none_of(shape.buttons, [&](const render::Rect& b) {
        const render::Rect button{b.x + at.x, b.y + at.y, b.w, b.h};
        return std::ranges::any_of(keep.buttons, [&](const render::Rect& r) { return meets(button, r); });
    });
}

// The places the box likes, else every place beside something that has to stay free.
// With the number of the liked place, beginning at `corner`.
struct Open {
    render::Point at{};
    std::size_t corner = 0;
};
std::vector<Open> open_places(const Shape& shape, render::Size screen, const std::optional<render::Rect>& frame,
                              const TutorialKeep& keep, std::size_t corner) {
    const std::int32_t w = shape.box.w;
    const std::int32_t h = shape.box.h;
    // The corners of the screen's inside, then the middle of its lower and upper edge, all as far from the frame.
    const render::Rect in = keep.inside.empty() ? render::Rect{0, 0, screen.w, screen.h} : keep.inside;
    const std::int32_t left = in.x + kTutorialGap;
    const std::int32_t high = in.y + kTutorialGap;
    const std::int32_t low = in.y + in.h - kTutorialGap - h;
    const std::int32_t right = in.x + in.w - kTutorialGap - w;
    const std::int32_t middle = in.x + (in.w - w) / 2;
    const std::array<render::Point, 6> liked{
        {{left, low}, {left, high}, {right, low}, {right, high}, {middle, low}, {middle, high}}};
    std::vector<Open> open;
    for (std::size_t i = 0; i < liked.size(); ++i) {
        const std::size_t n = (corner + i) % liked.size();
        if (fits(shape, liked[n], screen, frame, keep)) {
            open.push_back({liked[n], n});
        }
    }
    if (!open.empty()) {
        return open;
    }
    std::vector<std::int32_t> xs{2, screen.w - w - 2};
    if (!keep.columns.empty()) {
        xs = {left, right};
    }
    if (w > kTutorialBoxWidth) {
        xs.insert(xs.begin(), middle);
    }
    // At last against the edge of the picture: between it and a box of the game.
    std::vector<std::int32_t> ys{low, high, 2, screen.h - h - 2, screen.h - h, 0};
    const auto beside = [&](const render::Rect& r) {
        xs.insert(xs.end(), {r.x - 3 - w, r.x + r.w + 3});
        ys.insert(ys.end(), {r.y - 3 - h, r.y + r.h + 3});
    };
    std::ranges::for_each(keep.box, beside);
    std::ranges::for_each(keep.buttons, beside);
    if (frame) {
        beside(*frame);
    }
    for (const std::int32_t y : ys) {
        for (const std::int32_t x : xs) {
            if (fits(shape, {x, y}, screen, frame, keep)) {
                open.push_back({{x, y}, corner});
            }
        }
    }
    return open;
}

// The colony screen in a picture: in its middle when the picture is larger than the screen can get.
struct ColonyFrame {
    ColonyPlaces places{};
    render::Point corner{};
};
ColonyFrame colony_frame(render::Size picture) {
    const render::Size own{std::min(picture.w, kLandscapeLargest.w), std::min(picture.h, kLandscapeLargest.h)};
    return {ColonyPlaces::for_canvas(own), {(picture.w - own.w) / 2, (picture.h - own.h) / 2}};
}

}  // namespace

std::optional<TutorialLayout> tutorial_layout(const std::optional<render::Rect>& frame, const TutorialKeep& keep,
                                              render::Size screen, std::size_t buttons, std::size_t turn,
                                              std::span<const TutorialSize> sizes, std::size_t corner) {
    static constexpr std::array<TutorialSize, 3> kUsual{{{kUsualWidths[0]}, {kUsualWidths[1]}, {kUsualWidths[2]}}};
    for (const TutorialSize size : sizes.empty() ? std::span<const TutorialSize>{kUsual} : sizes) {
        const Shape shape = shape_of(size, buttons);
        const std::vector<Open> open = open_places(shape, screen, frame, keep, corner);
        if (open.empty()) {
            continue;
        }
        TutorialLayout out;
        out.panel = shape.panel;
        out.panel.at = open[turn % open.size()].at;
        out.corner = open[turn % open.size()].corner;
        out.box = out.panel.rect();
        for (const render::Rect& b : shape.buttons) {
            out.buttons.push_back({b.x + out.panel.at.x, b.y + out.panel.at.y, b.w, b.h});
        }
        return out;
    }
    return std::nullopt;
}

// The inner edges of the frames, measured on the pictures; in a larger picture they move as the screens' parts do.
render::Rect tutorial_inside(std::string_view screen, render::Size picture) {
    if (screen == "main-menu") {
        // The device in the middle of the lower rail stands higher than the corner struts beside it.
        constexpr std::int32_t kSide = 40, kTop = 42, kStrut = 438, kDevice = 432, kDeviceLeft = 182;
        const std::int32_t device = (picture.w - kScreenSize.w) / 2 + kDeviceLeft;
        const bool above_device = kSide + 2 * kTutorialGap + kTutorialBoxWidth > device;
        return {kSide, kTop, picture.w - 2 * kSide, (above_device ? kDevice : kStrut) - kTop};
    }
    if (screen == "galaxy-map" || screen == "fleet-panel") {
        const render::ClipRect map = MapLayout::for_canvas(picture).area();
        return {map.x1, map.y1, map.x2 - map.x1 + 1, map.y2 - map.y1 + 1};
    }
    if (screen == "colonies-list") {
        // The table; the boxes below it and the sort bar stay in sight.
        const render::Size own{std::min(picture.w, kLargestListCanvas.w), std::min(picture.h, kLargestListCanvas.h)};
        const render::Point at{(picture.w - own.w) / 2, (picture.h - own.h) / 2};
        const auto rows = static_cast<std::int32_t>(ColoniesListLayout::for_canvas(own).rows());
        return {at.x + 10, at.y + kListFieldTop, own.w - 30, rows * kListRowPitch};
    }
    if (screen == "colony") {
        // No frame: the landscape between the panel, the edges and the row of the garrison.
        const auto [places, corner] = colony_frame(picture);
        constexpr std::int32_t kPanelEnd = 157, kGarrison = 448;
        return {corner.x, corner.y + kPanelEnd, places.width, kGarrison - kPanelEnd + places.bottom_y()};
    }
    if (screen == "races") {
        return {14, 44, picture.w - 28, picture.h - 57};
    }
    return {0, 0, picture.w, picture.h};
}

TutorialKeep tutorial_keep_free(std::string_view screen, render::Size picture) {
    const std::int32_t width = picture.w;
    TutorialKeep keep;
    keep.inside = tutorial_inside(screen, picture);
    if (screen == "galaxy-map" || screen == "fleet-panel") {
        const MapLayout map = MapLayout::for_canvas(picture);
        const std::int32_t bar = map.place(kColoniesButton).y - 4;
        keep.box.push_back(map.place(kGameButton));
        keep.box.push_back({0, bar, width, map.height - bar});
        const std::int32_t column = map.place(kValueBoxes.front()).x - 2;  // the values at the right are buttons too
        keep.buttons.push_back({column, 0, width - column, bar});
    } else if (screen == "colony") {
        const ColonyFrame colony = colony_frame(picture);
        const render::Point at = colony.corner;
        keep.box.push_back(
            {at.x, at.y, colony.places.width, 192});  // everything about it, with the button for transports
        keep.box.push_back({at.x + 553 + colony.places.right_x(), at.y + 425 + colony.places.bottom_y(), 87,
                            55});  // LEADERS and RETURN
    } else if (screen == "races") {
        const RacesPlaces places = RacesPlaces::for_canvas(picture);
        // The plates of the two columns, without the pipe between them.
        constexpr std::int32_t kSide = 14, kColumn = 298;  // not an empire: pixels
        const std::int32_t column = kColumn + places.half();
        keep.columns = {{kSide, 0, column, picture.h}, {width - kSide - column, 0, column, picture.h}};
        const std::int32_t left = kRacesButtons.front().x + places.buttons_x() - 3;
        keep.box.push_back(
            {left, kRacesButtons.front().y + places.down(), width - left, 43});  // the four buttons and RETURN
    }
    return keep;
}

// The buttons of a step, and of the question of the first start.
std::vector<std::string> tutorial_button_labels(bool german) {
    return german ? std::vector<std::string>{"Auslassen", "Beenden"}
                  : std::vector<std::string>{"Skip step", "End guide"};
}

std::vector<std::string> tutorial_offer_labels(bool german) {
    return german ? std::vector<std::string>{"Ja", "Nein"} : std::vector<std::string>{"Yes", "No"};
}

// Shows a step's box; a new step forgets a held button.
void TutorialLayer::show(TutorialBox box, render::Size screen, const BoxScale& boxes) {
    if (!box_ || box_->title != box.title) {
        pressed_.reset();  // another step: a button held down stands for nothing
    }
    if (!box_ || !box_->mark || !box.mark || box_->mark->place != box.mark->place) {
        ticks_ = 0;  // a new place begins lit
    }
    if (!box_ || box_->screen != box.screen) {
        corner_ = 0;
    }
    if (!box_ || box_->text != box.text) {
        sizes_.clear();
        turn_ = box.close_fit ? 0 : turn_;  // moved aside for one text only
        rest_.begin(clock_);
        if (marked_) {
            marked_ = 0;
        }
    }
    box_ = std::move(box);
    boxes_ = boxes.factor > 1 ? boxes : BoxScale::over(screen, 1);
}

// A mark's place in the dots of the box.
render::Rect TutorialLayer::in_boxes(const TutorialMark& mark) const {
    return mark.on_boxes ? mark.place : boxes_.to_box(mark.place);
}

std::optional<render::Rect> TutorialLayer::place_in_boxes() const {
    return box_->mark ? std::optional{in_boxes(*box_->mark)} : std::nullopt;
}

// What must stay free, in the dots of the box.
TutorialKeep TutorialLayer::keep_in_boxes() const {
    TutorialKeep keep = box_->keep;
    for (auto* places : {&keep.box, &keep.rather, &keep.buttons, &keep.columns}) {
        for (render::Rect& r : *places) {
            r = boxes_.to_box(r);
        }
    }
    keep.inside = keep.inside.empty() ? keep.inside : boxes_.to_box(keep.inside);
    for (const TutorialMark& more : box_->more_marks) {
        keep.box.push_back(in_boxes(more));
    }
    return keep;
}

// The frames of light round the marks (#2501), in the dots of the box; the ring of a star is in `rather` already.
std::vector<render::Rect> TutorialLayer::light_in_boxes() const {
    std::vector<render::Rect> out;
    const auto add = [&](const TutorialMark& mark) {
        if (mark.light && !mark.ring_in) {
            const render::Rect area = mark_light_area(mark);
            out.push_back(mark.on_boxes ? area : boxes_.to_box(area));
        }
    };
    if (box_->mark) {
        add(*box_->mark);
    }
    std::ranges::for_each(box_->more_marks, add);
    return out;
}

// Where the box covers nothing it must keep free.
std::optional<TutorialLayout> TutorialLayer::free_layout() const {
    if (!box_) {
        return std::nullopt;
    }
    const TutorialKeep keep = keep_in_boxes();
    const auto within = [this](const TutorialKeep& free) {
        return tutorial_layout(place_in_boxes(), free, boxes_.picture, box_->buttons.size(), turn_, sizes_,
                               box_->close_fit ? corner_ : 0);
    };
    // What it rather leaves free, first with the light round the marks, then without, then that light alone.
    // A click on the box asks for another place: then a part of the light may lie under it.
    const std::vector<render::Rect> light = turn_ == 0 ? light_in_boxes() : std::vector<render::Rect>{};
    for (const bool rather : {true, false}) {
        for (const bool lit : {true, false}) {
            if ((rather && keep.rather.empty()) || (lit && light.empty()) || (!rather && !lit)) {
                continue;
            }
            TutorialKeep more = keep;
            if (rather) {
                more.box.insert(more.box.end(), keep.rather.begin(), keep.rather.end());
            }
            if (lit) {
                more.box.insert(more.box.end(), light.begin(), light.end());
            }
            if (auto at = within(more)) {
                return at;
            }
        }
    }
    return within(keep);
}

std::optional<TutorialLayout> TutorialLayer::layout() const {
    const auto at = free_layout();
    if (at || !box_ || !box_->close_fit) {
        return at;
    }
    // Better over a part of the window than no words and no buttons at all: only the marked places stay free.
    TutorialKeep marks;
    marks.inside = {0, 0, boxes_.picture.w, boxes_.picture.h};
    for (const TutorialMark& more : box_->more_marks) {
        marks.box.push_back(in_boxes(more));
    }
    return tutorial_layout(place_in_boxes(), marks, boxes_.picture, box_->buttons.size(), turn_, sizes_, corner_);
}

// Keeps the second half of a double click from what has come to its place.
bool TutorialLayer::second_click(const InputEvent& event) {
    constexpr std::int64_t kSecondClick = 30;  // ticks, as in ScreenStack
    constexpr std::int32_t kSamePlace = 12;    // pixels of the picture
    if (event.button != MouseButton::left) {
        return false;
    }
    if (event.type == InputEvent::Type::mouse_up) {
        return std::exchange(swallowed_, false);
    }
    if (event.type != InputEvent::Type::mouse_down) {
        return false;
    }
    const auto at = layout();
    const bool on_box = at && at->box.contains(boxes_.to_box(event.pos));
    // The system may allow more time for a double click than the fixed half second.
    const bool quick = last_press_ && (clock_ - last_press_->tick < kSecondClick || event.clicks % 2 == 0);
    if (quick && (on_box || last_press_->on_box) && std::abs(event.pos.x - last_press_->at.x) <= kSamePlace &&
        std::abs(event.pos.y - last_press_->at.y) <= kSamePlace) {
        OPENMOO2_LOG_DEBUG("ui", "tutorial: second click at {},{} ignored", event.pos.x, event.pos.y);
        swallowed_ = true;
        return true;
    }
    last_press_ = Press{.tick = clock_, .at = event.pos, .on_box = on_box};
    swallowed_ = false;
    return false;
}

bool TutorialLayer::covers(render::Point at) const {
    const auto place = layout();
    return place && place->box.contains(boxes_.to_box(at));
}

// Takes the inputs that are the box's: its buttons, a click on its body, everything while modal.
TutorialLayer::Answer TutorialLayer::handle(const InputEvent& event) {
    Answer answer;
    if (event.type != InputEvent::Type::mouse_move || event.pos != hand_) {
        marked_.reset();
    }
    hand_ = event.pos;
    if (event.type == InputEvent::Type::mouse_up && holds_ && event.button == held_button_) {
        // The release of our press is ours, also when the box has gone meanwhile.
        holds_ = false;
        answer.taken = true;
        if (const auto at = layout(); at && pressed_) {
            if (*pressed_ < at->buttons.size() && at->buttons[*pressed_].contains(boxes_.to_box(event.pos))) {
                OPENMOO2_LOG_DEBUG("ui", "tutorial: button {} clicked", *pressed_);
                answer.button = pressed_;
            }
        }
        pressed_.reset();
        return answer;
    }
    // So is every other release the screens': they saw the press, and what it began must end.
    if (!box_ || event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_up) {
        return answer;
    }
    const auto at = layout();
    const render::Point pointer = boxes_.to_box(event.pos);
    const bool inside = at && at->box.contains(pointer);
    answer.taken = inside || box_->modal;
    if (event.type != InputEvent::Type::mouse_down || !answer.taken) {
        return answer;
    }
    if (holds_ && event.button != held_button_) {
        return answer;  // the first button keeps the box, and the click that began with it
    }
    holds_ = true;
    held_button_ = event.button;
    pressed_.reset();
    if (event.button != MouseButton::left) {
        return answer;
    }
    for (std::size_t i = 0; at && i < at->buttons.size(); ++i) {
        if (at->buttons[i].contains(pointer)) {
            pressed_ = i;
            return answer;
        }
    }
    if (inside && !box_->modal) {
        OPENMOO2_LOG_DEBUG("ui", "tutorial: box moved aside");
        ++turn_;  // a click on the body: the box moves away from what it hides
    }
    return answer;
}

TutorialLayer::Answer TutorialLayer::key(const InputEvent& event) {
    Answer answer;
    const auto step = mark_step(event);
    const bool presses = mark_presses(event);
    if (!box_ || box_->buttons.empty() || !(step || presses)) {
        return answer;
    }
    answer.taken = true;
    if (!marked_) {
        marked_ = 0;
        if (presses) {
            rest_.pressed(clock_);
        }
    } else if (step) {
        rest_.moved();
        const std::size_t count = box_->buttons.size();
        if (*step == MarkStep::right || *step == MarkStep::next) {
            marked_ = (*marked_ + 1) % count;
        } else if (*step == MarkStep::left || *step == MarkStep::previous) {
            marked_ = (*marked_ + count - 1) % count;
        }
    } else if (!rest_.too_soon(clock_)) {
        OPENMOO2_LOG_DEBUG("ui", "tutorial: button {} pressed by key", *marked_);
        answer.button = marked_;
    }
    return answer;
}

namespace {

// The lines of a text in a box of this width.
std::size_t lines_of(const NativePainter& painter, std::string_view text, std::int32_t width) {
    const std::int32_t room = shape_of({.width = width}, 2).panel.list().w - 2 * kTextPad;
    return wrap_paragraphs(painter, {.font = 2}, text, room, true).size();
}

// Whether the box holds the text at one of its widths.
bool holds(const NativePainter& painter, std::string_view text) {
    return std::ranges::any_of(kFitWidths,
                               [&](std::int32_t width) { return lines_of(painter, text, width) <= kTutorialLines; });
}

// Whether the heading is wider than `room` as draw_metal_title writes it: in the drawn letters at their narrowest, or,
// with a sign that has none, in the game's font.
bool too_wide(const NativePainter& painter, const std::string& title, std::int32_t room) {
    const std::string words = upper_utf8(title);
    return can_letter(words) ? letter_word(words, kTitleLetters, kLetterTiers - 1).size.w > room
                             : painter.width({.font = 4, .outline = 1, .bold = true}, words) > room;
}

// A heading of an author may be wider than the box: its words lose their end, the page count behind them stays (#2001).
// `measures` counts the widths it measures.
std::string fitting_title(const NativePainter& painter, const std::string& title, std::int32_t room,
                          std::size_t& measures) {
    ++measures;
    if (!too_wide(painter, title, room)) {
        return title;
    }
    const std::size_t blank = title.rfind(' ');
    const std::string tail = blank == std::string::npos ? std::string{} : title.substr(blank);
    const std::string head = title.substr(0, blank);
    std::vector<std::size_t> ends{0};  // where each letter of the head ends
    for (std::size_t at = 0; at < head.size();) {
        at += utf8_sign(std::string_view{head}.substr(at));
        ends.push_back(at);
    }
    std::size_t fits = 0, over = ends.size();  // letters kept: halved until the most that still fit are found
    while (fits + 1 < over) {
        const std::size_t middle = (fits + over) / 2;
        ++measures;
        (too_wide(painter, head.substr(0, ends[middle]) + "..." + tail, room) ? over : fits) = middle;
    }
    return head.substr(0, ends[fits]) + "..." + tail;
}

}  // namespace

bool tutorial_text_fits(const MetalArt& art, std::string_view text) {
    Surface surface;
    const NativePainter painter(surface, art.palette, art.fonts.get());
    // The measure from before the box turned pages, to the letter: a line break is a sign without width in it. It only
    // says which campaign is refused; no other one is refused now than then.
    return std::ranges::any_of(kFitWidths, [&](std::int32_t width) {
        const std::int32_t room = shape_of({.width = width}, 2).panel.list().w - 2 * kTextPad;
        return painter.wrap({.font = 2}, text, room).size() <= kTutorialLines;
    });
}

std::vector<std::string> tutorial_text_pages(const MetalArt& art, std::string_view text) {
    Surface surface;
    const NativePainter painter(surface, art.palette, art.fonts.get());
    std::vector<std::string> pages;
    std::string page;
    // Word by word, each with the blank or line break before it.
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = std::min(text.find_first_of(" \n", at + 1), text.size());
        std::string_view word = text.substr(at, end - at);
        at = end;
        const std::string_view bare = word.substr(std::min(word.find_first_not_of(" \n"), word.size()));
        if (page.empty()) {
            word = bare;
        }
        const std::string longer = page + std::string{word};
        if (!page.empty() && !holds(painter, longer)) {
            page.erase(page.find_last_not_of(" \n") + 1);
            pages.push_back(std::exchange(page, std::string{bare}));
        } else {
            page = longer;
        }
    }
    page.erase(page.find_last_not_of(" \n") + 1);
    if (!page.empty() || pages.empty()) {
        pages.push_back(std::move(page));
    }
    return pages;
}

// The mark of the place pointed at, then the box with heading, text and buttons.
void TutorialLayer::draw(Surface& surface) {
    if (!box_ || !art_ || art_->frame.empty()) {
        return;
    }
    surface.clear_clip();
    if (sizes_.empty()) {
        const NativePainter painter(surface, art_->palette, art_->fonts.get());
        if (box_->close_fit) {
            for (const std::int32_t width : kFitWidths) {
                const std::size_t lines = lines_of(painter, box_->text, width);
                if (lines <= kTutorialLines) {
                    sizes_.push_back({width, std::max<std::size_t>(lines, 1)});
                }
            }
        } else {  // a question: of the usual widths, and higher when its text needs more lines (#2606)
            for (const std::int32_t width : kUsualWidths) {
                sizes_.push_back({width, std::max(lines_of(painter, box_->text, width), kTutorialLines)});
            }
        }
    }
    const auto at = layout();
    if (at && box_->close_fit && turn_ == 0) {
        corner_ = at->corner;
    }
    draw_marks(surface, false);
    draw_over(surface, boxes_, [&](Surface& on) {
        draw_marks(on, true);
        if (at) {
            draw_box(on, *at);
        }
    });
}

// The marks on the picture itself, or those in a box, which has dots of its own.
void TutorialLayer::draw_marks(Surface& surface, bool on_boxes) const {
    std::vector<const TutorialMark*> here;
    const auto add = [&](const TutorialMark& mark) {
        if (mark.on_boxes == on_boxes) {
            here.push_back(&mark);
        }
    };
    if (box_->mark) {
        add(*box_->mark);
    }
    std::ranges::for_each(box_->more_marks, add);
    if (here.empty()) {
        return;
    }
    NativePainter painter(surface, art_->palette, art_->fonts.get());
    for (const TutorialMark* mark : here) {
        draw_star_ring(painter, *mark, ticks_);
        draw_tutorial_mark(painter, marks_.get(), *mark, ticks_);
    }
}

// The box with heading, text and buttons.
void TutorialLayer::draw_box(Surface& surface, const TutorialLayout& layout) const {
    const TutorialLayout* const at = &layout;
    NativePainter painter(surface, art_->palette, art_->fonts.get());
    painter.image(cut_frame(art_->frame, {at->box.w, at->box.h}), at->panel.at);
    constexpr std::int32_t kTitleDown = 17, kTitleRoom = 20;  // as in the metal dialogs
    const std::int32_t room = at->box.w - 2 * kTitleRoom;
    if (box_->title != title_of_ || room != title_room_) {  // once per heading and width, not for every picture
        title_of_ = box_->title;
        title_room_ = room;
        title_shown_ = fitting_title(painter, title_of_, room, title_measures_);
    }
    draw_metal_title(painter, title_shown_, {at->box.x + at->box.w / 2, at->box.y + kTitleDown}, room);
    const TextLook body = lit_ > 0 ? TextLook{.font = 2, .shade = {34, 35, 40}, .body = {63, 63, 63}}
                                   : TextLook{.font = 2, .shade = {26, 27, 31}, .body = {52, 54, 58}};
    const render::Rect list = at->panel.list();
    render::Point line{list.x + kTextPad, list.y + 5};
    const std::int32_t end = list.y + list.h;
    for (const std::string& text : wrap_paragraphs(painter, body, box_->text, list.w - 2 * kTextPad, true)) {
        if (line.y + kTutorialLinePitch > end) {
            break;
        }
        painter.line(body, line, text);
        line.y += kTutorialLinePitch;
    }
    for (std::size_t i = 0; i < at->buttons.size(); ++i) {
        draw_socket(painter, *art_, at->buttons[i]);
        draw_button(painter, art_->button, at->buttons[i], box_->buttons[i], pressed_ == i, true);
    }
    if (marked_ && *marked_ < at->buttons.size()) {
        draw_field_mark(surface, at->buttons[*marked_]);
    }
}

}  // namespace openmoo2::ui
