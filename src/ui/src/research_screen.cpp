// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/research_screen.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/ui/more_overlays.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kTechSel = "TECHSEL.LBX";
constexpr std::size_t kBackgroundEntry = 14;
constexpr std::size_t kFirstHeaderEntry = 15;
constexpr std::size_t kCancelEntry = 27;
constexpr std::size_t kAdvisorBackgroundEntry = 0;
constexpr std::size_t kAdvisorFirstHeaderEntry = 1;
constexpr std::size_t kPlaceholderMessage = 62;      // BILLTEXT.LBX: the "nothing to pick" line
constexpr std::size_t kRepeatableTitleString = 644;  // E strings: the title of a repeatable field
constexpr std::size_t kFirstAppName = 83;            // tech name table: app a is string 83 + a
constexpr std::int32_t kSlotBoxDx = -2;
constexpr std::int32_t kSlotBoxDy = 18;
constexpr std::int32_t kSlotBoxW = 218;
constexpr std::int32_t kSlotBoxH = 82;
constexpr std::int32_t kBracketTopDy = 37;
constexpr std::int32_t kBracketRowDy = 45;

constexpr std::array<std::string_view, 21> kRoman{"",    "I",    "II",  "III",  "IV",    "V",   "VI",
                                                  "VII", "VIII", "IX",  "X",    "XI",    "XII", "XIII",
                                                  "XIV", "XV",   "XVI", "XVII", "XVIII", "XIX", "XX"};

render::TextStyle text_style(std::size_t font, const ResearchColours& colours) {
    render::TextStyle style;
    style.font = font;
    style.colours = colours;
    return style;
}

}  // namespace

std::string_view research_unit_text(unsigned language) noexcept {
    switch (language) {
        case 1:
            return "FP";
        case 4:
            return "PP";
        default:
            return "RP";
    }
}

std::string_view research_roman_numeral(std::uint32_t counter) noexcept {
    return counter < kRoman.size() ? kRoman[counter] : std::string_view{};
}

render::Rect research_slot_box(render::Point origin) noexcept {
    return {origin.x + kSlotBoxDx, origin.y + kSlotBoxDy, kSlotBoxW, kSlotBoxH};
}

render::Rect research_line_box(render::Point origin, std::size_t line) noexcept {
    const render::Rect box = research_slot_box(origin);
    return {box.x, origin.y + kResearchLineDy + kResearchLinePitch * static_cast<std::int32_t>(line), box.w,
            kResearchLinePitch};
}

formats::Vga6 research_pulse(std::uint32_t frame) noexcept {
    // Triangle wave over 16 steps of 6 ticks between the darkest and the brightest value seen in the captures.
    constexpr std::int32_t kSteps = 8;
    const std::int32_t phase = static_cast<std::int32_t>((frame / 6) % (2 * kSteps));
    const std::int32_t t = phase <= kSteps ? phase : 2 * kSteps - phase;
    const auto mix = [t](std::int32_t lo, std::int32_t hi) {
        return static_cast<std::uint8_t>(lo + (hi - lo) * t / kSteps);
    };
    return {mix(9, 39), mix(32, 62), mix(0, 7)};
}

namespace {

Expected<std::shared_ptr<ResearchBoxArt>, std::string> load_art(Assets& assets, const sim::ResearchBoxView& view,
                                                                bool advisor) {
    auto art = std::make_shared<ResearchBoxArt>();
    const std::size_t background = advisor ? kAdvisorBackgroundEntry : kBackgroundEntry;
    const std::size_t first_header = advisor ? kAdvisorFirstHeaderEntry : kFirstHeaderEntry;
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            error = std::format("research screen: {}", what);
        }
    };
    const auto load = [&](std::size_t entry) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(kTechSel, entry);
        if (!s) {
            fail(s.error());
            return nullptr;
        }
        return *s;
    };
    if (auto pic = assets.picture(kTechSel, background)) {
        art->palette = (*pic)->palette;
    } else {
        fail(pic.error());
    }
    art->background = load(background);
    for (std::size_t p = 0; p < sim::kResearchColumns; ++p) {
        art->headers[p] = load(first_header + p);
    }
    art->cancel = advisor ? nullptr : load(kCancelEntry);
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        fail(fonts.error());
    }
    auto names = assets.tech_names();
    if (!names) {
        fail(names.error());
    }
    const std::string_view unit = research_unit_text(assets.language());
    for (std::size_t p = 0; p < sim::kResearchColumns && names; ++p) {
        const sim::ResearchSlot& in = view.slots[p];
        ResearchSlotArt& out = art->slots[p];
        if (!in.present) {
            continue;
        }
        out.present = true;
        out.target = in.target;
        out.all_lines = in.all_lines;
        out.cost = std::format("{} {}", in.remaining, unit);
        const auto name_of = [&](std::size_t index) -> std::string {
            if (index >= (*names)->size()) {
                fail(std::format("TECHNAME.LBX has {} names, name {} is missing", (*names)->size(), index));
                return {};
            }
            return (*names)->at(index);
        };
        if (in.repeatable) {
            auto strings = assets.e_strings();
            if (!strings) {
                fail(strings.error());
            } else if (auto title = (*strings)->at(kRepeatableTitleString)) {
                out.title = std::string{*title};
            } else {
                fail(title.error().message);
            }
        } else {
            out.title = name_of(in.field);
        }
        for (const sim::ResearchLine& line : in.lines) {
            ResearchLineArt l;
            l.bright = line.bright;
            if (line.placeholder) {
                auto message = assets.language_message("BILLTEXT.LBX", kPlaceholderMessage);
                if (message) {
                    l.text = *message;
                } else {
                    fail(message.error());
                }
            } else {
                l.text = name_of(kFirstAppName + line.app);
                if (in.repeatable) {
                    const std::string_view numeral = research_roman_numeral(in.repeat_number);
                    l.text += ' ';
                    l.text += numeral;
                }
            }
            out.lines.push_back(std::move(l));
        }
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return art;
}

