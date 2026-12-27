// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/monster_demand_screen.hpp"

#include <algorithm>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/empire_look.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kPopups = "MAINPUPS.LBX";
constexpr std::array<std::size_t, 2> kButtonEntries{0x46, 0x47};
constexpr std::size_t kFrameEntry = 0x48;
constexpr render::Rect kTextBox{188, 271, 262, 35};
// The block of lines is centred in a box 2 pixels wider (3 for an outlined text) and 1 pixel less high (measured).
constexpr std::int32_t kCentreWidth = kTextBox.w + 2, kCentreHeight = kTextBox.h - 1;
constexpr render::Point kStarNameAt{376, 254};  // its middle, its top

}  // namespace

// Loads the frame, map, buttons and fonts of the monster's demand.
Expected<std::shared_ptr<const MonsterDemandArt>, std::string> load_monster_demand_art(Assets& assets,
                                                                                       bool new_colours) {
    auto art = std::make_shared<MonsterDemandArt>();
    art->running = assets.running_frames();
    auto frame = assets.sprite(kPopups, kFrameEntry);
    std::optional<formats::Vga6Palette> palette;
    if (new_colours) {
        auto colours = map_empire_palette(assets);
        if (!colours) {
            return Unexpected<std::string>{colours.error()};
        }
        palette = *colours;
    }
    auto stars = load_list_map_art(assets, ListMapLook::galaxy_map, palette ? &*palette : nullptr);
    auto notice = load_notice_box_art(assets);
    auto fonts = assets.fonts();
    if (!frame || !stars || !notice || !fonts) {
        return Unexpected<std::string>{!frame    ? frame.error()
                                       : !stars  ? stars.error()
                                       : !notice ? notice.error()
                                                 : fonts.error()};
    }
    art->frame = *frame;
    art->stars = std::move(*stars);
    art->notice = *notice;
    art->fonts = *fonts;
    for (std::size_t b = 0; b < kButtonEntries.size(); ++b) {
        for (std::size_t f = 0; f < 2; ++f) {
            auto sprite = assets.sprite(kPopups, kButtonEntries.at(b), f);
            if (!sprite) {
                return Unexpected<std::string>{sprite.error()};
            }
            art->buttons.at(b).at(f) = *sprite;
        }
    }
    return std::shared_ptr<const MonsterDemandArt>{std::move(art)};
}

MonsterDemandScreen::MonsterDemandScreen(std::shared_ptr<const MonsterDemandArt> art, Model model)
    : art_(std::move(art)), model_(std::move(model)) {
    redraw();
}

namespace {

// The button at a place: 0 refuses, 1 pays.
std::optional<std::size_t> button_at(render::Point at) {
    for (std::size_t b = 0; b < kMonsterDemandButtons.size(); ++b) {
        if (kMonsterDemandButtons.at(b).contains(at)) {
            return b;
        }
    }
    return std::nullopt;
}

}  // namespace

// Takes the next picture of every map star.
void MonsterDemandScreen::redraw() {
    star_frames_.clear();
    if (!art_) {
        return;
    }
    for (const sim::ListMapStar& star : model_.map.stars) {
        std::uint8_t& next = art_->running->map_stars.at(std::min<std::size_t>(star.picture, kListMapPictures - 1));
        star_frames_.push_back(next);
        next = static_cast<std::uint8_t>(std::min<std::size_t>(next + 1U, kMapStarFrames - 1));
    }
}

ClickSound MonsterDemandScreen::click_sound(render::Point at) const {
    return button_at(at) ? ClickSound::button : ClickSound::none;
}

std::vector<HeldButton> MonsterDemandScreen::held_buttons() const {
    std::vector<HeldButton> out;
    for (std::size_t b = 0; art_ && b < kMonsterDemandButtons.size(); ++b) {
        const render::Rect& field = kMonsterDemandButtons.at(b);
        out.push_back({.field = field, .picture = art_->buttons.at(b).at(1).get(), .at = {field.x, field.y}});
    }
    out.push_back(held_everywhere());
    return out;
}

MarkFields MonsterDemandScreen::mark_fields() const {
    MarkFields out;
    if (state_ == State::choose_star) {
        constexpr std::int32_t kPlace = 9;
        for (std::size_t i = 0; i < model_.map.stars.size(); ++i) {
            const render::Rect field = list_map_star_field(model_.map, i, kMonsterDemandMapBox, 6);
            const render::Point middle{field.x + field.w / 2, field.y + field.h / 2};
            if (star_at(middle) == i) {  // else another star lies over it
                out.add({middle.x - kPlace / 2, middle.y - kPlace / 2, kPlace, kPlace}, static_cast<std::int64_t>(i));
            }
        }
        const auto other = std::ranges::find_if(
            out.names, [this](std::int64_t name) { return static_cast<std::size_t>(name) != model_.star; });
        out.first = other == out.names.end() ? 0 : static_cast<std::size_t>(other - out.names.begin());
    }
    out.add_button(kMonsterDemandButtons[0]);
    if (state_ == State::demand) {
        out.add_button(kMonsterDemandButtons[1]);
    }
    return out;
}

