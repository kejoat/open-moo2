// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The box with a colony's ground troops and their strength.
#include "openmoo2/ui/garrison_box.hpp"

#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/colony_panel.hpp"
#include "openmoo2/ui/landing_screen.hpp"

namespace openmoo2::ui {
namespace {

// Places inside the box.
constexpr render::Point kBoxAt{2, 329};
constexpr std::int32_t kDarkTop = 330;
constexpr std::int32_t kDarkBottom = 473;
constexpr std::int32_t kItemX = 11;
constexpr std::int32_t kItemY = 339;
constexpr std::int32_t kItemMargin = 15;  // the lines are this much narrower than the picture
constexpr std::size_t kItemFont = 2;
constexpr std::int32_t kColumnTextTop = 447;

}  // namespace

// Loads fonts, frame and troop pictures.
Expected<std::shared_ptr<const GarrisonBoxArt>, std::string> load_garrison_box(Assets& assets,
                                                                               const GroundSideArt& side) {
    auto art = std::make_shared<GarrisonBoxArt>();
    auto fonts = assets.fonts();
    auto frame = load_ground_frame(assets);
    if (!fonts || !frame) {
        OPENMOO2_LOG_WARN("ui", "garrison box: fonts or frame not loaded");
        return Unexpected<std::string>{std::format("garrison box: {}", !fonts ? fonts.error() : frame.error())};
    }
    art->fonts = std::move(*fonts);
    art->frame = std::move(frame->sprite);
    art->palette = std::move(frame->palette);
    art->colour = side.colour;
    auto icons = load_troop_icons(assets, side);
    if (!icons) {
        OPENMOO2_LOG_WARN("ui", "garrison box: troop pictures not loaded: {}", icons.error());
        return Unexpected<std::string>{std::format("garrison box: {}", icons.error())};
    }
    for (std::size_t k = 0; k < kGarrisonColumns; ++k) {
        art->icons[k] = (*icons)[k];
    }
    return std::shared_ptr<const GarrisonBoxArt>{std::move(art)};
}

// The box with the lines of the strength values.
GarrisonBox::GarrisonBox(std::shared_ptr<const GarrisonBoxArt> art, GroundTexts texts, std::vector<GroundLine> lines,
                         const sim::ground::Block& block)
    : art_(std::move(art)), texts_(std::move(texts)), lines_(std::move(lines)), block_(block) {}

// Any click or key closes.
Transition GarrisonBox::handle(const InputEvent& event) {
    const bool used = event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_down;
    return used ? Transition::pop() : Transition::stay();
}

// Lines of values above a column per troop class.
void GarrisonBox::draw(Surface& surface) {
    if (!art_ || !art_->fonts || !art_->frame) {
        return;
    }
    const render::FontSet& fonts = *art_->fonts;
    const std::int32_t width = art_->frame->size.w;
    surface.clear_clip();
    if (art_->palette) {
        surface.apply(*art_->palette);
    }
    darken_area(surface, {kBoxAt.x + 1, kDarkTop, width - 2, kDarkBottom - kDarkTop + 1});
    surface.draw(*art_->frame, kBoxAt);
    render::TextStyle item = landing_text_style();
    item.font = kItemFont;
    std::int32_t y = kItemY;
    for (const GroundLine& line : lines_) {
        render::draw_text(surface.pixels(), fonts, item, {kItemX, y}, line.name, nullptr);
        const std::string value = std::format("{:+d}", line.value);
        render::draw_text(surface.pixels(), fonts, item,
                          {kItemX + width - kItemMargin - render::text_width(fonts, item, value), y}, value, nullptr);
        y += kGroundItemPitch;
    }
    // Every class has its column here, also without troops.
    for (std::size_t k = 0; k < kGarrisonColumns; ++k) {
        const std::int32_t centre =
            kBoxAt.x + width / static_cast<std::int32_t>(kGarrisonColumns + 1) * static_cast<std::int32_t>(k + 1);
        draw_troop_column(surface, fonts, art_->colour, texts_, {block_, 1, k}, art_->icons[k],
                          {centre, kColumnTextTop});
    }
}

}  // namespace openmoo2::ui
