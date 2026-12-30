// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The landing scene after YES for a colony ship (issue #205, docs/re/colonise-question.md "The landing scene"), Classic
// presentation, verified pixel for pixel against DOSBox captures of four landings: the colony screen's backdrop (the
// stars of COLONY2.LBX 49 and the planet's PLANETS.LBX landscape; nothing is generated, so the scene is a pure function
// of the colony), the title line, the 73 complete frames of the two landers (COLONY.LBX 6, translucent shadows) at one
// frame per timer tick of the original (18.2 a second) and, from frame 70 on, the planet's facts at the top left. A
// left click ends it (a key does not); the star name prompt and the colony screen follow (the app decides).
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/wide_scenes.hpp"

namespace openmoo2::ui {

inline constexpr std::int32_t kLandingTitleCentreX = 319;  // the title is centred on this column
inline constexpr std::int32_t kLandingTitleY = 10;
inline constexpr std::int32_t kLandingFactsX = 20;
inline constexpr std::int32_t kLandingFactsFirstY = 40;  // the facts are 20 pixels apart
inline constexpr std::int32_t kLandingFactsPitch = 20;
inline constexpr std::size_t kLandingFactsFrame = 70;  // the facts show from this frame on (the original: drawn frame
                                                       // number + 1 >= frame count - 2)
// The original's timer: 1193182 / 65536 ticks a second; the animation steps one frame per tick (verified: 24 frames in
// 24 ticks). The screen clock runs at 60 ticks a second.
inline constexpr std::int64_t kTimerTicksPer100Seconds = 1820;  // 18.2 a second
inline constexpr std::int64_t kScreenTicksPerSecond = 60;

// The texts of the scene, already formatted from the player's own data (the app fills them).
struct LandingTexts {
    std::string title{};               // "colony built on <planet>"
    std::vector<std::string> facts{};  // top to bottom, 20 pixels apart from y 40
};

// What the scene says about the planet (the app reads it from the game).
struct LandingFacts {
    std::string planet_name{};  // as the original prints it: the star's name and the place ("Prime" for the first)
    std::string race{};         // the owner's race name
    std::uint8_t size = 0;      // planet byte +5
    std::uint8_t climate = 0;   // the colony's climate (colony +0xE2)
    std::uint8_t richness = 0;  // planet byte +10
    std::uint8_t gravity = 1;   // planet byte +6
    std::uint8_t special = 0;   // planet byte +15; 0 = none (no line)
    std::int32_t max_population = 0;  // the owner's limit on the planet (the original's max population routine)
    bool comma = false;  // Italian data: a comma between size and climate, a format of the original's program (#1565)
};

// The title and the facts in the original's order and formats (E strings 0xE5; 0x28, 0x2D, 0x1F, 0x176, the gravity
// word and, for a special, 0x46 with its word), from the player's own E strings.
[[nodiscard]] LandingTexts landing_texts(const formats::StringTable& e_strings, const LandingFacts& facts);

// The pictures of a landing scene.
struct LandingArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 1 (the colony screen's)
    std::array<formats::BlendColour, formats::kFontBlendCount> blend_colours{};
    std::optional<formats::PalettePart> stars_palette{};
    std::optional<formats::PalettePart> backdrop_palette{};
    std::shared_ptr<const render::Sprite> stars{};                 // COLONY2.LBX 49
    std::shared_ptr<const render::Sprite> backdrop{};              // PLANETS.LBX type * 3 + scenery
    std::vector<std::shared_ptr<const render::Sprite>> landers{};  // COLONY.LBX 6, every frame
    std::size_t loop_frame = 0;                                    // the animation stays here after its last frame
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::shared_ptr<const render::FontSet> fonts{};
};

// `planet_type` is the colony's climate (colony +0xE2), `scenery` the planet's byte +9, as for the colony screen.
[[nodiscard]] Expected<std::shared_ptr<const LandingArt>, std::string> load_landing_art(Assets& assets,
                                                                                        std::uint8_t planet_type,
                                                                                        std::uint8_t scenery);

// The frame shown after `screen_ticks` ticks of the screen clock (the first frame at tick 0), held at the loop frame.
[[nodiscard]] std::size_t landing_frame_at(const LandingArt& art, std::int64_t screen_ticks) noexcept;

// The text style of the scene (font 4, shadow below in colour 0x50, the colony screen's colour table).
[[nodiscard]] render::TextStyle landing_text_style() noexcept;

// The scene's landscape on a larger canvas, the same pictures as on the colony screen that follows: continued at both
// sides, and the rows above it where its sky is painted.
struct LandingLandscape {
    std::shared_ptr<const render::Sprite> wide{};
    std::shared_ptr<const render::Sprite> sky{};
};
[[nodiscard]] LandingLandscape landing_landscape(const LandingArt& art, const ScenePlaces& places);

// How many rows above their place over the ground the landers of a frame fly on a canvas with `rows` more: they come in
// at its top edge and are at the original's height long before they touch the ground.
[[nodiscard]] std::int32_t lander_lift(std::size_t frame, std::int32_t rows) noexcept;

// One picture of the scene with lander frame `frame`. On a larger surface `places` says where everything stands and
// `landscape` has its pictures.
void draw_landing_scene(Surface& surface, const LandingArt& art, const LandingTexts& texts, std::size_t frame,
                        const ScenePlaces& places = {}, const LandingLandscape& landscape = {});

// The landing on a planet, with what follows as an overlay.
class LandingScreen final : public Screen {
public:
    // `done` runs once when a left click ends the scene and says what follows. A `push` it returns is kept as an
    // overlay over the still scene (the star name prompt): input and ticks go to it, it is drawn over the scene; a
    // `replace` or `push` the overlay returns is passed on (the colony screen replaces the scene), and when the
    // overlay closes itself (`pop`) `after` runs instead. Without an overlay `done`'s transition is passed on.
    using Done = std::function<Transition()>;
    // The landers' sounds (the original: descent at frames 1 and 2, touchdown at 57 and 62).
    using Sound = std::function<void(const audio::EffectOrder&)>;
    LandingScreen(std::shared_ptr<const LandingArt> art, LandingTexts texts, Done done, Done after = {},
                  Sound sound = {});

