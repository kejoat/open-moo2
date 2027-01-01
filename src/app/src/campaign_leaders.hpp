// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Remake's choice of leaders and ships before a campaign map (#2524, #2525).
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/campaign/bag.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/field_mark.hpp"

namespace openmoo2::ui {
struct LeadersTexts;
}

namespace openmoo2::app {
struct Session;
struct NewGameSet;

// The leaders of one attempt, with a private copy of the records for the preview.
class LeaderBox final : public ui::Screen {
public:
    LeaderBox(const Session& session, std::shared_ptr<const ui::NoticeBoxArt> art,
              std::shared_ptr<const render::FontSet> fonts, const ui::LeadersTexts& texts,
              campaign::LeaderChoice choice, sim::EconomyState state, int who, ui::BoxPlace place,
              std::function<ui::Transition(std::vector<int>)> accept, std::function<ui::Transition()> leave,
              const std::vector<std::string>& hulls = {},                // the names of the hull classes
              const campaign::TakenBehind& later = {true, true, true});  // what a later map can take
    [[nodiscard]] std::string_view name() const noexcept override { return "campaign-leaders"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool renews_map() const noexcept override { return true; }
    [[nodiscard]] std::int64_t shown_page() const override { return static_cast<std::int64_t>(page_); }
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override { return shown_page(); }

    void pointer_left() override { pointer_.reset(); }
    void first_look(render::Point pointer) override { pointer_ = pointer; }
    [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override;
    ui::Transition handle(const ui::InputEvent& e) override;
    ui::Transition tick() override;
    void draw(ui::Surface& surface) override;
    // What becomes of those who are not marked: one line.
    [[nodiscard]] std::string about_others() const;
    [[nodiscard]] const std::vector<ui::ChoicePage>& pages() const noexcept { return pages_; }
    [[nodiscard]] const ui::NoticeLayout& layout() const noexcept { return box_; }

private:
    struct Card {
        std::string title, skills;
    };
    std::string say(std::string_view en, std::string_view de) const;
    // The lines above the list: the numbers, what happens to the others, an empty one.
    int header() const { return choice_.ships.empty() ? 3 : 4; }
    int left() const;
    int top() const;
    // "Back", Start and "Next" in the last line; none for a page that is not there.
    std::optional<render::Rect> button(int i) const;
    std::optional<render::Rect> close_field() const;
    // The lines of a leader or ship on the page that is shown.
    std::optional<render::Rect> row_field(std::size_t row) const;
    ui::Transition click(render::Point at);
    // A famous leader can lower everyone's upkeep.
    void refresh();
    void reveal();
    void turn(bool forward);
    void toggle();

    const Session& session_;
    campaign::TakenBehind later_{};
    std::int32_t rest_ = ui::kMarkRestTicks;  // ticks in which no click counts: the page has just come
    std::shared_ptr<const ui::NoticeBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
    campaign::LeaderChoice choice_;
    sim::EconomyState state_;
    std::shared_ptr<const NewGameSet> rules_;
    int who_;
    std::string unit_;
    std::function<ui::Transition(std::vector<int>)> accept_;
    std::function<ui::Transition()> leave_;
    int pitch_ = 0;
    ui::BoxPlace place_ = ui::BoxPlace::screen;
    int lines_ = 0;  // of the box: as many as its longest page has needed so far
    ui::NoticeLayout box_{};
    std::vector<Card> cards_;
    std::vector<ui::ChoicePage> pages_;
    std::size_t page_ = 0, focus_ = 0;
    std::optional<render::Point> pointer_{};
    bool blocked_ = false;
};

// A null screen when there is nothing to decide. The new game is only read.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> choose_leaders(
    const Session& session, const save::SaveFile& game, const sim::Mission& mission, const campaign::Bag& bag,
    const campaign::Map& map, campaign::Level level, const campaign::ResearchLimits& limits,
    const campaign::TakenBehind& later, ui::BoxPlace place, std::function<ui::Transition(std::vector<int>)> accept,
    std::function<ui::Transition()> leave);

}  // namespace openmoo2::app
