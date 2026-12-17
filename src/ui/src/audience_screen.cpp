// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/audience_screen.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/formats/text.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/render/sprite.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kDiplomat = "DIPLOMAT.LBX";
constexpr std::size_t kLastRace = 12;          // the archive holds scenes for the races 0..12
constexpr std::size_t kEntryRoom = 13;         // + 2 race: 640 x 480, 38 frames
constexpr std::size_t kEntryHologram = 14;     // + 2 race: the hologram frames, drawn over the room
constexpr std::size_t kMsgHeader = 68;         // JIMTEXT2: "<race> <title>"
constexpr std::size_t kMsgHeading = 30;        // JIMTEXT: the question, then the eight entries
constexpr std::size_t kEStringRaceName = 645;  // E string of the first race's name
constexpr std::size_t kGreeting = 0x80;        // DIPLOMS entries: greeting (+1 when the empire dislikes the viewer)
constexpr std::size_t kHeaderFont = 4;

// Colour index of the header by the empire's colour 0..7 (the palette part's text colours).
constexpr std::array<std::uint8_t, 8> kHeaderColour{0xF3, 0xF0, 0xFD, 0xE3, 0xF5, 0xEB, 0xF4, 0xF1};
constexpr std::int32_t kHeaderY = 10;
constexpr std::int32_t kHeadingX = 10;
constexpr std::int32_t kHeadingY = 118;
constexpr std::int32_t kEntryY = 139;  // the first entry; the others follow every 21 pixels
constexpr std::int32_t kEntryPitch = 21;
constexpr std::int32_t kMessageCentreX = 316;
constexpr std::int32_t kMessageCentreY = 440;
constexpr std::int32_t kMessageWidth = 470;

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;

Colours colours_of(std::uint8_t slot0, std::uint8_t others) {
    Colours c;
    c.fill(others);
    c[0] = slot0;
    return c;
}

render::TextStyle style_of(const Colours& colours, unsigned outline = 0) {
    render::TextStyle s;
    s.font = kHeaderFont;
    s.colours = colours;
    s.outline_style = outline;
    s.outline_colour = 0;
    return s;
}

void print_at(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
              std::int32_t y, std::string_view text) {
    const auto& clip = surface.clip();
    render::draw_text(surface.pixels(), fonts, style, {x, y}, text, clip ? &*clip : nullptr);
}

// Text of an entry, trailing NUL padding cut.
std::string_view letter_of_language(unsigned language) {
    static constexpr std::array<std::string_view, 5> kLetters{"E", "G", "F", "S", "I"};
    return kLetters[std::min<std::size_t>(language, kLetters.size() - 1)];
}

}  // namespace

std::string fill_audience_text(std::string_view text, const sim::AudienceView& view, std::string_view viewer_race,
                               std::string_view other_race) {
    std::string out;
    for (const char c : text) {
        const auto code = static_cast<unsigned char>(c);
        if (code < 0x80) {
            out += c;
            continue;
        }
        switch (code) {
            case 0x80:
                out += view.viewer_leader;
                break;
            case 0x81:
                out += viewer_race;
                break;
            case 0x82:
            case 0x86:
                out += other_race;
                break;
            case 0x83:
                out += view.leader;
                break;
            default:
                break;  // the other codes need facts the read-only scene does not have
        }
    }
    return out;
}

