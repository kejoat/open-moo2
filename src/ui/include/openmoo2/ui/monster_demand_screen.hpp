// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The dialog of a monster that arrives at a colony of the human and asks for money (issue #262,
// docs/re/turn-sequence.md section 9 "The monster that asks for money"): its picture, a small map of the galaxy and
// what it says. ACCEPT asks for the star it shall go to, a click on the map answers; CANCEL or Escape sends it to the
// attack at any time.
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/list_map_box.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/running_frames.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

inline constexpr render::Rect kMonsterDemandMapBox{302, 156, 148, 94};
inline constexpr std::array<render::Rect, 2> kMonsterDemandButtons{{{186, 313, 70, 22}, {381, 313, 70, 22}}};

// The pictures of the monster's demand.
struct MonsterDemandArt {
    std::shared_ptr<RunningFrames> running = std::make_shared<RunningFrames>();     // shared by every window
    std::shared_ptr<const render::Sprite> frame{};                                  // 640 x 480, over the galaxy map
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, 2> buttons{};  // refuse, pay: up / pressed
    ListMapArt stars{};
    std::shared_ptr<const NoticeBoxArt> notice{};
    std::shared_ptr<const render::FontSet> fonts{};
};
// Loads them.
[[nodiscard]] Expected<std::shared_ptr<const MonsterDemandArt>, std::string> load_monster_demand_art(
    Assets& assets,
    bool new_colours = false);  // the game has more than eight empires

// A monster asks to be paid: refuse or pay, then perhaps pick a star.
class MonsterDemandScreen final : public Screen {
public:
    enum class State : std::uint8_t { demand, choose_star, no_money };
    struct Model {
        // What the monster says in each state, and the notice after a click on the star where it is.
        std::array<std::string, 3> texts{};
        std::string same_star{};
        bool can_pay = false;
        std::size_t star = 0;         // where the monster is
        sim::ColoniesListView map{};  // only its stars and its scale are used
        // The original prints in the style the panel of the galaxy map was written in last.
        std::function<render::TextStyle()> text_style{};
        std::function<void(int star)> answer{};  // called once: the star the monster goes to, -1 = it attacks
    };
    MonsterDemandScreen(std::shared_ptr<const MonsterDemandArt> art, Model model);

    [[nodiscard]] std::string_view name() const noexcept override { return "monster-demand"; }
    // What the monster says now.
    [[nodiscard]] std::int64_t shown_page() const override { return static_cast<std::int64_t>(state_); }
    [[nodiscard]] const Model& model() const noexcept { return model_; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    Transition handle(const InputEvent& event) override;
    // The keys of its two buttons.
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override { return original_letters(key, "y"); }
    // The two buttons with their pressed pictures; a star counts where the button is let go.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    // The buttons that do something now, and the stars once one is to be chosen. The mark begins on the refusal, then
    // on the first star the monster can go to.
    [[nodiscard]] MarkFields mark_fields() const override;
    // To pay or not, then where the monster shall go.
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        return state_ == State::no_money ? std::nullopt
                                         : std::optional<std::int64_t>{static_cast<std::int64_t>(state_)};
    }
    void draw(Surface& surface) override;
    [[nodiscard]] State state() const noexcept { return state_; }

private:
    [[nodiscard]] std::optional<std::size_t> star_at(render::Point at) const;
    Transition close(int star);
    void redraw();
    std::shared_ptr<const MonsterDemandArt> art_;
    Model model_;
    State state_ = State::demand;
    std::optional<std::size_t> hovered_{};
    // The original draws the stars anew only when the state or the named star changes. Every star drawn moves its
    // picture on by one frame until the last one, and the pictures stay loaded (RunningFrames::map_stars): only the
    // first stars of the first dialog of a session are in other frames.
    std::vector<std::uint8_t> star_frames_{};
};

}  // namespace openmoo2::ui