ResearchColours shifted(ResearchColours colours, bool advisor) {
    for (std::uint8_t& c : colours) {
        c = static_cast<std::uint8_t>(c + (advisor ? kResearchAdvisorColours : 0));
    }
    return colours;
}

}  // namespace

Expected<std::shared_ptr<const ResearchBoxArt>, std::string> load_research_box_art(Assets& assets,
                                                                                   const sim::ResearchBoxView& view) {
    auto art = load_art(assets, view, false);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    return std::shared_ptr<const ResearchBoxArt>{std::move(*art)};
}

Expected<std::shared_ptr<const ResearchBoxArt>, std::string> load_research_advisor_art(Assets& assets,
                                                                                       const sim::ResearchBoxView& view,
                                                                                       int race) {
    constexpr int kLateStartRace = 7;  // this race's scientist stands ready only in a later frame
    constexpr std::size_t kLateStartFrame = 17;
    auto art = load_art(assets, view, true);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    const std::string archive = std::format("SR_R{:X}_SC.LBX", race & 0xFF);
    auto scientist = std::make_shared<render::Framebuffer8>(kScreenSize);
    for (std::size_t f = 0; f <= (race == kLateStartRace ? kLateStartFrame : 0); ++f) {
        auto frame = assets.sprite(archive, 0, f);
        if (!frame) {
            return Unexpected<std::string>{"research screen: " + frame.error()};
        }
        render::draw_sprite(*scientist, **frame, {0, 0}, nullptr);
    }
    auto colours = assets.picture("SCIENCE.LBX", 0);
    if (!colours) {
        return Unexpected<std::string>{"research screen: " + colours.error()};
    }
    for (const auto& picture : {*assets.picture(archive, 0), *colours}) {
        if (picture->palette) {
            (*art)->advisor_palettes.push_back(*picture->palette);
        }
    }
    (*art)->advisor = std::move(scientist);
    return std::shared_ptr<const ResearchBoxArt>{std::move(*art)};
}