std::optional<std::size_t> MonsterDemandScreen::star_at(render::Point at) const {
    for (std::size_t i = 0; i < model_.map.stars.size(); ++i) {
        if (list_map_star_field(model_.map, i, kMonsterDemandMapBox, 6).contains(at)) {
            return i;
        }
    }
    return std::nullopt;
}

// Gives the answer (-1 refused, else the star) and closes.
Transition MonsterDemandScreen::close(int star) {
    OPENMOO2_LOG_DEBUG("ui", "monster demand: answered with star {}", star);
    if (model_.answer) {
        model_.answer(star);
    }
    return Transition::pop();
}

// Y or the second button pays (then a star is picked), Escape or the first refuses.
Transition MonsterDemandScreen::handle(const InputEvent& event) {
    const auto pay = [this] {
        // The button keeps working: without the money the monster says so, with it the choice of a star stays open.
        const State next = model_.can_pay ? State::choose_star : State::no_money;
        if (next != state_) {
            OPENMOO2_LOG_DEBUG("ui", "monster demand: {}",
                               next == State::no_money ? "not enough money" : "pay, choose a star");
            state_ = next;
            forget_mark();
            redraw();
        }
        return Transition::stay();
    };
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::escape) {
            return close(-1);
        }
        return event.key == Key::character && (event.character == 'y' || event.character == 'Y') ? pay()
                                                                                                 : Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_move) {
        const auto star = state_ == State::choose_star ? star_at(event.pos) : std::nullopt;
        if (star != hovered_) {
            hovered_ = star;
            redraw();
        }
    }
    if (event.type != InputEvent::Type::mouse_down || event.button != MouseButton::left) {
        return Transition::stay();
    }
    if (const auto button = button_at(event.pos)) {
        return *button == 0 ? close(-1) : pay();
    }
    if (state_ == State::choose_star) {
        const auto star = star_at(event.pos);
        if (star && *star == model_.star) {
            return Transition::push(
                std::make_unique<NoticeBoxScreen>(art_->notice, art_->fonts, model_.same_star, kNoticeTextBaseMap));
        }
        if (star) {
            return close(static_cast<int>(*star));
        }
    }
    return Transition::stay();
}

void MonsterDemandScreen::draw(Surface& surface) {
    if (!art_ || !art_->fonts || !art_->frame) {
        return;
    }
    surface.clear_clip();
    surface.draw(*art_->frame, {0, 0});
    draw_list_map(surface, art_->stars, model_.map, -1, 0, 0, kMonsterDemandMapBox, star_frames_);
    const render::FontSet& fonts = *art_->fonts;
    render::TextStyle style = model_.text_style ? model_.text_style() : render::TextStyle{};
    render::ParagraphStyle paragraph;
    paragraph.font = style.font;
    paragraph.colours[0] = style.colours;
    paragraph.outline_style = style.outline_style;
    paragraph.outline_colour = style.outline_colour;
    paragraph.hspace = style.hspace;
    const render::ParagraphLayout layout = render::squeeze_paragraph(
        fonts, paragraph, model_.texts.at(static_cast<std::size_t>(state_)), kTextBox.w, kTextBox.h);
    render::TextStyle line_style = style;
    line_style.outline_slot0.reset();
    line_style.font = layout.style.font;
    line_style.hspace = layout.style.hspace;
    line_style.outline_style = layout.style.outline_style;
    const std::int32_t top = kTextBox.y + (kCentreHeight - layout.height()) / 2;
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        for (const render::ParagraphRun& run : layout.lines[i].runs) {
            const std::int32_t width = render::text_width(fonts, line_style, run.text);
            render::draw_text(surface.pixels(), fonts, line_style,
                              {kTextBox.x + (kCentreWidth + (line_style.outline_style != 0 ? 1 : 0) - width) / 2,
                               top + static_cast<std::int32_t>(i) * layout.pitch},
                              run.text, nullptr);
        }
    }
    for (std::size_t b = 0; b < art_->buttons.size(); ++b) {
        if (const auto& sprite = art_->buttons.at(b).at(0)) {
            surface.draw(*sprite, {kMonsterDemandButtons.at(b).x, kMonsterDemandButtons.at(b).y});
        }
    }
    if (hovered_ && model_.map.stars[*hovered_].picture != sim::kMapStarBlackHole) {
        const std::string& name = model_.map.stars[*hovered_].name;
        render::draw_text(surface.pixels(), fonts, style,
                          {kStarNameAt.x - render::text_width(fonts, style, name) / 2, kStarNameAt.y}, name, nullptr);
    }
}

}  // namespace openmoo2::ui
