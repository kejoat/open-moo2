// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The full-screen clip of an event in its frame.
#include "openmoo2/ui/event_clip_screen.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kFrameArchive = "MAINPUPS.LBX";
constexpr std::size_t kFrameEntry = 0x53;
// The frame's centre is this much right of and below the screen's, the film's is not.
constexpr render::Point kFrameShift{3, 1};

}  // namespace

// Loads the frame picture.
Expected<std::shared_ptr<const render::Sprite>, std::string> load_event_clip_frame(Assets& assets) {
    return assets.sprite(kFrameArchive, kFrameEntry, 0);
}

// The screen of one clip.
EventClipScreen::EventClipScreen(std::shared_ptr<const render::Sprite> frame, std::unique_ptr<VideoPlayer> player)
    : frame_(std::move(frame)), player_(std::move(player)) {}

// A key or click skips the clip.
Transition EventClipScreen::handle(const InputEvent& event) {
    const bool key = event.type == InputEvent::Type::key_down;
    // Either button: one routine of the original plays all films (docs/re/videos.md "The play routine").
    const bool click = event.type == InputEvent::Type::mouse_down &&
                       (event.button == MouseButton::left || event.button == MouseButton::right);
    return !player_ || key || (click && rest_ == 0) ? Transition::pop() : Transition::stay();
}

// Plays the clip and closes when it ends.
Transition EventClipScreen::tick() {
    rest_ = std::max(rest_ - 1, 0);
    constexpr std::uint64_t kScreenTickMicros = 1'000'000 / 60;
    if (!player_) {
        return Transition::pop();
    }
    player_->advance(kScreenTickMicros);
    if (player_->finished() && !player_->error().empty()) {
        OPENMOO2_LOG_WARN("ui", "clip '{}': {}", player_->name(), player_->error());
    }
    return player_->finished() ? Transition::pop() : Transition::stay();
}

void EventClipScreen::sound_device_came() {
    if (player_) {
        player_->sound_device_came();
    }
}

// Draws the frame and the film's pixels with their colours.
void EventClipScreen::draw(Surface& surface) {
    surface.clear_clip();
    if (frame_) {
        surface.draw(*frame_, {(kScreenSize.w - frame_->size.w) / 2 + kFrameShift.x,
                               (kScreenSize.h - frame_->size.h) / 2 + kFrameShift.y});
    }
    if (!player_ || !player_->has_picture()) {
        return;
    }
    // Only the colours of the film's own pixels are set; the screen below keeps its palette.
    formats::Vga6Palette palette = surface.palette();
    const render::Size size = player_->size();
    const render::Rect at = video_destination(size, VideoFit::native);
    const std::span<const std::uint8_t> pixels = player_->picture();
    for (std::int32_t y = 0; y < at.h; ++y) {
        for (std::int32_t x = 0; x < at.w; ++x) {
            const std::uint8_t c =
                pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) + static_cast<std::size_t>(x)];
            const formats::Rgb rgb = player_->palette().colors[c];
            palette[c] = {static_cast<std::uint8_t>(rgb.r >> 2), static_cast<std::uint8_t>(rgb.g >> 2),
                          static_cast<std::uint8_t>(rgb.b >> 2)};
            surface.pixels().put({at.x + x, at.y + y}, c);
        }
    }
    surface.set_palette(palette);
}

}  // namespace openmoo2::ui