void draw_research_box(Surface& surface, const ResearchBoxArt& art, const ResearchBoxState& state) {
    surface.clear_clip();
    const bool advisor = art.advisor != nullptr;
    const std::int32_t dx = art.dx();
    if (advisor) {
        surface.pixels() = *art.advisor;
        for (const formats::PalettePart& part : art.advisor_palettes) {
            surface.apply(part);
        }
    }
    const auto origin = [dx](std::size_t p) {
        return render::Point{kResearchSlotOrigin[p].x + dx, kResearchSlotOrigin[p].y};
    };
    const ResearchColours normal = shifted(kResearchNormal, advisor), hover = shifted(kResearchHover, advisor),
                          target = shifted(advisor ? kResearchAdvisorTarget : kResearchTarget, advisor);
    if (art.palette) {
        surface.apply(*art.palette);
    }
    if (art.background) {
        if (advisor) {
            // The panel's picture has a few empty pixels in this column: the original shows black there, not the room.
            surface.pixels().fill_rect({632, 3, 1, 470}, 0);
        }
        surface.draw(*art.background, {kResearchBoxAt.x + dx, kResearchBoxAt.y});
    }
    for (std::size_t p = 0; p < sim::kResearchColumns; ++p) {
        if (art.headers[p]) {
            const render::Point o = origin(p);
            surface.draw(*art.headers[p], {o.x + kResearchHeaderDx, o.y});
        }
    }
    if (art.cancel) {
        surface.draw(*art.cancel, kResearchCancelAt);
    }
    if (!art.fonts) {
        return;
    }
    render::Framebuffer8& fb = surface.pixels();
    const render::FontSet& fonts = *art.fonts;
    const auto draw_text = [&](std::size_t font, const ResearchColours& colours, render::Point at,
                               std::string_view text) {
        render::draw_text(fb, fonts, text_style(font, colours), at, text, nullptr);
    };
    const auto draw_cost = [&](render::Point o, const ResearchColours& colours, std::string_view text) {
        const std::int32_t w = render::text_width(fonts, text_style(kResearchTextFont, colours), text);
        draw_text(kResearchTextFont, colours, {o.x + kResearchCostRight - (w - 1), o.y + kResearchCostDy}, text);
    };
    for (std::size_t p = 0; p < sim::kResearchColumns; ++p) {
        const ResearchSlotArt& slot = art.slots[p];
        if (!slot.present) {
            continue;
        }
        const render::Point o = origin(p);
        const ResearchColours& head = slot.target ? target : normal;
        draw_text(kResearchTitleFont, head, {o.x, o.y + kResearchTitleDy}, slot.title);
        draw_cost(o, head, slot.cost);
        for (std::size_t i = 0; i < slot.lines.size(); ++i) {
            const ResearchLineArt& line = slot.lines[i];
            draw_text(
                kResearchTextFont, line.bright ? target : normal,
                {o.x + kResearchLineDx, o.y + kResearchLineDy + kResearchLinePitch * static_cast<std::int32_t>(i)},
                line.text);
        }
    }
    if (!state.slot || *state.slot >= sim::kResearchColumns || !art.slots[*state.slot].present) {
        return;
    }
    // The hovered slot: title and cost and the current line in the hover colours, the outline and the bracket(s) in the
    // pulsing highlight colour (palette index 0xEF).
    const std::size_t p = *state.slot;
    const ResearchSlotArt& slot = art.slots[p];
    const render::Point o = origin(p);
    draw_text(kResearchTitleFont, hover, {o.x, o.y + kResearchTitleDy}, slot.title);
    draw_cost(o, hover, slot.cost);
    const std::size_t current = std::min(state.line[p], slot.lines.empty() ? 0 : slot.lines.size() - 1);
    if (!slot.lines.empty()) {
        draw_text(
            kResearchTextFont, hover,
            {o.x + kResearchLineDx, o.y + kResearchLineDy + kResearchLinePitch * static_cast<std::int32_t>(current)},
            slot.lines[current].text);
    }
    auto palette = surface.palette();
    const auto c = static_cast<std::uint8_t>(kResearchHighlightColour + (advisor ? kResearchAdvisorColours : 0));
    palette[c] = research_pulse(state.frame);
    surface.set_palette(palette);
    const render::Rect box = research_slot_box(o);
    fb.fill_rect({box.x, box.y, box.w, 1}, c);
    fb.fill_rect({box.x, box.y + box.h - 1, box.w, 1}, c);
    fb.fill_rect({box.x, box.y, 1, box.h}, c);
    fb.fill_rect({box.x + box.w - 1, box.y, 1, box.h}, c);
    const std::size_t first = slot.all_lines ? 0 : current;
    const std::size_t last = slot.all_lines ? slot.lines.size() : current + 1;
    for (std::size_t i = first; i < last && i < slot.lines.size(); ++i) {
        const std::int32_t row = o.y + kBracketRowDy + kResearchLinePitch * static_cast<std::int32_t>(i);
        fb.fill_rect({o.x + 1, o.y + kBracketTopDy, 1, row - (o.y + kBracketTopDy) + 1}, c);
        fb.fill_rect({o.x + 1, row, 8, 1}, c);
        for (std::int32_t k = 1; k <= 3; ++k) {
            fb.put({o.x + 8 - k, row - k}, c);
            fb.put({o.x + 8 - k, row + k}, c);
        }
    }
}

ResearchBoxScreen::ResearchBoxScreen(std::shared_ptr<const ResearchBoxArt> art, sim::ResearchBoxView view)
    : art_(std::move(art)), view_(std::move(view)) {}

Transition ResearchBoxScreen::handle(const InputEvent& event) {
    const bool advisor = opaque();
    const std::int32_t dx = art_ ? art_->dx() : 0;
    if (event.type == InputEvent::Type::key_down && event.key == Key::escape && !advisor) {
        return Transition::pop();
    }
    if (event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_down) {
        state_.slot.reset();
        for (std::size_t p = 0; p < sim::kResearchColumns; ++p) {
            const render::Point origin{kResearchSlotOrigin[p].x + dx, kResearchSlotOrigin[p].y};
            if (!view_.slots[p].present || !research_slot_box(origin).contains(event.pos)) {
                continue;
            }
            state_.slot = p;
            const std::size_t lines = view_.slots[p].lines.size();
            for (std::size_t i = 0; i < lines; ++i) {
                if (research_line_box(origin, i).contains(event.pos)) {
                    state_.line[p] = i;
                    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left && pick_) {
                        const sim::ResearchLine& line = view_.slots[p].lines[i];
                        return pick_(view_.slots[p].field, line.app);
                    }
                }
            }
            break;
        }
        if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left && !advisor &&
            kResearchCancelRect.contains(event.pos)) {
            return Transition::pop();
        }
    }
    return Transition::stay();
}

Transition ResearchBoxScreen::tick() {
    ++state_.frame;
    return Transition::stay();
}

void ResearchBoxScreen::draw(Surface& surface) {
    if (art_) {
        draw_research_box(surface, *art_, state_);
        if (overlays_ != nullptr && overlays_->research_turns && art_->fonts) {
            draw_research_turns(surface, *art_->fonts, turns_, language_, art_->dx());
        }
    }
}

}  // namespace openmoo2::ui
