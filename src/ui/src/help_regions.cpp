// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/help_regions.hpp"

#include <string_view>
#include <utility>

#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/picture_remap.hpp"

namespace openmoo2::ui {
namespace {

// Places from the box's corner.
constexpr render::Point kTitleAt{20, 11};
constexpr render::Point kTextAt{20, 42};
constexpr std::int32_t kPictureRight = 354, kPictureDown = 11;  // right edge and top of the picture
constexpr std::int32_t kTextExtra = 8;                          // the box is this much higher than its lines
constexpr std::size_t kTitleFont = 4, kTextFont = 2;

// The notice box with the page's title, its text and its picture in the top right corner.
class HelpPageScreen final : public Screen {
public:
    HelpPageScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                   std::string title, std::string text, std::shared_ptr<const render::Sprite> picture,
                   std::optional<formats::PalettePart> palette)
        : art_(std::move(art)),
          fonts_(std::move(fonts)),
          title_(std::move(title)),
          text_(std::move(text)),
          picture_(std::move(picture)),
          palette_(std::move(palette)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "help-page"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override {
        return event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_down
                   ? Transition::pop()
                   : Transition::stay();
    }
    void draw(Surface& surface) override {
        render::ParagraphStyle body;
        body.font = kTextFont;
        body.colours.fill(notice_text_ramp(*art_, surface, kNoticeTextBase));
        body.outline_style = 0;
        const render::ParagraphLayout layout = render::layout_paragraph(*fonts_, body, text_, kNoticeTextWidth);
        const std::int32_t height = static_cast<std::int32_t>(layout.lines.size()) * layout.pitch + kTextExtra;
        const NoticeLayout geo = notice_layout(height);
        draw_notice_frame(surface, *art_, height, geo);
        render::TextStyle style;
        style.font = kTitleFont;
        style.colours = body.colours[0];
        render::draw_text(surface.pixels(), *fonts_, style, {geo.at.x + kTitleAt.x, geo.at.y + kTitleAt.y}, title_,
                          nullptr);
        render::draw_paragraph(surface.pixels(), *fonts_, layout, {geo.at.x + kTextAt.x, geo.at.y + kTextAt.y},
                               nullptr);
        if (picture_) {
            surface.draw(remapped_sprite(*picture_, make_picture_remap(palette_, surface.palette())),
                         {geo.at.x + kPictureRight - picture_->size.w, geo.at.y + kPictureDown});
        }
    }

private:
    std::shared_ptr<const NoticeBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
    std::string title_;
    std::string text_;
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
    auto art = load_notice_box_art(assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    auto fonts = assets.fonts();
    if (!fonts) {
        return Unexpected<std::string>{fonts.error()};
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
    return std::unique_ptr<Screen>{std::make_unique<HelpPageScreen>(std::move(*art), std::move(*fonts),
                                                                    std::move(page->title), std::move(page->text),
                                                                    std::move(picture), std::move(palette))};
}

}  // namespace openmoo2::ui
