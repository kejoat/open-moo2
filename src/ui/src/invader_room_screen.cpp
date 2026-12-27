// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/invader_room_screen.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/pointer.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kRoomArchive = "ANTAROOM.LBX";
constexpr std::string_view kLineArchive = "ANTARMSG.LBX";
constexpr std::size_t kEntryPalette = 0, kEntryRoom = 1;
constexpr std::size_t kLinesPerLanguage = 8;

constexpr std::size_t kFont = 4;
constexpr unsigned kOutline = 4;  // all eight directions, black, the soft edges in the text's darkest colour
constexpr std::array<std::uint8_t, formats::kFontColourSlots> kColours{0xFA, 0xFE, 0xFF, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF};
// The line is centred in the box x 55, 550 wide; its last row stands at a fixed height.
constexpr std::int32_t kTextCentre = 330, kTextWidth = 550, kTextLastTop = 455;

}  // namespace

// Loads the room's animation and one of its spoken lines.
Expected<std::shared_ptr<const InvaderRoomArt>, std::string> load_invader_room_art(Assets& assets, int line) {
    auto art = std::make_shared<InvaderRoomArt>();
    const auto fail = [](const std::string& what) { return Unexpected<std::string>{"invaders' room: " + what}; };
    auto palette = assets.picture(kRoomArchive, kEntryPalette);
    auto room = assets.picture(kRoomArchive, kEntryRoom);
    if (!palette || !room) {
        return fail(!palette ? palette.error() : room.error());
    }
    art->palette = (*palette)->palette;
    art->pointer_images = pointer_of_picture(assets, kRoomArchive, kEntryPalette);
    for (std::size_t f = 0; f < (*room)->frame_count; ++f) {
        auto frame = assets.sprite(kRoomArchive, kEntryRoom, f);
        if (!frame) {
            return fail(frame.error());
        }
        art->frames.push_back(*frame);
    }
    art->loop = (*room)->loop_frame;
    if (line < 0 || static_cast<std::size_t>(line) >= kLinesPerLanguage) {
        return fail(std::format("there is no line {}", line));
    }
    const std::size_t entry = kLinesPerLanguage * assets.language() + static_cast<std::size_t>(line);
    auto bytes = assets.files().entry(kLineArchive, entry);
    if (!bytes) {
        return fail(bytes.error());
    }
    auto text = formats::parse_message(*bytes, std::format("{}:{}", kLineArchive, entry));
    if (!text) {
        return fail(text.error().message);
    }
    art->line = std::move(*text);
    auto fonts = assets.fonts();
    if (!fonts) {
        return fail(fonts.error());
    }
    art->fonts = *fonts;
    return std::shared_ptr<const InvaderRoomArt>{std::move(art)};
}

InvaderRoomScreen::InvaderRoomScreen(std::shared_ptr<const InvaderRoomArt> art, bool animated)
    : art_(std::move(art)), animated_(animated) {
    draw_frame();
}

// Draws the current animation frame into the screen's own picture.
void InvaderRoomScreen::draw_frame() {
    if (art_ && frame_ < art_->frames.size() && art_->frames[frame_]) {
        render::draw_sprite(picture_, *art_->frames[frame_], {0, 0}, nullptr);
    }
}

Transition InvaderRoomScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down ||
        (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left)) {
        OPENMOO2_LOG_DEBUG("ui", "invaders' room closed");
        return Transition::pop();
    }
    return Transition::stay();
}

Transition InvaderRoomScreen::tick() {
    if (!animated_) {
        return Transition::stay();
    }
    // One picture per two ticks of the original's 18.2 Hz clock (the screen clock runs at 60 Hz).
    constexpr std::int32_t kClockPerScreenTick = 18207;
    constexpr std::int32_t kClockPerFrame = 2 * 60000;
    clock_ += kClockPerScreenTick;
    if (clock_ >= kClockPerFrame) {
        clock_ -= kClockPerFrame;
        ++frame_;
        if (!art_ || frame_ >= art_->frames.size()) {
            frame_ = art_ && art_->loop < art_->frames.size() ? art_->loop : 0;
        }
        draw_frame();
    }
    return Transition::stay();
}

void InvaderRoomScreen::set_own_pictures(std::shared_ptr<const OwnHalls> cave,
                                         std::shared_ptr<const OwnHalls> speaker) {
    cave_.set_pictures(std::move(cave));
    speaker_.set_pictures(std::move(speaker));
}

// The painting of the moment in a picture of the player's own. In the cave only the light of the fire moves; the
// speaker covers what lies behind him. Both are made ready at once, so the scene does not stop when he appears.
TrueScene InvaderRoomScreen::true_scene(const SceneFrame& frame) {
    if (!art_) {
        return {};
    }
    const std::size_t loop = std::min(art_->loop, art_->frames.size());
    cave_.fit(frame, [&] {
        ScenePainting out = painting_of(art_->palette, art_->frames, 0, loop, loop);
        out.shine = 1;
        return out;
    });
    speaker_.fit(frame, [&] { return painting_of(art_->palette, art_->frames, loop, art_->frames.size(), loop); });
    return present().paint(picture_);
}

void InvaderRoomScreen::draw(Surface& surface) {
    surface.clear_clip();
    if (present().shown()) {
        surface.fill(present().hole());
    } else {
        surface.pixels() = picture_;
    }
    if (!art_) {
        return;
    }
    surface.set_pointer_images(art_->pointer_images);
    if (art_->palette) {
        surface.apply(*art_->palette);
    }
    if (!art_->fonts) {
        return;
    }
    render::ParagraphStyle style;
    style.font = kFont;
    style.colours.fill(kColours);
    style.outline_style = 0;
    const render::ParagraphLayout layout = render::layout_paragraph(*art_->fonts, style, art_->line, kTextWidth);
    render::TextStyle ts;
    ts.font = kFont;
    ts.colours = kColours;
    ts.outline_style = kOutline;
    ts.outline_colour = 0;
    ts.outline_slot0 = kColours[0];
    std::int32_t y = kTextLastTop - layout.pitch * (static_cast<std::int32_t>(layout.lines.size()) - 1);
    for (const render::ParagraphLine& line : layout.lines) {
        for (const render::ParagraphRun& run : line.runs) {
            render::draw_text(surface.pixels(), *art_->fonts, ts,
                              {kTextCentre - render::text_width(*art_->fonts, ts, run.text) / 2, y}, run.text, nullptr);
        }
        y += layout.pitch;
    }
}

}  // namespace openmoo2::ui
