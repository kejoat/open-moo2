// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The tutorial for new players (#306, docs/design/tutorial.md): the steps as a table, the condition that ends each one
// and the progress. It only looks at facts the program hands in: it gives no order and changes no rule. No SDL, no
// game data.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace openmoo2 {

// A part of a screen that can be marked; the program knows where it is and how (ui/tutorial_marks.hpp).
enum class TutorialPlace : std::uint8_t {
    none,
    new_game,
    home_star,
    research,
    colonies_entry,
    colony_names,
    colony_item,
    colonists,
    own_fleet,
    colony_fleet,
    turn_button,
    races_entry,
};

enum class TutorialStep : std::uint8_t { start, look, research, build, colonists, scout, settle, turn, talk, end };
inline constexpr std::size_t kTutorialSteps = 10;

// A screen on which a step's box shows (ui::Screen::name), with the place it marks there and, where the step's own text
// would not fit any more, the text for it.
struct TutorialScreen {
    std::string_view screen{};
    TutorialPlace place = TutorialPlace::none;
    std::string_view english{};
    std::string_view german{};
};
inline constexpr std::size_t kTutorialScreens = 3;

struct TutorialEntry {
    TutorialStep step = TutorialStep::start;
    std::string_view english;
    std::string_view german;
    std::array<TutorialScreen, kTutorialScreens> screens{};
};

// All steps in order: entry i is step i.
[[nodiscard]] std::span<const TutorialEntry, kTutorialSteps> tutorial_steps() noexcept;

// What the program knows about the running game.
struct TutorialFacts {
    bool in_game = false;
    std::uint16_t viewer = 0;
    std::uint32_t stardate = 0;     // x 10
    bool research_chosen = false;   // a project runs
    std::uint64_t first_items = 0;  // a fingerprint of the first item of every own colony
    bool any_item = false;          // at least one own colony builds something
    std::array<int, 3> jobs{};      // own farmers, workers, scientists
    int fleets_under_way = 0;       // own fleets with a course
    int colonies = 0;               // own colonies, without outposts
    bool knows_empire = false;      // another empire has been met
};

class TutorialRun {
public:
    // `step` as kept in the settings; anything outside the table starts at the first step.
    explicit TutorialRun(int step = 0) noexcept { go_to(step); }
    void go_to(int step) noexcept;

    [[nodiscard]] std::size_t index() const noexcept { return index_; }
    [[nodiscard]] const TutorialEntry& entry() const noexcept { return tutorial_steps()[index_]; }
    // The place to mark on `screen`; nullopt = the box does not show there.
    [[nodiscard]] std::optional<TutorialPlace> place_on(std::string_view screen) const noexcept;

    // What the box says on `screen`: the text for it, else the step's. Keys are named by their actions (key_texts.hpp).
    [[nodiscard]] std::string_view text_on(std::string_view screen, bool german) const noexcept;

    // The program shows `screen` with these facts. Moves on over every step that is done; true when the step changed.
    bool observe(std::string_view screen, const TutorialFacts& facts) noexcept;
    // SKIP STEP; false at the last step, which has nothing after it.
    bool skip() noexcept;
    [[nodiscard]] bool last() const noexcept { return index_ + 1 == kTutorialSteps; }

private:
    [[nodiscard]] bool done(std::string_view screen, const TutorialFacts& facts) const noexcept;

    std::size_t index_ = 0;
    std::optional<TutorialFacts> start_{};  // the facts when the step began
    bool seen_ = false;                     // the window the step is about was open during the step
};

}  // namespace openmoo2
