// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The report of a fleet's arrival: the star's box, with a find's box over it first.
#include "openmoo2/ui/arrival_report_screen.hpp"

#include <array>
#include <cstdint>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"

namespace openmoo2::ui {
namespace {

// Archive entries and places of the find box.
constexpr std::string_view kArchive = "MAINPUPS.LBX";
constexpr std::size_t kFrameEntry = 0, kFirstPicture = 4, kFirstName = 697;
constexpr render::Point kBoxAt{6, 76};  // relative to the popup
constexpr std::int32_t kPictureAt = 4;
constexpr std::int32_t kTitleCentre = 222, kTitleY = 10;
constexpr std::int32_t kTextX = 120, kTextY = 23, kTextWidth = 205;
constexpr std::size_t kFont = 1;
constexpr std::array<std::uint8_t, formats::kFontColourSlots> kColours{0x6E, 0x71, 0x73, 0, 0, 0, 0, 0};

}  // namespace

// Loads the picture and texts of a find.
Expected<std::shared_ptr<const FindBoxArt>, std::string> load_find_box_art(Assets& assets, int special) {
    const auto number = static_cast<std::size_t>(special < 0 ? 0 : special);
    auto frame = assets.sprite(kArchive, kFrameEntry);
    auto picture = assets.sprite(kArchive, kFirstPicture + number);
    auto fonts = assets.fonts();
    auto text = assets.main_text(number);
    auto names = assets.e_strings();
    if (!frame || !picture || !fonts || !text || !names) {
        OPENMOO2_LOG_WARN("ui", "arrival report: find {} not loaded", special);
        return Unexpected<std::string>{"find of an arrival: " + (!frame     ? frame.error()
                                                                 : !picture ? picture.error()
                                                                 : !fonts   ? fonts.error()
                                                                 : !text    ? text.error()
                                                                            : names.error())};
    }
    auto title = (*names)->at(kFirstName + number);
    if (!title) {
        OPENMOO2_LOG_WARN("ui", "arrival report: title of find {} not loaded", special);
        return Unexpected<std::string>{"find of an arrival: " + title.error().message};
    }
    return std::make_shared<const FindBoxArt>(
        FindBoxArt{.frame = *frame, .picture = *picture, .fonts = *fonts, .title = std::string{*title}, .text = *text});
}

// The box of a find: picture, title and text.
void draw_find_box(Surface& surface, const FindBoxArt& art, render::Point popup_origin) {
    const render::Point at{popup_origin.x + kBoxAt.x, popup_origin.y + kBoxAt.y};
    surface.clear_clip();
    if (art.frame) {
        // The box is black inside its border.
        surface.pixels().fill_rect({at.x + 1, at.y + 1, art.frame->size.w - 2, art.frame->size.h - 3}, 0);
        surface.draw(*art.frame, at);
    }
    if (art.picture) {
        surface.draw(*art.picture, {at.x + kPictureAt, at.y + kPictureAt});
    }
    if (!art.fonts) {
        return;
    }
    const render::TextStyle style{.font = kFont, .colours = kColours};
    const auto centred = [&](std::int32_t centre, std::int32_t y, const std::string& text) {
        render::draw_text(surface.pixels(), *art.fonts, style,
                          {centre - render::text_width(*art.fonts, style, text) / 2, y}, text, nullptr);
    };
    centred(at.x + kTitleCentre, at.y + kTitleY, art.title);
    render::ParagraphStyle paragraph;
    paragraph.font = kFont;
    paragraph.colours.fill(kColours);
    paragraph.outline_style = 0;
    const auto layout = render::layout_paragraph(*art.fonts, paragraph, art.text, kTextWidth);
    std::int32_t y = at.y + kTextY;
    for (const render::ParagraphLine& line : layout.lines) {
        for (const render::ParagraphRun& run : line.runs) {
            centred(at.x + kTextX + kTextWidth / 2, y, run.text);
        }
        y += layout.pitch;
    }
}

// See the header.
ArrivalReportScreen::ArrivalReportScreen(std::shared_ptr<const StarSystemPopupArt> popup,
                                         std::shared_ptr<const FindBoxArt> find,
                                         StarSystemPopup::OpenColony open_colony)
    : popup_(std::move(popup), kArrivalReportOrigin, std::move(open_colony)), find_(std::move(find)) {}

// The first notice, then the find box, then the star's box take the input.
Transition ArrivalReportScreen::handle(const InputEvent& event) {
    if (first_) {
        if (first_->handle(event).kind == Transition::Kind::pop) {
            first_.reset();
            OPENMOO2_LOG_DEBUG("ui", "arrival report: first notice closed");
        }
        return Transition::stay();
    }
    if (!find_) {
        return popup_.handle(event);
    }
    if (event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_down) {
        find_.reset();
        OPENMOO2_LOG_DEBUG("ui", "arrival report: find box closed");
    } else if (event.type == InputEvent::Type::mouse_move) {
        (void)popup_.handle(event);
    }
    return Transition::stay();
}

// Animates the notice or the star's box.
Transition ArrivalReportScreen::tick() {
    if (first_ && first_->tick().kind == Transition::Kind::pop) {
        first_.reset();
    }
    return first_ ? Transition::stay() : popup_.tick();
}

// Draws the star's box with what lies over it.
void ArrivalReportScreen::draw(Surface& surface) {
    popup_.draw(surface);
    if (first_) {
        first_->draw(surface);
    }
    if (find_) {
        draw_find_box(surface, *find_, kArrivalReportOrigin);
    }
}

}  // namespace openmoo2::ui
