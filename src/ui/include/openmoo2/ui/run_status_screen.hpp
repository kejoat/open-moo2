// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The box shown while turns run one after the other (#294, docs/design/message-log.md): the turn, how far the run
// is and how to stop it, in the look of the original's help box. It stands over the map between two turns; any key or
// click stops the run. Remake only.
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// A box shown while a longer run works step by step.
class RunStatusScreen final : public Screen {
public:
    // `step` runs on the tick after the box was drawn and gives what happens next (the app presses TURN there);
    // `stopped` runs when the player presses a key or clicks.
    using Step = std::function<Transition()>;
    RunStatusScreen(std::shared_ptr<const HelpBoxArt> art, std::string title, std::string text, Step step,
                    std::function<void()> stopped);

    [[nodiscard]] std::string_view name() const noexcept override { return "run-turns"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    [[nodiscard]] bool stops_at_any_press() const override { return true; }
    void draw(Surface& surface) override;
    void pass_unseen() override { drawn_ = true; }  // nobody to show the box to: the run goes on

    [[nodiscard]] const std::string& title() const noexcept { return title_; }
    [[nodiscard]] const std::string& text() const noexcept { return text_; }

private:
    std::shared_ptr<const HelpBoxArt> art_;
    std::string title_;
    std::string text_;
    Step step_;
    std::function<void()> stopped_;
    int ticks_ = 0;
    bool drawn_ = false;
};

}  // namespace openmoo2::ui
