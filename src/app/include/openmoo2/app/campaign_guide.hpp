// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The guide of a campaign in the running program (docs/design/campaign.md section 20, #532, #529; Remake only): the box
// of the current step, the mark on the place it speaks of, what may react meanwhile, and SKIP STEP, which does the step
// for the player with the same clicks. The author's steps are campaign::Guide; every screen says itself where its parts
// are (ui/guide_places.hpp). Without a campaign, or on a map without a guide, nothing is drawn and no event is taken.
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/campaign/guide.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/guide_places.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tutorial_layer.hpp"

namespace openmoo2::app {

class CampaignGuide {
public:
    // Hands a click or key to the screens as if the player had made it, in pixels of the picture.
    using Act = std::function<void(const ui::InputEvent&)>;

    // All outlive the object. `play_every` (test runs, --guide-play): so many ticks after a box appeared its first
    // button is pressed by itself, 0 = never; `play_choice`: which of several ways it takes. `settings`: the player's
    // keys and comforts as they count now.
    CampaignGuide(Session& session, ui::ScreenStack& stack, const ComfortSettings& settings, Act act,
                  int play_every = 0, int play_choice = 0);

    // One step of the screen clock: ends steps that are done, goes on with a step it does for the player.
    void tick();
    // True when the screens must not get the event.
    [[nodiscard]] bool key(const ui::InputEvent& event);
    // The same; a release beside the place that was pressed is moved off every field.
    [[nodiscard]] bool mouse(ui::InputEvent& event);
    void press_lost() noexcept {  // the window has lost the focus
        layer_.press_lost();
        pressed_ = blocked_ = false;
    }
    // Whether a point lies on a box of the guide, which takes the clicks there.
    [[nodiscard]] bool covers(render::Point at) const;
    // Puts the mark and the box over the finished picture.
    void draw(ui::Surface& surface);

    [[nodiscard]] bool running() const noexcept { return guide_ != nullptr && !ended_; }
    // The map stands still: nothing but the marked place reacts.
    [[nodiscard]] bool locks() const noexcept { return running() && guide_->only_marked; }
    [[nodiscard]] std::size_t step() const noexcept { return index_; }
    [[nodiscard]] const ui::TutorialLayer& layer() const noexcept { return layer_; }

private:
    // What the step wants on the screen on top.
    struct Now {
        enum class Where : std::uint8_t {
            free,     // a window the step says nothing about: everything reacts, no box
            on_way,   // a screen of the step
            go_back,  // a screen the player opened before: its way back is marked
        };
        Where where = Where::free;
        const campaign::GuidePlace* place = nullptr;
        std::vector<ui::GuideAnswer> answers{};  // one per button; in pixels of the picture
        bool anywhere = false;                   // a click anywhere goes on
        bool players_choice = false;             // GuideAnswer::players_choice
        std::vector<render::Rect> keep{};
        std::vector<render::Rect> rather{};  // free as long as there is another place for the box
        std::optional<render::Rect> inside{};
        [[nodiscard]] bool marked() const noexcept { return !answers.empty(); }
    };

