// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/message_box.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/colour_finder.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kWarningArchive = "WARNING.LBX";
constexpr std::int32_t kTextLeft = 210;  // the paragraph's box: x 208, 226 wide
constexpr std::int32_t kTextWidth = 226;
constexpr std::int32_t kTextCentreY = 239;
constexpr std::size_t kTextFont = 4;

}  // namespace

Expected<std::shared_ptr<const WarningBoxArt>, std::string> load_warning_box_art(
    Assets& assets, const formats::Vga6Palette& screen_palette, std::uint8_t base_colour) {
    auto picture = assets.picture(kWarningArchive, 0);
    if (!picture) {
        return Unexpected<std::string>{picture.error()};
    }
    if (!(*picture)->palette) {
        return Unexpected<std::string>{std::format("{} entry 0 has no palette part to remap", kWarningArchive)};
    }
    // The picture's colours (its palette part) are looked up in the screen palette; the other values stay as they are.
    std::array<std::uint8_t, 256> remap{};
    for (std::size_t i = 0; i < remap.size(); ++i) {
        remap[i] = static_cast<std::uint8_t>(i);
    }
    const ColourFinder finder(screen_palette);
    const formats::PalettePart& part = *(*picture)->palette;
    for (std::size_t i = 0; i < part.colours.size() && part.start + i < remap.size(); ++i) {
        remap[part.start + i] = finder.closest(part.colours[i]);
    }
    auto art = std::make_shared<WarningBoxArt>();
    for (std::size_t frame = 0; frame < kWarningBoxFrames; ++frame) {
        auto sprite = assets.sprite(kWarningArchive, 0, frame);
        if (!sprite) {
            return Unexpected<std::string>{sprite.error()};
        }
        render::Sprite copy = **sprite;
        for (std::uint8_t& value : copy.bytes) {
            value = remap[value];
        }
        art->frames.push_back(std::make_shared<const render::Sprite>(std::move(copy)));
    }
    // Slots of the text style: the ramp's first colour, then its third for the body, the second for slot 2.
    const std::uint8_t light = remap[static_cast<std::uint8_t>(base_colour + 2)];
    art->text_colours = {remap[base_colour],
                         light,
                         remap[static_cast<std::uint8_t>(base_colour + 1)],
                         light,
                         light,
                         light,
                         light,
                         light};
    return std::shared_ptr<const WarningBoxArt>{std::move(art)};
}

void draw_warning_box(Surface& surface, const WarningBoxArt& art, const render::FontSet& fonts, std::string_view text,
                      std::size_t frame) {
    surface.clear_clip();
    if (frame < art.frames.size()) {
        surface.draw(*art.frames[frame], kWarningBoxAt);
    }
    render::ParagraphStyle style;
    style.font = kTextFont;
    style.colours[0] = art.text_colours;
    style.outline_style = 0;
    const render::ParagraphLayout layout = render::layout_paragraph(fonts, style, text, kTextWidth);
    const std::int32_t top = kTextCentreY - layout.height() / 2;
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        for (const render::ParagraphRun& run : layout.lines[i].runs) {
            render::TextStyle ts;
            ts.font = kTextFont;
            ts.colours = art.text_colours;
            ts.outline_style = 0;
            const std::int32_t w = render::text_width(fonts, ts, run.text);
            render::draw_text(surface.pixels(), fonts, ts,
                              {kTextLeft + (kTextWidth - w - 1) / 2, top + static_cast<std::int32_t>(i) * layout.pitch},
                              run.text, nullptr);
        }
    }
}

}  // namespace openmoo2::ui
