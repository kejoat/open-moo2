// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The announcement of an invader wave that heads for one of the player's stars (docs/re/turn-reports.md section 3,
// issue #225): their animated room over the whole screen with one of their lines at the bottom. Any click or key
// closes it.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/own_scene.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The pictures of the invader's room.
struct InvaderRoomArt {
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // the mouse pointer in this screen's colours
    std::optional<formats::PalettePart> palette{};                  // ANTAROOM.LBX 0
    // ANTAROOM.LBX 1: every frame is drawn over the picture so far; after the last one the frames from `loop` on
    // repeat.
    std::vector<std::shared_ptr<const render::Sprite>> frames{};
    std::size_t loop = 0;
    std::string line{};
    std::shared_ptr<const render::FontSet> fonts{};
};
// `line` = the number of the message in the language's block of ANTARMSG.LBX (0..7).
[[nodiscard]] Expected<std::shared_ptr<const InvaderRoomArt>, std::string> load_invader_room_art(Assets& assets,
                                                                                                 int line);

// The room with one line of speech; a click leaves.
class InvaderRoomScreen final : public Screen {
public:
    // `animated` = the settings' animations are on; otherwise the room stays on its first picture.
    explicit InvaderRoomScreen(std::shared_ptr<const InvaderRoomArt> art, bool animated = true);

    [[nodiscard]] std::string_view name() const noexcept override { return "invader-room"; }
    Transition handle(const InputEvent& event) override;
    // Classic: the click counts when the button is let go, as in the original (#2406).
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override {
        return remake_input() ? std::vector<HeldButton>{} : std::vector{held_everywhere()};
    }
    // Enter or a click alone goes on (seen in the original 2026-12-27, #1560).
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return original_letters(key, "", false, KeyUse::nothing);
    }
    Transition tick() override;
    // Pictures of the player's own (Remake, #1021) of the cave, with which the scene begins, and of the speaker close
    // up; null = none.
    void set_own_pictures(std::shared_ptr<const OwnHalls> cave, std::shared_ptr<const OwnHalls> speaker);
    [[nodiscard]] TrueScene true_scene(const SceneFrame& frame) override;
    void set_scene_hole(std::uint8_t colour) override { present().set_hole(colour); }
    void draw(Surface& surface) override;
    [[nodiscard]] bool framed() const noexcept override { return true; }
    [[nodiscard]] bool fills_height() const noexcept override { return true; }

    [[nodiscard]] std::size_t frame() const noexcept { return frame_; }

private:
    void draw_frame();
    // The painting of the moment: the cave, or the speaker, who is shown again and again.
    [[nodiscard]] bool speaks() const noexcept { return art_ && frame_ >= art_->loop; }
    [[nodiscard]] OwnScene& present() noexcept { return speaks() ? speaker_ : cave_; }

    std::shared_ptr<const InvaderRoomArt> art_;
    bool animated_ = true;
    render::Framebuffer8 picture_{kScreenSize};
    OwnScene cave_{"invaders' cave"};
    OwnScene speaker_{"invaders' speaker"};
    std::size_t frame_ = 0;
    std::int32_t clock_ = 0;
};

}  // namespace openmoo2::ui
