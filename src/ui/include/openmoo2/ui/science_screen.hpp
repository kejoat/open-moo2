// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The scene of a finished research field (docs/re/breakthrough-scene.md, issue #257): the empire's scientist in the
// laboratory, the new application turning in its tube, the monitor with its name and description, and the field's name
// at the bottom. A click or key goes on to the next application of the field; after the last one the monitor closes
// and the app opens the choice of the next field.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/blend.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

using SpriteFrames = std::vector<std::shared_ptr<const render::Sprite>>;

// One application of the field: its pictures (TANM_<number>.LBX 0, colours 149..191), name and description.
struct ScienceApp {
    std::optional<formats::PalettePart> palette{};
    SpriteFrames frames{};
    std::string title{};
    std::string text{};
};

// Pictures and texts of the research scene.
struct ScienceArt {
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // the mouse pointer in this screen's colours
    std::optional<formats::PalettePart> scientist_palette{};        // SR_R<race>_SC.LBX 0: colours 0..148
    std::optional<formats::PalettePart> palette{};                  // SCIENCE.LBX 0: colours 192..255
    SpriteFrames scientist{};  // every frame is drawn over the ones before; after the last the first one clears all
    SpriteFrames room{};       // SCIENCE.LBX 2: the gas in the tube (every frame whole, translucent)
    SpriteFrames monitor{};    // SCIENCE.LBX 1: opens with the frames before `monitor_loop`, then repeats the others
    std::size_t monitor_loop = 0;
    std::vector<ScienceApp> apps{};
    std::string caption{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::optional<std::array<formats::BlendColour, formats::kFontBlendCount>> blends{};
};
// The sentence at the bottom: the first message of BILLTEXT.LBX names the finished field (code 0x89); the scene of a
// technology a spy stole uses message 2 with the technology (0x83) and the race of the victim (0x87) (issue #269), that
// of the technologies captured with a colony message 3 with its planet (0x8A) (#1196).
struct ScienceCaption {
    std::size_t message = 1;
    std::string technology{};
    std::string race{};
    std::string planet{};
    // Who stands in the laboratory: the scientist, a spy or a soldier (SR_R<race>_SC.LBX, _SP, _TR).
    bool spy = false;
    bool soldier = false;
    std::string own{};  // a sentence of our own in the letters of the font, instead of the message (#1692)
};
// `race` = the picture set of the empire (player byte +0x25), `field` the finished field, `apps` its applications
// (tech numbers, as `sim::next_breakthrough` lists them). Errors name the archive, the entry and the problem.
[[nodiscard]] Expected<std::shared_ptr<const ScienceArt>, std::string> load_science_art(
    Assets& assets, int race, int field, const std::vector<std::uint16_t>& apps, const ScienceCaption& caption = {});

// The scene that shows what was just researched.
class ScienceScreen final : public Screen {
public:
    // `done` is asked for the transition once the last application was clicked away and the monitor has closed; null =
    // the scene just closes. Without `animations` (the GAME menu's switch) the scientist and the
    // monitor's opening, closing and text stand still.
    ScienceScreen(std::shared_ptr<const ScienceArt> art, bool animations, std::function<Transition()> done = {});

    [[nodiscard]] std::string_view name() const noexcept override { return "science"; }
    [[nodiscard]] bool reads_on() const noexcept override { return true; }
    // The application shown, and whether its text stands there yet.
    [[nodiscard]] std::int64_t shown_page() const override {
        return static_cast<std::int64_t>(app_) * 8 + static_cast<std::int64_t>(stage_);
    }
    // The original's field has no sound (docs/re/game-audio.md).
    [[nodiscard]] ClickSound click_sound(render::Point /*at*/) const override { return ClickSound::none; }
    Transition handle(const InputEvent& event) override;
    // Classic: it goes on at the press (docs/re/breakthrough-scene.md, #2406).
    [[nodiscard]] PressUse press_use(render::Point /*at*/, MouseButton /*button*/) const override {
        return PressUse::own;
    }
    Transition tick() override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override { return one_field_key(key, true); }
    void draw(Surface& surface) override;

    // For the comparison with captures: passes of the original's loop drawn so far, and the shown application.
    [[nodiscard]] std::uint32_t passes() const noexcept { return passes_; }
    [[nodiscard]] std::size_t app() const noexcept { return app_; }

private:
    // The steps of the research scene.
    enum class Stage : std::uint8_t { room, show, close, done };
    void pass();
    void advance();
    void next_scientist_frame();
    void show_app(std::size_t app);
    void make_panel();

    std::shared_ptr<const ScienceArt> art_;
    bool animations_;
    std::function<Transition()> done_;
    Stage stage_ = Stage::room;
    render::Framebuffer8 scientist_{kScreenSize};  // the scientist's picture so far
    render::Framebuffer8 panel_;                   // the monitor's text, colour 0 = nothing
    std::size_t scientist_frame_ = 0, room_frame_ = 0, monitor_frame_ = 0, app_frame_ = 0;  // the next to draw
    std::size_t drawn_room_ = 0, drawn_monitor_ = 0, drawn_app_ = 0;                        // the ones on the screen
    bool app_visible_ = false, monitor_visible_ = false, text_visible_ = false;
    bool text_ready_ = false;  // the monitor is open: the text shows from the next pass on
    std::size_t app_ = 0;
    std::int32_t dissolve_ = 0;  // percent of the panel's pixels that are still scattered
    std::int32_t scatter_ = 0;   // how far, in pixels (a power of two less one)
    std::int32_t drawn_dissolve_ = 0, drawn_scatter_ = 0;
    std::int32_t fade_ = 0;  // passes of the room's fade-in that are left
    std::uint32_t passes_ = 0;
    std::int32_t clock_ = 0;
    bool next_ = false;
};

}  // namespace openmoo2::ui
