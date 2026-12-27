// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The small box over the galaxy map between two turns that follow each other by themselves (the settings' switch
// "wait at the end of a turn" off, docs/re/game-menu.md "Turns without waiting"): the empire's name and the stardate.
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/font.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// Texts and pictures of the turn note.
struct TurnNoteArt {
    std::shared_ptr<const render::FontSet> fonts{};
    std::array<formats::BlendColour, formats::kFontBlendCount> blend_colours{};
    std::shared_ptr<const render::Sprite> turn_pressed{};  // the TURN button while the turns run
    std::string text{};
    std::uint8_t colour = 0;  // the empire's colour number 0..7
};
// `stardate_x10` as the map shows it.
[[nodiscard]] Expected<std::shared_ptr<const TurnNoteArt>, std::string> load_turn_note_art(Assets& assets,
                                                                                           std::string_view empire,
                                                                                           std::uint8_t colour,
                                                                                           std::uint32_t stardate_x10);

// Draws over the galaxy map (its palette stays): the held TURN button in the map, the note as a box over it.
void draw_turn_note(Surface& surface, const TurnNoteArt& art, const BoxScale& boxes = {});

// Shows the box for a moment, then tells `done(true)` and closes. A key or a mouse button ends the run: `done(false)`.
class TurnNoteScreen final : public Screen {
public:
    // The original shows the box as long as the next turn is computed, a few tenths of a second on a PC of its time.
    static constexpr int kTicks = 20;

    using Done = std::function<void(bool go_on)>;
    TurnNoteScreen(std::shared_ptr<const TurnNoteArt> art, Done done) : art_(std::move(art)), done_(std::move(done)) {}

    [[nodiscard]] std::string_view name() const noexcept override { return "turn-note"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kMapLargestCanvas; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    [[nodiscard]] bool stops_at_any_press() const override { return true; }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    void draw(Surface& surface) override { draw_turn_note(surface, *art_, box_scale()); }

private:
    Transition close(bool go_on);

    std::shared_ptr<const TurnNoteArt> art_;
    Done done_;
    int ticks_ = 0;
};

}  // namespace openmoo2::ui
