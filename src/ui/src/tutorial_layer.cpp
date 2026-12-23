// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tutorial_layer.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/races_screen.hpp"
#include "openmoo2/ui/wide_colony.hpp"
#include "openmoo2/ui/wide_landscape.hpp"
#include "openmoo2/ui/wide_paintings.hpp"
#include "openmoo2/ui/wide_races.hpp"

namespace openmoo2::ui {
namespace {

// Padding, list height and frame colour of the tutorial box.
constexpr std::int32_t kTextPad = 10;
constexpr std::int32_t kListHeight = static_cast<std::int32_t>(kTutorialLines) * kTutorialLinePitch + 8;
constexpr formats::Vga6 kFrameColour{63, 34, 0};  // the orange of the original's pressed buttons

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
    // Two pixels of frame around a place, and one of air.
    return !render::intersect(a, {b.x - 3, b.y - 3, b.w + 6, b.h + 6}).empty();
}

// A box of one width: its size and where its buttons are in it.
struct Shape {
    MetalPanel panel{};
    render::Rect box{};  // at 0, 0
    std::vector<render::Rect> buttons{};
};

// The size of a box of one width and the fields of its buttons.
Shape shape_of(std::int32_t width, std::size_t buttons) {
    Shape out;
    out.panel.extra = {width - kMetalPanelSize.w, kListHeight - out.panel.list().h};
    out.box = out.panel.rect();
    for (std::size_t i = 0; i < buttons; ++i) {
        const std::int32_t centre =
            static_cast<std::int32_t>(2 * i + 1) * out.box.w / static_cast<std::int32_t>(2 * buttons);
        out.buttons.push_back(out.panel.button(centre, kTutorialButtonWidth));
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
    if (std::ranges::any_of(keep.box, [&](const render::Rect& r) { return meets(box, r); })) {
        return false;
    }
    return std::ranges::none_of(shape.buttons, [&](const render::Rect& b) {
        const render::Rect button{b.x + at.x, b.y + at.y, b.w, b.h};
        return std::ranges::any_of(keep.buttons, [&](const render::Rect& r) { return meets(button, r); });
    });
}

// The places the box likes, else every place beside something that has to stay free.
std::vector<render::Point> open_places(const Shape& shape, render::Size screen,
                                       const std::optional<render::Rect>& frame, const TutorialKeep& keep) {
    const std::int32_t w = shape.box.w;
    const std::int32_t h = shape.box.h;
    const std::int32_t low = screen.h - h - 62;  // above the map's button bar
    const std::int32_t right = screen.w - w - 115;
    const std::int32_t middle = (screen.w - w) / 2;
    const std::array<render::Point, 8> liked{{{30, low},
                                              {30, 30},
                                              {right, low},
                                              {right, 30},
                                              {middle, low},
                                              {middle, 30},
                                              {2, 2},
                                              {screen.w - w - 2, screen.h - h - 2}}};
    std::vector<render::Point> open;
    for (const render::Point at : liked) {
        if (fits(shape, at, screen, frame, keep)) {
            open.push_back(at);
        }
    }
    if (!open.empty()) {
        return open;
    }
    std::vector<std::int32_t> xs{2, screen.w - w - 2};
    std::vector<std::int32_t> ys{low, 30, 2, screen.h - h - 2};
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
                open.push_back({x, y});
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
                                              render::Size screen, std::size_t buttons, std::size_t turn) {
    for (const std::int32_t width : {kTutorialBoxWidth, kTutorialNarrowWidth}) {
        const Shape shape = shape_of(width, buttons);
        const std::vector<render::Point> open = open_places(shape, screen, frame, keep);
        if (open.empty()) {
            continue;
        }
        TutorialLayout out;
        out.panel = shape.panel;
        out.panel.at = open[turn % open.size()];
        out.box = out.panel.rect();
        for (const render::Rect& b : shape.buttons) {
            out.buttons.push_back({b.x + out.panel.at.x, b.y + out.panel.at.y, b.w, b.h});
        }
        return out;
    }
    return std::nullopt;
}

TutorialKeep tutorial_keep_free(std::string_view screen, const TutorialLive& live, render::Size picture) {
    const std::int32_t width = picture.w;
    TutorialKeep keep;
    const auto rows = static_cast<std::int32_t>(live.rows);
    if (screen == "main-menu") {
        keep.box.push_back({kMenuButtonX - 4 + MainMenuPlaces::for_width(width).menu_x(), kMenuButtonY.front() - 3, 170,
                            kMenuButtonY.back() - kMenuButtonY.front() + 23});
    } else if (screen == "galaxy-map" || screen == "fleet-panel") {
        const MapLayout map = MapLayout::for_canvas(picture);
        const std::int32_t bar = map.place(kColoniesButton).y - 4;
        keep.box.push_back(map.place(kGameButton));
        keep.box.push_back({0, bar, width, map.height - bar});
        const std::int32_t column = map.place(kValueBoxes.front()).x - 2;  // the values at the right are buttons too
        keep.buttons.push_back({column, 0, width - column, bar});
        if (live.fleet_box) {
            keep.box.push_back(*live.fleet_box);
        }
    } else if (screen == "colonies-list") {
        // The heads of the columns, the rows with a colony, the sort bar and RETURN.
        const std::int32_t shown = std::min(rows, static_cast<std::int32_t>(live.list.rows()));
        const std::int32_t top = live.list_at.y;
        keep.box.push_back({0, top, width, kListRowTop - 3 + shown * kListRowPitch});
        keep.box.push_back({0, top + 441 + live.list.down(), width, kScreenSize.h - 441});
    } else if (screen == "colony") {
        const ColonyFrame colony = colony_frame(picture);
        const render::Point at = colony.corner;
        keep.box.push_back(
            {at.x, at.y, colony.places.width, 192});  // everything about it, with the button for transports
        keep.box.push_back({at.x + 553 + colony.places.right_x(), at.y + 425 + colony.places.bottom_y(), 87,
                            55});  // LEADERS and RETURN
    } else if (screen == "races") {
        const RacesPlaces places = RacesPlaces::for_canvas(picture);
        for (std::size_t panel = 0; panel < std::min(live.rows, sim::kRacePanels); ++panel) {
            keep.box.push_back(races_field_rect(panel, places));
        }
        const std::int32_t left = kRacesButtons.front().x + places.buttons_x() - 3;
        keep.box.push_back(
            {left, kRacesButtons.front().y + places.down(), width - left, 43});  // the four buttons and RETURN
    }
    return keep;
}

// The buttons of a step, and of the offer to start the tutorial.
std::vector<std::string> tutorial_button_labels(bool german, bool last) {
    if (last) {
        return {german ? "Schließen" : "Close"};
    }
    return german ? std::vector<std::string>{"Auslassen", "Beenden"}
                  : std::vector<std::string>{"Skip step", "End guide"};
}

std::vector<std::string> tutorial_offer_labels(bool german) {
    return german ? std::vector<std::string>{"Ja", "Nein"} : std::vector<std::string>{"Yes", "No"};
}

// The screen place a step points at.
std::optional<render::Rect> tutorial_place_rect(TutorialPlace place, render::Size canvas) {
    const std::int32_t width = canvas.w;
    const MapLayout map = MapLayout::for_canvas(canvas);
    const auto [colony, corner] = colony_frame(canvas);
    switch (place) {
        case TutorialPlace::new_game:
            return render::Rect{kMenuButtonX - 4 + MainMenuPlaces::for_width(width).menu_x(), kMenuButtonY[2] - 3, 170,
                                23};
        case TutorialPlace::research:
            return map.place(kResearchReadout);
        case TutorialPlace::colonies_entry:
            return map.place(kColoniesButton);
        case TutorialPlace::turn_button:
            return map.place(kTurnButton);
        case TutorialPlace::races_entry:
            return map.place(kRacesButton);
        case TutorialPlace::colony_names:
            return render::Rect{12, 35, 90, 300};  // the name column of the list
        case TutorialPlace::colony_item:
            return render::Rect{corner.x + 505 + colony.right_x(), corner.y + 5, 132, 146};
        case TutorialPlace::colonists:
            return render::Rect{corner.x + kPopRowX + colony.colonists_x(), corner.y + 62,
                                kPopFieldWidth + colony.colonists, 90};
        case TutorialPlace::none:
        case TutorialPlace::home_star:
        case TutorialPlace::own_fleet:
        case TutorialPlace::colony_fleet:
            break;
    }
    return std::nullopt;
}

// Shows a step's box; a new step forgets a held button.
void TutorialLayer::show(TutorialBox box, render::Size screen) {
    if (!box_ || box_->title != box.title) {
        pressed_.reset();  // another step: a button held down stands for nothing
    }
    box_ = std::move(box);
    screen_ = screen;
}

std::optional<TutorialLayout> TutorialLayer::layout() const {
    if (!box_) {
        return std::nullopt;
    }
    return tutorial_layout(box_->frame, box_->keep, screen_, box_->buttons.size(), turn_);
}

// Takes the inputs that are the box's: its buttons, a click on its body, everything while modal.
TutorialLayer::Answer TutorialLayer::handle(const InputEvent& event) {
    Answer answer;
    if (event.type == InputEvent::Type::mouse_up && holds_) {
        // The release of our press is ours, also when the box has gone meanwhile.
        holds_ = false;
        answer.taken = true;
        if (const auto at = layout(); at && pressed_) {
            if (*pressed_ < at->buttons.size() && at->buttons[*pressed_].contains(event.pos)) {
                OPENMOO2_LOG_DEBUG("ui", "tutorial: button {} clicked", *pressed_);
                answer.button = pressed_;
            }
        }
        pressed_.reset();
        return answer;
    }
    if (!box_ || event.type == InputEvent::Type::mouse_move) {
        return answer;
    }
    const auto at = layout();
    const bool inside = at && at->box.contains(event.pos);
    answer.taken = inside || box_->modal;
    if (event.type != InputEvent::Type::mouse_down || !answer.taken) {
        return answer;
    }
    holds_ = true;
    pressed_.reset();
    if (event.button != MouseButton::left) {
        return answer;
    }
    for (std::size_t i = 0; at && i < at->buttons.size(); ++i) {
        if (at->buttons[i].contains(event.pos)) {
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

// The frame round the place pointed at, then the box with heading, text and buttons.
void TutorialLayer::draw(Surface& surface) const {
    if (!box_ || !art_ || art_->frame.empty()) {
        return;
    }
    const auto at = layout();
    surface.clear_clip();
    NativePainter painter(surface, art_->palette, art_->fonts.get());
    if (box_->frame) {
        const render::Rect f = *box_->frame;
        const std::uint8_t colour = painter.colour(kFrameColour);
        render::Framebuffer8& fb = surface.pixels();
        fb.fill_rect({f.x - 2, f.y - 2, f.w + 4, 2}, colour);
        fb.fill_rect({f.x - 2, f.y + f.h, f.w + 4, 2}, colour);
        fb.fill_rect({f.x - 2, f.y, 2, f.h}, colour);
        fb.fill_rect({f.x + f.w, f.y, 2, f.h}, colour);
    }
    if (!at) {
        return;
    }
    painter.image(cut_frame(art_->frame, {at->box.w, at->box.h}), at->panel.at);
    const TextLook title{.font = 4,
                         .shade = {30, 30, 33},
                         .body = {49, 49, 51},
                         .outline = 1,
                         .outline_colour = {9, 9, 11},
                         .bold = true};
    // The heading is in capitals. The font's capital umlauts look like small letters (German): such a heading keeps
    // its own case.
    const bool plain = std::ranges::all_of(box_->title, [](char c) { return static_cast<unsigned char>(c) < 0x80U; });
    painter.text(title, {at->box.x + at->box.w / 2, at->box.y + 14}, plain ? upper_utf8(box_->title) : box_->title,
                 TextPlace::centre);
    const TextLook body{.font = 2, .shade = {26, 27, 31}, .body = {52, 54, 58}};
    const render::Rect list = at->panel.list();
    render::Point line{list.x + kTextPad, list.y + 5};
    std::size_t lines = 0;
    for (const std::string& text : painter.wrap(body, box_->text, list.w - 2 * kTextPad)) {
        if (lines++ == kTutorialLines) {
            break;
        }
        painter.line(body, line, text);
        line.y += kTutorialLinePitch;
    }
    for (std::size_t i = 0; i < at->buttons.size(); ++i) {
        draw_socket(painter, *art_, at->buttons[i]);
        draw_button(painter, art_->button, at->buttons[i], box_->buttons[i], pressed_ == i, true);
    }
}

}  // namespace openmoo2::ui
