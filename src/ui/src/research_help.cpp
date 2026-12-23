// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/research_help.hpp"

#include <format>
#include <utility>

#include "info_draw.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/research_screen.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::size_t kCostMessage = 61;  // BILLTEXT.LBX: the words before the cost
constexpr render::Point kTextAt{20, 42};  // from the box's corner
constexpr std::int32_t kCostGap = 3;      // rows between the text and the cost

}  // namespace

// The box, fonts and words of the technology help.
Expected<std::shared_ptr<ResearchHelpArt>, std::string> load_research_help(Assets& assets) {
    auto box = load_notice_box_art(assets);
    auto fonts = assets.fonts();
    auto cost = assets.language_message("BILLTEXT.LBX", kCostMessage);
    if (!box || !fonts || !cost) {
        return Unexpected<std::string>{!box ? box.error() : !fonts ? fonts.error() : cost.error()};
    }
    auto art = std::make_shared<ResearchHelpArt>();
    art->box = std::move(*box);
    art->fonts = std::move(*fonts);
    art->cost = std::move(*cost);
    art->unit = research_unit_text(assets.language());
    return art;
}

// Loads one technology's help once.
void add_research_help(Assets& assets, ResearchHelpArt& art, std::uint16_t app) {
    if (app == 0 || art.texts.contains(app)) {
        return;
    }
    if (auto record = assets.help_record(app)) {
        art.texts.emplace(app, std::move(*record));
    } else {
        OPENMOO2_LOG_WARN("ui", "no help for tech #{}: {}", app, record.error());
    }
}

// The help box: title, justified text and cost.
void draw_research_help(Surface& surface, const ResearchHelpArt& art, const Assets::HelpRecord& record,
                        std::int32_t cost, BoxPlace place) {
    const render::FontSet& fonts = *art.fonts;
    const std::string price = std::format("{}{} {}", art.cost, cost, art.unit);
    render::ParagraphStyle paragraph;
    paragraph.font = kNoticeFont;
    const render::ParagraphLayout layout =
        render::fitted_paragraph(fonts, paragraph, record.text + '\r' + price, kNoticeTextWidth);
    // Widened lines fill the whole width; a single line leaves the box as wide as its longest text.
    const std::int32_t wide = layout.lines.size() > 2 ? kNoticeTextWidth : layout.width;
    const std::int32_t below = static_cast<std::int32_t>(layout.lines.size() - 1) * layout.pitch + kCostGap;
    const NoticeLayout geo = titled_box_layout(below + layout.pitch - 1, place);
    const auto ramp = notice_text_ramp(*art.box, surface, kNoticeTextBaseMap);
    draw_notice_frame_at(surface, *art.box, geo);
    draw_box_title(surface, fonts, ramp, geo.at, record.title);
    render::TextStyle style;
    style.font = kNoticeFont;
    style.colours = ramp;
    const render::Point at{geo.at.x + kTextAt.x, geo.at.y + kTextAt.y};
    info::print_justified(surface, fonts, style, at, wide, record.text);
    const std::int32_t width = render::text_width(fonts, style, price) - fonts.faces[kNoticeFont].hspace;
    render::draw_text(surface.pixels(), fonts, style, {at.x + (wide - width + 1) / 2, at.y + below}, price, nullptr);
}

// Any key or click closes the help.
Transition ResearchHelpBox::handle(const InputEvent& event) {
    const bool used = event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_down;
    return used ? Transition::pop() : Transition::stay();
}

void ResearchHelpBox::draw(Surface& surface) {
    if (const auto record = art_->texts.find(app_); record != art_->texts.end()) {
        draw_research_help(surface, *art_, record->second, cost_, place_);
    }
}

}  // namespace openmoo2::ui