    [[nodiscard]] std::string_view name() const noexcept override { return "landing"; }
    [[nodiscard]] bool takes_text() const noexcept override { return overlay_ && overlay_->takes_text(); }
    // Enter and the function keys end it as a click does (seen in the original 2026-12-27, #1560); what lies over the
    // scene has its own keys.
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return overlay_ ? overlay_->original_key_use(key) : original_letters(key, "", false, KeyUse::click);
    }
    [[nodiscard]] bool drag_from(render::Point press) const override {
        return overlay_ && overlay_->drag_from(overlay_->in_frame(press));
    }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kLandscapeLargest; }
    Transition handle(const InputEvent& event) override;
    void set_remake_input(bool on) noexcept override {
        Screen::set_remake_input(on);
        if (overlay_) {
            overlay_->set_remake_input(on);
        }
    }
    [[nodiscard]] PressUse press_use(render::Point at, MouseButton button) const override {
        return overlay_ ? overlay_->press_use(overlay_->in_frame(at), button) : PressUse::waits;
    }
    void press_lost() override;
    // The whole scene, or in the Remake the buttons of what lies over it, with its sounds (#2581).
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override {
        return overlay_ && remake_input() ? overlay_->click_sound(overlay_->in_frame(at)) : Screen::click_sound(at);
    }
    // The scene has no key of its own; in the Remake Enter, Space and Escape are the click that ends it (#1412).
    [[nodiscard]] MarkFields mark_fields() const override { return {.anywhere = !overlay_ && !finished_}; }
    Transition tick() override;
    void draw(Surface& surface) override;
    void other_opens() override {
        if (overlay_) {
            overlay_->other_opens();
        }
    }
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;

    [[nodiscard]] std::size_t frame() const noexcept { return frame_; }
    [[nodiscard]] const Screen* overlay() const noexcept { return overlay_.get(); }

protected:
    void canvas_changed() override;

private:
    Transition pass_on(Transition t);
    ScenePlaces places_{};
    LandingLandscape landscape_{};
    Surface box_{};  // the 640x480 frame the overlay is drawn in on a wide canvas
    std::shared_ptr<const LandingArt> art_;
    LandingTexts texts_;
    Done done_;
    Done after_;
    Sound sound_;
    std::unique_ptr<Screen> overlay_{};
    bool scene_click_ = false;  // the button of the click that opened the overlay is still down
    std::int64_t ticks_ = 0;
    std::size_t frame_ = 0;
    bool finished_ = false;
};

}  // namespace openmoo2::ui