Expected<std::shared_ptr<const AudienceArt>, std::string> load_audience_art(Assets& assets,
                                                                            const sim::AudienceView& view) {
    auto art = std::make_shared<AudienceArt>();
    const std::size_t race = std::min<std::size_t>(view.race, kLastRace);
    const auto fail = [](const std::string& what) {
        return Unexpected<std::string>{std::format("audience scene: {}", what)};
    };
    if (auto picture = assets.picture(kDiplomat, race)) {  // the small icons carry the scene's palette
        art->palette = (*picture)->palette;
    } else {
        return fail(picture.error());
    }
    // The room frames are drawn over each other, then the hologram frames over the finished room.
    render::Framebuffer8 canvas(kScreenSize);
    for (std::size_t f = 0; f < kAudienceEntranceFrames; ++f) {
        auto sprite = assets.sprite(kDiplomat, kEntryRoom + 2 * race, f);
        if (!sprite) {
            return fail(sprite.error());
        }
        render::draw_sprite(canvas, **sprite, {0, 0}, nullptr);
        art->entrance.push_back(canvas);
    }
    for (std::size_t f = 0; f < kAudienceLoopFrames; ++f) {
        auto sprite = assets.sprite(kDiplomat, kEntryHologram + 2 * race, f);
        if (!sprite) {
            return fail(sprite.error());
        }
        render::draw_sprite(canvas, **sprite, {0, 0}, nullptr);
        art->loop.push_back(canvas);
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        return fail(fonts.error());
    }

    // Names of the two races (the placeholders of the texts).
    std::string viewer_race;
    std::string other_race;
    if (auto e = assets.e_strings()) {
        if (auto n = (*e)->at(kEStringRaceName + view.viewer_race)) {
            viewer_race = std::string{*n};
        }
        if (auto n = (*e)->at(kEStringRaceName + view.race)) {
            other_race = std::string{*n};
        }
    } else {
        return fail(e.error());
    }
    const auto message = [&](std::string_view archive, std::size_t number) -> Expected<std::string, std::string> {
        return assets.language_message(archive, number);
    };
    auto header = message("JIMTEXT2.LBX", kMsgHeader);
    auto heading = message("JIMTEXT.LBX", kMsgHeading);
    if (!header || !heading) {
        return fail(!header ? header.error() : heading.error());
    }
    art->header = fill_audience_text(*header, view, viewer_race, other_race);
    art->heading = *heading;
    for (std::size_t i = 0; i < std::min(view.entry_count, sim::kAudienceEntries); ++i) {
        auto entry = message("JIMTEXT.LBX", view.messages[i]);
        if (!entry) {
            return fail(entry.error());
        }
        art->entries[i] = *entry;
    }

    // The greeting (or the refusal): one of the alternative wordings of a diplomacy message entry.
    const std::size_t number = view.talks ? kGreeting + (view.dislikes ? 1 : 0) : view.refusal_message;
    const std::string archive = std::format("DIPLOMS{}.LBX", letter_of_language(assets.language()));
    auto bytes = assets.files().entry(archive, number);
    if (!bytes) {
        return fail(bytes.error());
    }
    auto entry = formats::parse_diplomacy(*bytes, std::format("{}:{}", archive, number));
    if (!entry) {
        return fail(entry.error().message);
    }
    if (entry->used_slots > 0) {
        art->message = fill_audience_text(entry->slots[view.pick % entry->used_slots], view, viewer_race, other_race);
    }
    return std::shared_ptr<const AudienceArt>{std::move(art)};
}

