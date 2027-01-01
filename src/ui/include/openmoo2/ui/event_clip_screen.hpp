// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A film of an event in a framed window over the screen below (docs/re/videos.md "Event clips", issue #225): the
// original's way to show a small clip during the game. A key or either button ends it.
#include <memory>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/video.hpp"

namespace openmoo2::ui {

// The frame picture round the clip.
[[nodiscard]] Expected<std::shared_ptr<const render::Sprite>, std::string> load_event_clip_frame(Assets& assets);

// Plays the clip of an event over the screen below.
class EventClipScreen final : public Screen {
public:
    EventClipScreen(std::shared_ptr<const render::Sprite> frame, std::unique_ptr<VideoPlayer> player);

    [[nodiscard]] std::string_view name() const noexcept override { return "event-clip"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool scales_with_animation_speed() const noexcept override { return false; }
    // The original asks for the button itself, there is no field that would sound.
    [[nodiscard]] ClickSound click_sound(render::Point /*at*/) const override { return ClickSound::none; }
    Transition handle(const InputEvent& event) override;
    // Classic: a film looks at the buttons itself (docs/re/videos.md).
    [[nodiscard]] PressUse press_use(render::Point /*at*/, MouseButton /*button*/) const override {
        return PressUse::own;
    }
    Transition tick() override;
    void rest_clicks(std::int32_t ticks) noexcept { rest_ = ticks; }  // as VideoSequenceScreen
    void draw(Surface& surface) override;
    void sound_device_came() override;

    [[nodiscard]] const VideoPlayer* player() const noexcept { return player_.get(); }

private:
    std::shared_ptr<const render::Sprite> frame_;
    std::unique_ptr<VideoPlayer> player_;
    std::int32_t rest_ = 0;
};

}  // namespace openmoo2::ui
