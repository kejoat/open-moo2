// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The other side of a talk of two humans at one computer (docs/re/hotseat.md "Talks of two humans", #291): the
// ambassador of the human who speaks, what he wants, and the answers of the human who is spoken to.
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/sim/audience_view.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The audience as another human sees it, to answer.
class HumanAnswerScreen final : public Screen {
public:
    // `art.counter_menu` holds the answers, the first one is the yes; without entries the message is only shown and any
    // click or key closes it. `answered` is called once, right before the screen closes, with the number of the entry
    // and the pointer's place; `pointer` is where it is now: the entry under it is lit.
    // With `picker` the entries are a long list over pages ("previous page", "next page" as in the audience): the
    // last one is the cancel, `answered` gets -1 for it and the place in the list otherwise.
    HumanAnswerScreen(sim::AudienceView view, std::shared_ptr<const AudienceArt> art, std::string message,
                      render::Point pointer, HumanAnswer answered, bool picker = false);
    [[nodiscard]] std::string_view name() const noexcept override { return "human-answer"; }
    // A long list has pages.
    [[nodiscard]] std::int64_t shown_page() const override { return static_cast<std::int64_t>(page_); }
    // A system he is asked to give (#2068): the map of the stars and its lines stand under the answers, which move up.
    void show_system(AudienceSystem system);
    [[nodiscard]] const std::optional<AudienceSystem>& system() const noexcept { return state_.system; }
    [[nodiscard]] const sim::AudienceView& view() const noexcept { return view_; }
    // Something of the program that lives as long as this screen (who sits at the computer, #596).
    void hold(std::shared_ptr<void> kept) { held_ = std::move(kept); }
    Transition handle(const InputEvent& event) override;
    // The original's menus have no key.
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return original_letters(key, "", false);
    }
    // A click counts where and when the button is let go, as in the original.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    // The lines of the menu; the mark begins on a refusal (the last line of a list, the second answer).
    [[nodiscard]] MarkFields mark_fields() const override;
    // Without answers it only tells.
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        return entries() > 0 ? std::optional<std::int64_t>{0} : std::nullopt;
    }
    Transition tick() override;
    // Pictures of the room of the player's own (Remake, #1021); null = none.
    void set_own_pictures(std::shared_ptr<const OwnHalls> pictures) { own_.set_pictures(std::move(pictures)); }
    [[nodiscard]] TrueScene true_scene(const SceneFrame& frame) override {
        return audience_scene(own_, frame, *art_, state_);
    }
    void set_scene_hole(std::uint8_t colour) override { own_.set_hole(colour); }
    void draw(Surface& surface) override;
    [[nodiscard]] std::int32_t lit_line() const noexcept { return state_.selected; }
    [[nodiscard]] const AudienceMenuText& answers() const noexcept { return art_->counter_menu; }
    [[nodiscard]] bool framed() const noexcept override { return true; }
    [[nodiscard]] bool fills_height() const noexcept override { return true; }

private:
    Transition close(int entry);
    void select(render::Point at);
    [[nodiscard]] std::optional<std::int32_t> entry_at(render::Point at) const;
    void fill_page();
    [[nodiscard]] std::int32_t entries() const;
    [[nodiscard]] std::int32_t moved_up() const noexcept;
    sim::AudienceView view_;
    std::shared_ptr<const AudienceArt> art_;
    AudienceState state_{};
    OwnScene own_{"answer in the audience"};
    HumanAnswer answered_;
    std::shared_ptr<void> held_{};
    render::Point pointer_{};
    std::int32_t ticks_ = 0;
    bool told_ = false;
    bool picker_ = false;
    std::size_t page_ = 0;
    std::vector<std::int32_t> page_values_{};  // per shown entry: the place in the list, -1 cancel, -2 / -3 pages
};

}  // namespace openmoo2::ui
