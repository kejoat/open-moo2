// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The warning before the rules of a running game change (#1094, Remake only): what goes on, what goes off, that this
// can lead to unforeseen problems, and under which name the game is kept as it is now. It has the look of the Rules
// window it opens over (ui/native_look.hpp).
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/running_rules.hpp"
#include "openmoo2/ui/frame_sides.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// What the window says besides the list.
struct RulesChangeFacts {
    std::string copy{};    // the name of the kept game, e.g. "KEPT3"
    bool several = false;  // several people play at this computer
};

class RulesChangeScreen final : public Screen {
public:
    // Makes the change; the answer is why it did not work (UTF-8), empty = done.
    using Change = std::function<std::string()>;
    // Without `art` (no game data) the screen works but draws nothing.
    RulesChangeScreen(std::shared_ptr<const ConsoleArt> art, std::span<const sim::RuleOptionDef> registry,
                      const sim::RuleChanges& changes, RulesChangeFacts facts, Change change, Language language);
    [[nodiscard]] std::string_view name() const noexcept override { return "rules-change"; }
    Transition handle(const InputEvent& event) override;
    // CHANGE stands where ACCEPT was: the second half of a double click does not press it (#2272).
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override { return 0; }
    void press_lost() override {
        scroller_.let_go();
        buttons_.let_go();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroller_.track().contains(press); }
    void draw(Surface& surface) override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }
    [[nodiscard]] FrameRows frame_rows() const noexcept override { return {.all = true}; }

    // The list: a heading and the names below it.
    struct Line {
        bool heading = false;
        bool on = false;  // the switch goes on
        std::string text{};
    };
    [[nodiscard]] const std::vector<Line>& lines() const noexcept { return lines_; }
    // The paragraphs below the list; the first one is the warning itself.
    [[nodiscard]] std::vector<std::string> warning() const;
    [[nodiscard]] const std::string& problem() const noexcept { return problem_; }  // why nothing was changed

protected:
    void canvas_changed() override;

private:
    Transition change();
    Transition on_key(Key pressed);

    std::shared_ptr<const ConsoleArt> art_;
    RulesChangeFacts facts_;
    Change change_;
    LiveLanguage language_;
    std::vector<Line> lines_{};
    std::string problem_{};
    ListScroller scroller_;
    ButtonRow buttons_;
    FrameSides sides_;
};

inline constexpr std::size_t kRulesChangeLines = 14;   // of the list, at 480 rows
inline constexpr std::int32_t kRulesChangePitch = 13;  // of the lines of the warning
inline constexpr std::int32_t kRulesChangeGap = 5;     // between its paragraphs
inline constexpr std::int32_t kRulesChangeRoom = 134;  // pixels for all of them
inline constexpr std::int32_t kRulesChangeTextWidth = 528;
[[nodiscard]] render::Rect rules_change_button(bool change, std::int32_t rows = kScreenSize.h) noexcept;

}  // namespace openmoo2::ui
