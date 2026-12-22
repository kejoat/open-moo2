// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tutorial_layer.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/wide_colony.hpp"
#include "openmoo2/ui/wide_paintings.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::int32_t kTextPad = 10;
constexpr std::int32_t kListHeight = static_cast<std::int32_t>(kTutorialLines) * kTutorialLinePitch + 8;
constexpr std::int32_t kButtonWidth = 140;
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

bool overlaps(const render::Rect& a, const std::optional<render::Rect>& frame) {
    // Two pixels of frame around the place, and one of air.
    return frame && !render::intersect(a, {frame->x - 3, frame->y - 3, frame->w + 6, frame->h + 6}).empty();
}

}  // namespace

TutorialLayout tutorial_layout(const std::optional<render::Rect>& frame, render::Size screen, std::size_t buttons,
                               std::size_t turn) {
    MetalPanel panel{};
    panel.extra = {kTutorialBoxWidth - kMetalPanelSize.w, kListHeight - panel.list().h};
    const render::Size size{panel.rect().w, panel.rect().h};
    const std::int32_t low = screen.h - size.h - 62;  // above the map's button bar
    const std::int32_t right = screen.w - size.w - 115;
    const std::int32_t middle = (screen.w - size.w) / 2;
    const std::array<render::Point, 8> places{{{30, low},
                                               {30, 30},
                                               {right, low},
                                               {right, 30},
                                               {middle, low},
                                               {middle, 30},
                                               {2, 2},
                                               {screen.w - size.w - 2, screen.h - size.h - 2}}};
    std::vector<render::Point> open;
    for (const render::Point at : places) {
        if (!overlaps({at.x, at.y, size.w, size.h}, frame)) {
            open.push_back(at);
        }
    }
    TutorialLayout out;
    out.panel = panel;
    out.panel.at = open.empty() ? places[0] : open[turn % open.size()];
    out.box = out.panel.rect();
    for (std::size_t i = 0; i < buttons; ++i) {
        const std::int32_t centre =
            static_cast<std::int32_t>(2 * i + 1) * size.w / static_cast<std::int32_t>(2 * buttons);
        out.buttons.push_back(out.panel.button(centre, kButtonWidth));
    }
    return out;
}

std::optional<render::Rect> tutorial_place_rect(TutorialPlace place, std::int32_t width) {
    const MapLayout map = MapLayout::for_width(width);
    const ColonyPlaces colony = ColonyPlaces::for_width(width);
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
            return render::Rect{505 + colony.right_x(), 5, 132, 146};
        case TutorialPlace::colonists:
            return render::Rect{kPopRowX + colony.colonists_x(), 62, kPopFieldWidth + colony.colonists, 90};
        case TutorialPlace::none:
        case TutorialPlace::home_star:
        case TutorialPlace::own_fleet:
        case TutorialPlace::colony_fleet:
            break;
    }
    return std::nullopt;
}

void TutorialLayer::show(TutorialBox box, render::Size screen) {
    if (!box_ || box_->title != box.title) {
        pressed_.reset();  // another step: a button held down stands for nothing
    }
    box_ = std::move(box);
    screen_ = screen;
}

TutorialLayout TutorialLayer::layout() const {
    return box_ ? tutorial_layout(box_->frame, screen_, box_->buttons.size(), turn_) : TutorialLayout{};
}

TutorialLayer::Answer TutorialLayer::handle(const InputEvent& event) {
    Answer answer;
    if (event.type == InputEvent::Type::mouse_up && holds_) {
        // The release of our press is ours, also when the box has gone meanwhile.
        holds_ = false;
        answer.taken = true;
        if (box_ && pressed_) {
            const TutorialLayout at = layout();
            if (*pressed_ < at.buttons.size() && at.buttons[*pressed_].contains(event.pos)) {
                answer.button = pressed_;
            }
        }
        pressed_.reset();
        return answer;
    }
    if (!box_ || event.type == InputEvent::Type::mouse_move) {
        return answer;
    }
    const TutorialLayout at = layout();
    const bool inside = at.box.contains(event.pos);
    answer.taken = inside || box_->modal;
    if (event.type != InputEvent::Type::mouse_down || !answer.taken) {
        return answer;
    }
    holds_ = true;
    pressed_.reset();
    if (event.button != MouseButton::left) {
        return answer;
    }
    for (std::size_t i = 0; i < at.buttons.size(); ++i) {
        if (at.buttons[i].contains(event.pos)) {
            pressed_ = i;
            return answer;
        }
    }
    if (inside && !box_->modal) {
        ++turn_;  // a click on the body: the box moves away from what it hides
    }
    return answer;
}

void TutorialLayer::draw(Surface& surface) const {
    if (!box_ || !art_ || art_->frame.empty()) {
        return;
    }
    const TutorialLayout at = layout();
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
    painter.image(cut_frame(art_->frame, {at.box.w, at.box.h}), at.panel.at);
    const TextLook title{.font = 4,
                         .shade = {30, 30, 33},
                         .body = {49, 49, 51},
                         .outline = 1,
                         .outline_colour = {9, 9, 11},
                         .bold = true};
    painter.text(title, {at.box.x + at.box.w / 2, at.box.y + 14}, upper_utf8(box_->title), TextPlace::centre);
    const TextLook body{.font = 2, .shade = {26, 27, 31}, .body = {52, 54, 58}};
    const render::Rect list = at.panel.list();
    render::Point line{list.x + kTextPad, list.y + 5};
    std::size_t lines = 0;
    for (const std::string& text : painter.wrap(body, box_->text, list.w - 2 * kTextPad)) {
        if (lines++ == kTutorialLines) {
            break;
        }
        painter.line(body, line, text);
        line.y += kTutorialLinePitch;
    }
    for (std::size_t i = 0; i < at.buttons.size(); ++i) {
        draw_socket(painter, *art_, at.buttons[i]);
        draw_button(painter, art_->button, at.buttons[i], box_->buttons[i], pressed_ == i, true);
    }
}

}  // namespace openmoo2::ui
