// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/help_regions.hpp"

#include <string_view>
#include <utility>

#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/picture_remap.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::int32_t kPictureRight = 354, kPictureDown = 12;  // from the box's corner: right edge and top

// The help box prints UTF-8; the data holds Latin-1.
std::string utf8_of(std::string_view latin1) {
    std::string out;
    for (const char c : latin1) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x80U) {
            out.push_back(c);
        } else {
            out.push_back(static_cast<char>(0xC0U | (u >> 6U)));
            out.push_back(static_cast<char>(0x80U | (u & 0x3FU)));
        }
    }
    return out;
}

// The help box with the picture of the page in its top right corner.
class HelpPageScreen final : public Screen {
public:
    HelpPageScreen(std::shared_ptr<const HelpBoxArt> art, std::string title, std::string text,
                   std::shared_ptr<const render::Sprite> picture, std::optional<formats::PalettePart> palette)
        : art_(std::move(art)),
          box_(art_, std::move(title), std::move(text)),
          picture_(std::move(picture)),
          palette_(std::move(palette)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "help-box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override { return box_.handle(event); }
    void draw(Surface& surface) override {
        box_.draw(surface);
        if (!picture_ || !art_ || !art_->box || !art_->fonts) {
            return;
        }
        const NativePainter painter(surface, surface.palette(), art_->fonts.get());
        const auto lines = static_cast<std::int32_t>(painter.wrap(kHelpBoxText, box_.text(), kHelpBoxTextWidth).size());
        const NoticeLayout layout = notice_layout(lines * kHelpBoxPitch + kHelpBoxExtra);
        surface.draw(remapped_sprite(*picture_, make_picture_remap(palette_, surface.palette())),
                     {layout.at.x + kPictureRight - picture_->size.w, layout.at.y + kPictureDown});
    }

private:
    std::shared_ptr<const HelpBoxArt> art_;
    HelpBoxScreen box_;
    std::shared_ptr<const render::Sprite> picture_;
    std::optional<formats::PalettePart> palette_;
};

}  // namespace

std::optional<std::size_t> help_record_at(std::span<const HelpRegion> regions, render::Point at) noexcept {
    for (const HelpRegion& r : regions) {
        if (at.x >= r.x1 && at.x <= r.x2 && at.y >= r.y1 && at.y <= r.y2) {
            return r.record;
        }
    }
    return std::nullopt;
}

Expected<std::unique_ptr<Screen>, std::string> open_help_page(Assets& assets, std::size_t record) {
    auto page = assets.help_page(record);
    if (!page) {
        return Unexpected<std::string>{page.error()};
    }
    auto art = load_help_box_art(assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    std::shared_ptr<const render::Sprite> picture;
    std::optional<formats::PalettePart> palette;
    if (!page->archive.empty()) {
        auto sprite = assets.sprite(page->archive, page->entry, page->frame);
        auto source = assets.picture(page->archive, page->entry);
        if (!sprite || !source) {
            return Unexpected<std::string>{!sprite ? sprite.error() : source.error()};
        }
        picture = *sprite;
        palette = (*source)->palette;
    }
    return std::unique_ptr<Screen>{std::make_unique<HelpPageScreen>(
        std::move(*art), utf8_of(page->title), utf8_of(page->text), std::move(picture), std::move(palette))};
}

}  // namespace openmoo2::ui