void draw_audience(Surface& surface, const AudienceArt& art, const sim::AudienceView& view,
                   const AudienceState& state) {
    surface.clear_clip();
    if (art.palette) {
        surface.apply(*art.palette);
    }
    const auto entrance = static_cast<std::int32_t>(kAudienceEntranceFrames);
    const std::int32_t frame = std::max<std::int32_t>(0, state.frame);
    const render::Framebuffer8* picture = nullptr;
    if (frame < entrance) {
        if (static_cast<std::size_t>(frame) < art.entrance.size()) {
            picture = &art.entrance[static_cast<std::size_t>(frame)];
        }
    } else if (!art.loop.empty()) {
        picture = &art.loop[static_cast<std::size_t>(frame - entrance) % art.loop.size()];
    }
    if (picture) {
        surface.pixels().blit(*picture, {0, 0});
    } else {
        surface.fill(0);
    }
    if (frame < entrance || !art.fonts) {
        return;  // no texts while the room still builds up
    }
    const render::FontSet& fonts = *art.fonts;

    // The header: centred at the top in the empire's colour; slot 0 of the glyphs is black.
    const render::TextStyle header = style_of(colours_of(0, kHeaderColour[std::min<std::size_t>(view.colour, 7)]), 1);
    print_at(surface, fonts, header, 320 - render::text_width(fonts, header, art.header) / 2, kHeaderY, art.header);

    if (view.talks) {
        const render::TextStyle normal = style_of(colours_of(0xF8, 0xFD));
        const render::TextStyle chosen = style_of(colours_of(0xFA, 0xFF));
        const render::TextStyle dim = style_of(colours_of(0xF8, 0xFA));
        print_at(surface, fonts, normal, kHeadingX, kHeadingY, art.heading);
        for (std::size_t i = 0; i < std::min(view.entry_count, sim::kAudienceEntries); ++i) {
            const render::TextStyle& style =
                !view.enabled[i] ? dim : (static_cast<std::int32_t>(i) == state.selected ? chosen : normal);
            print_at(surface, fonts, style, kHeadingX, kEntryY + static_cast<std::int32_t>(i) * kEntryPitch,
                     art.entries[i]);
        }
    }

    // The message at the bottom: wrapped, every line centred, the block centred vertically.
    render::ParagraphStyle ps;
    ps.font = kHeaderFont;
    ps.colours[0] = colours_of(0xF8, 0xFD);
    ps.outline_style = 4;
    ps.outline_colour = 0;
    const auto layout = render::layout_paragraph(fonts, ps, art.message, kMessageWidth);
    const std::int32_t top = kMessageCentreY - (layout.height() + 1) / 2;
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        render::ParagraphLayout one = layout;
        one.lines = {layout.lines[i]};
        std::int32_t w = 0;
        for (const auto& run : layout.lines[i].runs) {
            render::TextStyle ts = style_of(ps.colours[0]);  // (width only)
            ts.hspace = layout.style.hspace;
            w += render::text_width(fonts, ts, run.text);
        }
        render::draw_paragraph(surface.pixels(), fonts, one,
                               {kMessageCentreX - w / 2, top + static_cast<std::int32_t>(i) * layout.pitch}, nullptr);
    }
}

AudienceScreen::AudienceScreen(sim::AudienceView view, std::shared_ptr<const AudienceArt> art)
    : view_(std::move(view)), art_(std::move(art)) {
    // The first usable entry is highlighted.
    for (std::size_t i = 0; i < std::min(view_.entry_count, sim::kAudienceEntries); ++i) {
        if (view_.enabled[i]) {
            state_.selected = static_cast<std::int32_t>(i);
            break;
        }
    }
}

Transition AudienceScreen::handle(const InputEvent& event) {
    const auto entrance = static_cast<std::int32_t>(kAudienceEntranceFrames);
    if (event.type == InputEvent::Type::key_down) {
        if (state_.frame < entrance - 1) {
            state_.frame = entrance - 1;  // a key skips the entrance
            return Transition::stay();
        }
        if (event.key == Key::escape) {
            return Transition::pop();
        }
    }
    if (event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_down) {
        const bool menu = view_.talks && state_.frame >= entrance;
        const std::size_t count = std::min(view_.entry_count, sim::kAudienceEntries);
        for (std::size_t i = 0; menu && i < count; ++i) {
            const render::Rect field{kHeadingX, kEntryY + static_cast<std::int32_t>(i) * kEntryPitch - 2, 180, 19};
            if (!field.contains(event.pos) || !view_.enabled[i]) {
                continue;
            }
            state_.selected = static_cast<std::int32_t>(i);
            if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left &&
                i + 1 == count) {          // the last entry of both menus is "good bye"
                return Transition::pop();  // the other entries would send a proposal: not in the read-only scene
            }
        }
        if (event.type == InputEvent::Type::mouse_down && state_.frame < entrance - 1) {
            state_.frame = entrance - 1;  // a click skips the entrance
        }
    }
    return Transition::stay();
}

Transition AudienceScreen::tick() {
    if (++ticks_ < kTicksPerFrame) {
        return Transition::stay();
    }
    ticks_ = 0;
    const auto entrance = static_cast<std::int32_t>(kAudienceEntranceFrames);
    if (state_.frame < entrance - 1) {
        ++state_.frame;
    } else {
        const auto loop = static_cast<std::int32_t>(kAudienceLoopFrames);
        state_.frame = entrance + (state_.frame - entrance + 1 + loop) % loop;
    }
    return Transition::stay();
}

void AudienceScreen::draw(Surface& surface) {
    draw_audience(surface, *art_, view_, state_);
}

}  // namespace openmoo2::ui
