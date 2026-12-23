// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The tutorial in the running program (#306, docs/design/tutorial.md): the one-time offer over the main menu, the facts
// of the game for core/tutorial.hpp and the box of ui/tutorial_layer.hpp. It only reads the session. Remake mode only:
// with the settings of Classic nothing is offered or drawn and every event goes to the screens.
#include <cstdint>
#include <functional>
#include <memory>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/tutorial.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tutorial_layer.hpp"

namespace openmoo2::app {

// True for a start by a person that may be asked: no script, no screenshots, nothing opened directly.
[[nodiscard]] bool tutorial_may_offer(const Options& options, bool classic) noexcept;

// What the program knows about the running game; `in_game` false when there is none or it cannot be read.
[[nodiscard]] TutorialFacts tutorial_facts(const Session& session);

// The tutorial beside the running game (#306): the step, its box and mark.
class TutorialGuide {
public:
    // Stores the switch, the step and that the offer was answered; the effective settings show the switch afterwards.
    using Keep = std::function<void(bool on, int step, bool offered)>;

    // All outlive the object. `settings` are the effective ones, `stored` those of the file.
    TutorialGuide(Session& session, ui::ScreenStack& stack, const ComfortSettings& settings,
                  const ComfortSettings& stored, bool may_offer, Keep keep);

    // One step of the screen clock: a switch turned on starts anew, done steps are passed.
    void tick();
    // True when the screens must not get the event.
    [[nodiscard]] bool key(const ui::InputEvent& event);
    [[nodiscard]] bool mouse(const ui::InputEvent& event);
    // Puts the mark and the box over the finished picture.
    void draw(ui::Surface& surface);

    [[nodiscard]] const ui::TutorialLayer& layer() const noexcept { return layer_; }

private:
    // The offer to start, the step's box and mark, and the answer to them.
    [[nodiscard]] bool offering() const noexcept;
    [[nodiscard]] std::optional<ui::TutorialBox> box(render::Size picture);
    [[nodiscard]] std::optional<ui::TutorialMark> mark(TutorialPlace place, render::Size picture) const;
    void mark_on_map(TutorialPlace place) const;
    void rest_credits();
    [[nodiscard]] ui::TutorialKeep keep_free(render::Size picture) const;
    void answer(std::size_t button);
    const TutorialFacts& facts();
    void load_art();

    Session& session_;
    ui::ScreenStack& stack_;
    const ComfortSettings& settings_;
    const ComfortSettings& stored_;
    bool may_offer_;
    Keep keep_;
    ui::TutorialLayer layer_{};
    TutorialRun run_;
    bool on_;
    bool has_art_ = false;
    const ui::Assets* art_of_ = nullptr;
    // The facts are read from the save: once per state.
    TutorialFacts facts_{};
    std::shared_ptr<const save::SaveFile> facts_of_{};
    std::uint16_t facts_viewer_ = 0;
    std::uint16_t home_star_ = 0;
    bool facts_in_game_ = false;
};

}  // namespace openmoo2::app
