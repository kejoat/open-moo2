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
                             kMsgCouncil = 0x156, kMsgTotal = 0x157, kMsgBestScore = 0x27, kMsgGoodScore = 0x28;
// E string numbers of the five difficulty words (0 .. 4).
inline constexpr std::array<std::size_t, 5> kDifficultyStrings{545, 280, 190, 318, 328};
inline constexpr std::size_t kEStringRaceName = 645;  // + race number

struct ScoreArt {
    std::optional<formats::PalettePart> palette{};
    std::shared_ptr<const render::Sprite> background{};
    std::shared_ptr<const render::Sprite> cross{};
    std::vector<std::shared_ptr<const render::Sprite>> portraits{};  // by race number
    // RACEICON.LBX: the population icons (entry race * 13 + 2 * job + 1, job 0 farmer, 1 worker, 2 scientist) and the
    // gold icon of a conquered inhabitant (entry race * 13 + 12), by race number.
    std::vector<std::array<std::shared_ptr<const render::Sprite>, 3>> pop_icons{};
    std::vector<std::shared_ptr<const render::Sprite>> gold_icons{};
    std::vector<std::string> race_names{};  // E strings, by race number
    std::shared_ptr<const render::FontSet> fonts{};
    // The row formats (H strings): "%d" is the number of the row where it has one.
    std::string time, people, none_eliminated, one_eliminated, many_eliminated, one_captured, many_captured, technology,
        orion, antares, council, total;
    std::string best_message, good_message;              // formats with the leader's name
    std::shared_ptr<const WarningBoxArt> warning_box{};  // the box the message appears in
};

[[nodiscard]] Expected<std::shared_ptr<const ScoreArt>, std::string> load_score_art(Assets& assets);

// One picture of the people row or the colonists row (`gold`): the race and, for people, the job picture (0 farmer,
// 1 worker, 2 scientist). Both rows come shuffled, people first, then the colonists, in the order they are drawn.
struct ScoreIcon {
    std::uint8_t race = 0;
    std::uint8_t job = 0;
    bool gold = false;
    bool operator==(const ScoreIcon&) const = default;
};

// The shuffled rows, from a stream that depends only on the view (the original uses the game's generator; a screen
// must not touch the simulation's stream), so a screen draws the same every time.
[[nodiscard]] std::vector<ScoreIcon> score_icon_layout(const sim::ScoreView& view);

// `wide`: the background for `places`; without it the original's picture is drawn.
void draw_score(Surface& surface, const ScoreArt& art, const sim::ScoreView& view, const ScorePlaces& places = {},
                const render::Framebuffer8* wide = nullptr);

struct HallArt {
    std::optional<formats::PalettePart> palette{};
    std::shared_ptr<const render::Sprite> background{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::array<std::string, 5> difficulty{};
    bool fit_words = false;  // races and difficulties in a font that fits the columns (every language but English)
};

[[nodiscard]] Expected<std::shared_ptr<const HallArt>, std::string> load_hall_art(Assets& assets);

void draw_hall(Surface& surface, const HallArt& art, const sim::HallOfFame& hall, const ScorePlaces& places = {},
               const render::Framebuffer8* wide = nullptr);

// The score screen: a key or click goes on (the original waits for a click; docs/re/hall-of-fame.md). With a
// `message` (the hall of fame's "well done" text with the leader's name) the first click opens it in the warning box
// over the screen and the next one goes on. `next` = what follows, empty = pop.
class ScoreScreen final : public Screen {
public:
    ScoreScreen(sim::ScoreView view, std::shared_ptr<const ScoreArt> art, std::function<Transition()> next = {},
                std::string message = {});
    [[nodiscard]] std::string_view name() const noexcept override { return "score"; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void draw(Surface& surface) override;
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] bool message_open() const noexcept { return message_open_; }

protected:
    void canvas_changed() override;

private:
    sim::ScoreView view_;
    std::shared_ptr<const ScoreArt> art_;
    ScorePlaces places_{};
    render::Framebuffer8 background_{};  // for a canvas wider than 640 columns, made when first drawn
    std::function<Transition()> next_;
    std::string message_;
    bool message_open_ = false;
    PassClock lights_{PassClock::kHalfTimerPasses};  // the lights of the message box
    std::size_t light_passes_ = 0;
};

// The table; any key or click closes it (`next` = what follows, empty = pop).
class HallScreen final : public Screen {
public:
    HallScreen(sim::HallOfFame hall, std::shared_ptr<const HallArt> art, std::function<Transition()> next = {});
    [[nodiscard]] std::string_view name() const noexcept override { return "hall-of-fame"; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;
    [[nodiscard]] bool wide() const noexcept override { return true; }

protected:
    void canvas_changed() override;

private:
    sim::HallOfFame hall_;
    std::shared_ptr<const HallArt> art_;
    ScorePlaces places_{};
    render::Framebuffer8 background_{};
    std::function<Transition()> next_;
};

}  // namespace openmoo2::ui