    void follow_campaign();
    [[nodiscard]] const campaign::GuideStep* current() const noexcept;
    [[nodiscard]] bool last_page() const noexcept;
    [[nodiscard]] bool only_reads() const noexcept;
    [[nodiscard]] Now look();
    static void frame_together(const ui::Screen& screen, std::vector<ui::GuideAnswer>& answers);
    [[nodiscard]] ui::GuideAnswer ask(const campaign::GuidePlace& place, campaign::GuideButton button);
    [[nodiscard]] bool may_react(const Now& now, render::Point at);
    [[nodiscard]] bool shut(const Now& now) const;                    // only the marked place reacts now
    [[nodiscard]] bool always_open(const ui::InputEvent& key) const;  // help and settings, whatever key they have
    [[nodiscard]] bool ships_gone(const campaign::GuideStep& step);
    void cannot_go_on();
    // The game as it is now, between two turns; null when it cannot be read.
    [[nodiscard]] const sim::TurnState* game();
    [[nodiscard]] std::vector<std::uint16_t> ships_of(const std::string& group);
    [[nodiscard]] int star_of(const std::string& place) const;
    [[nodiscard]] int planet_of(const std::string& place, int orbit);
    [[nodiscard]] bool done(const campaign::GuideStep& step);
    [[nodiscard]] bool passed_by(const campaign::GuideStep& step) const;
    [[nodiscard]] bool beaten(const std::string& group);
    [[nodiscard]] bool moved();
    void next_step();
    [[nodiscard]] bool map_looks() const;  // the map shows a place first: no box, and input only ends it
    void tick_look();
    void end_look();
    void press(std::size_t button);
    void do_step();  // one click of a step the guide does
    void click(render::Point at);
    [[nodiscard]] std::optional<ui::TutorialBox> box(const Now& now, render::Size picture);
    void point_on_map(const Now& now);
    void load_art();
    void leave();
    void end_here();
    void ask_to_leave(const std::string& text);

    Session& session_;
    ui::ScreenStack& stack_;
    const ComfortSettings& settings_;
    Act act_;
    int play_every_;
    int play_choice_;
    ui::TutorialLayer layer_{};
    std::uint64_t art_of_ = 0;  // ui::Assets::pictures_number()
    bool has_art_ = false;
    std::shared_ptr<const ui::MetalArt> metal_{};  // measures a page's text

    // The campaign whose guide runs, and where it is.
    std::shared_ptr<const campaign::Package> package_{};
    const campaign::Map* map_ = nullptr;
    const campaign::Guide* guide_ = nullptr;
    campaign::Level level_ = campaign::Level::easy;
    std::int64_t attempt_ = 0;
    bool ended_ = false;
    std::size_t index_ = 0;
    std::size_t page_ = 0;
    // A page filled with names may need more than one box (#2001): the piece shown, how many there are, and of what.
    std::size_t part_ = 0;
    std::size_t parts_ = 1;
    std::string split_of_{};
    std::shared_ptr<const ui::MetalArt> split_by_{};  // measured with these letters
    std::vector<std::string> pieces_{};
    bool read_ = false;                            // NEXT was pressed on the last page
    bool chosen_ = false;                          // a marked button was clicked (GuideEnd::chosen)
    bool seen_ = false;                            // the screen of GuideEnd::left was open during the step
    std::optional<std::array<int, 3>> started_{};  // the ship whose turn it was in a battle, and its cell
    // The look at a place before the step (GuideStep::look_at).
    enum class Look : std::uint8_t { waits, runs, over };
    Look map_look_ = Look::waits;
    int on_map_ = 0;           // ticks the map has been the top screen: what opens with it comes first
    int map_alone_ = 0;        // the same, through all steps
    bool doing_ = false;       // the guide does the step
    int wait_ = 0;             // ticks until its next click
    int clicks_ = 0;           // it has made for this step
    int shown_for_ = 0;        // ticks since the box changed (play_every_)
    std::uint32_t moves_ = 0;  // ScreenStack::moves() at the last mouse event
    bool pressed_ = false;     // the left button went down where it may
    bool blocked_ = false;     // it went down where nothing reacts: so does its release
    bool tell_goals_ = false;  // the guide is over and the map goes on: its goals come over the map
    bool pointed_ = false;     // the map marks a star or fleet for the guide
    bool gave_up_ = false;     // the player has heard that this step cannot be done any more
    std::int64_t ticks_ = 0;   // since the program started
    std::string told_{};       // the text the log told last
    // The game is read once per state.
    std::unique_ptr<sim::TurnState> state_{};
    std::shared_ptr<const save::SaveFile> state_of_{};
};

}  // namespace openmoo2::app
