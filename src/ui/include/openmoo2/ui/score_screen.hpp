// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The end of the game's screens (docs/re/hall-of-fame.md, issue #207): the final score screen (SCORE.LBX) with the
// parts of the score, and the hall of fame table (also opened from the main menu's HALL OF FAME button). Texts are the
// player's own (H strings as formats, E strings for race and difficulty words), never ours.
// **Not exact:** the icon rows (the original shuffles the icons and picks the jobs with the game's generator; the
// remake uses its own fixed stream, so only counts and races match) and the rule line above the total.
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/hall_of_fame.hpp"
#include "openmoo2/sim/score_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/wide_paintings.hpp"

namespace openmoo2::ui {

// SCORE.LBX entries.
inline constexpr std::size_t kScoreBackground = 0;  // the score screen's picture and palette
inline constexpr std::size_t kScoreCross = 1;       // the red cross over an eliminated empire's picture (42 x 48)
inline constexpr std::size_t kScorePortrait = 2;    // + race number: the picture of an eliminated empire (40 x 46)
inline constexpr std::size_t kHallBackground = 15;  // the table's picture
// H string (message routine) numbers of the score rows (docs/re/hall-of-fame.md).
inline constexpr std::size_t kMsgTime = 0x15E, kMsgPeople = 0x15C, kMsgNoneEliminated = 0x158,
                             kMsgOneEliminated = 0x159, kMsgManyEliminated = 0x15A, kMsgOneCaptured = 0x154,
                             kMsgManyCaptured = 0x155, kMsgTechnology = 0x15D, kMsgOrion = 0x15B, kMsgAntares = 0x153,
                             kMsgCouncil = 0x156, kMsgTotal = 0x157, kMsgBestScore = 0x27, kMsgGoodScore = 0x28,
                             kMsgCheat = 0x17;
// E string numbers of the five difficulty words (0 .. 4).
inline constexpr std::array<std::size_t, 5> kDifficultyStrings{545, 280, 190, 318, 328};
inline constexpr std::size_t kEStringRaceName = 645;  // + race number

// Pictures and texts of the score screen.
struct ScoreArt {
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // the mouse pointer in this screen's colours
    std::optional<formats::PalettePart> palette{};
    std::shared_ptr<const render::Sprite> background{};
    std::shared_ptr<const render::Sprite> cross{};
    std::vector<std::shared_ptr<const render::Sprite>> portraits{};  // by race number
    // RACEICON.LBX pictures of the inhabitants by entry (pop_icon_entry), the golden ones of the conquered included.
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> pop_icons{};
    std::vector<std::string> race_names{};  // E strings, by race number
    std::shared_ptr<const render::FontSet> fonts{};
    // The row formats (H strings): "%d" is the number of the row where it has one.
    std::string time, people, none_eliminated, one_eliminated, many_eliminated, one_captured, many_captured, technology,
        orion, antares, council, total;
    std::string best_message, good_message;              // formats with the leader's name
    std::string cheat_message;                           // instead of them after a cheat code, no name in it
    std::shared_ptr<const WarningBoxArt> warning_box{};  // the box the message appears in
};

[[nodiscard]] Expected<std::shared_ptr<const ScoreArt>, std::string> load_score_art(Assets& assets);
// The final score as its row prints it; the factor of a race shows its working: "(100 x 1.40) 140".
[[nodiscard]] std::string score_total_text(const sim::FinalScore& parts);

// `wide`: the background for `places`; without it the original's picture is drawn.
void draw_score(Surface& surface, const ScoreArt& art, const sim::ScoreView& view, const ScorePlaces& places = {},
                const render::Framebuffer8* wide = nullptr);

// Pictures and words of the hall of fame.
struct HallArt {
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // the mouse pointer in this screen's colours
    std::optional<formats::PalettePart> palette{};
    std::shared_ptr<const render::Sprite> background{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::array<std::string, 5> difficulty{};
    bool fit_words = false;  // races and difficulties in a font that fits the columns (every language but English)
};

[[nodiscard]] Expected<std::shared_ptr<const HallArt>, std::string> load_hall_art(Assets& assets);

// The colours of the row just entered swell and fade: every text colour but the shadow lies `phase` (-1 .. 6) places
// further up the palette. One step every six passes of the original's loop.
class HallGlow {
public:
    static constexpr int kPassesPerStep = 6;
    HallGlow() = default;
    HallGlow(std::size_t place, int phase) noexcept : place_(place), phase_(phase) {}  // `place` in HallOfFame::entries
    void pass() noexcept;
    [[nodiscard]] int phase_of(std::size_t place) const noexcept;  // held near its top with "calm pictures"

private:
    std::optional<std::size_t> place_{};  // none = no row glows
    int phase_ = 0;
    int step_ = 1;
    int passes_ = 0;
};

// An entry without any name and score (a table with free places, which the original does not have) stays blank.
void draw_hall(Surface& surface, const HallArt& art, const sim::HallOfFame& hall, const ScorePlaces& places = {},
               const render::Framebuffer8* wide = nullptr, const HallGlow& glow = {});

// Which input goes on from the score screen and the table (docs/re/hall-of-fame.md, section 1). `original` = as the
// original does (Classic): Escape, Enter or a left click; its message box takes Enter and either mouse button but not
// Escape. `any_key` = every key and a left click (Remake), the box and the table also a right click.
enum class EndPageKeys : std::uint8_t { any_key, original };

// The score screen. With a `message` (the hall of fame's text with the leader's name) the first input opens it in the
// warning box over the screen and the next one goes on. `next` = what follows, empty = pop.
class ScoreScreen final : public Screen {
public:
    ScoreScreen(sim::ScoreView view, std::shared_ptr<const ScoreArt> art, std::function<Transition()> next = {},
                std::string message = {}, EndPageKeys keys = EndPageKeys::any_key);
    // Called once, at the first input that goes on: gives the score its place, and returns the message, empty = none.
    void set_entering(std::function<std::string()> enter) { enter_ = std::move(enter); }
    [[nodiscard]] std::string_view name() const noexcept override { return "score"; }
    // The message lies over the score.
    [[nodiscard]] std::int64_t shown_page() const override { return message_open_ ? 1 : 0; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    Transition tick() override;
    void draw(Surface& surface) override;
    [[nodiscard]] std::function<void(Surface&)> inner_box() const override;
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kScoreLargestCanvas; }
    [[nodiscard]] bool message_open() const noexcept { return message_open_; }

protected:
    void canvas_changed() override;

private:
    [[nodiscard]] std::size_t light_frame() const noexcept;
    sim::ScoreView view_;
    std::shared_ptr<const ScoreArt> art_;
    ScorePlaces places_{};
    render::Framebuffer8 background_{};  // for a canvas larger than 640x480, made when first drawn
    std::function<Transition()> next_;
    std::function<std::string()> enter_{};
    std::string message_;
    EndPageKeys keys_ = EndPageKeys::any_key;
    bool message_open_ = false;
    PassClock lights_{PassClock::kHalfTimerPasses};  // the lights of the message box
    std::size_t light_passes_ = 0;
};

// The table, closed by the same input as the score screen (`next` = what follows, empty = pop). `glow` = the row of the
// score just entered.
class HallScreen final : public Screen {
public:
    HallScreen(sim::HallOfFame hall, std::shared_ptr<const HallArt> art, std::function<Transition()> next = {},
               EndPageKeys keys = EndPageKeys::any_key, HallGlow glow = {});
    [[nodiscard]] std::string_view name() const noexcept override { return "hall-of-fame"; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    Transition tick() override;
    void draw(Surface& surface) override;
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kScoreLargestCanvas; }

protected:
    void canvas_changed() override;

private:
    sim::HallOfFame hall_;
    std::shared_ptr<const HallArt> art_;
    ScorePlaces places_{};
    render::Framebuffer8 background_{};
    std::function<Transition()> next_;
    EndPageKeys keys_ = EndPageKeys::any_key;
    HallGlow glow_{};
};

}  // namespace openmoo2::ui
