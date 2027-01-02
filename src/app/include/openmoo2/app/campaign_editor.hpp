// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The campaign editor in the program (#288, #1638, docs/design/campaign-editor-steps.md; Remake only): opens the guide
// for a new campaign or one the player has made, makes its galaxies as the game will, starts a test game and leads back
// from it. A test keeps nothing (campaign::Saving::never), which a bar over the map says; medals, points and the card
// are shown as a player will see them (Campaign::tried_out).
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/app/options.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {

struct Session;

// The test game that runs: which campaign it is, and the way back to its editor (Session::editor_test).
struct EditorTest {
    std::string campaign{};
    std::function<ui::Transition()> back{};
};

// Opens the guide: with a new campaign, or with the one in `folder`. Error: Classic, no game data, no folder to keep
// campaigns in, or a campaign the guide cannot show; a sentence in the player's language.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_campaign_editor(
    const Options& options, Session& session, const std::optional<std::filesystem::path>& folder = std::nullopt);

// The program is to end: writes what the editor has not saved yet, open or behind a test. Empty = nothing is lost, else
// the question for the player in his language.
[[nodiscard]] std::string save_open_editor(Session& session);

// Whether the running game is a test of the editor: only one that keeps nothing can be one.
[[nodiscard]] bool editor_test_runs(const Session& session);

// A test: the first goal that is still open counts as reached, those that must be before the others; with the last one
// that must be the map is won. False = there is none, or no test runs.
[[nodiscard]] bool reach_goal_of_test(Session& session);

// The bar over the map while a test runs: back to the editor, a goal is reached, ten turns further, the goals. It takes
// clicks on it and four keys with Ctrl (E, G, T, O), and nothing else.
class EditorTestBar {
public:
    static constexpr std::size_t kButtons = 4;
    static constexpr int kTurns = 10;
    // Both outlive the bar.
    EditorTestBar(Session& session, ui::ScreenStack& stack) : session_(session), stack_(stack) {}

    [[nodiscard]] bool visible() const;
    // True when the screens must not get the event; positions in pixels of the picture.
    [[nodiscard]] bool key(const ui::InputEvent& event);
    [[nodiscard]] bool mouse(const ui::InputEvent& event);
    [[nodiscard]] bool covers(render::Point at) const;
    // One step of the screen clock: the campaign behind the test is saved, when that has not worked yet, and whoever
    // leaves the windows before its first map comes back to the editor.
    void tick();
    void press_lost() noexcept {  // the window has lost the focus (#1507)
        held_.reset();
        inside_ = false;
    }
    void draw(ui::Surface& surface);

    // The bar's buttons on a picture of this size, and the little one at the left that folds it.
    [[nodiscard]] static render::Rect button(std::size_t index, render::Size picture) noexcept;
    [[nodiscard]] static render::Rect tab(render::Size picture) noexcept;
    [[nodiscard]] static std::string_view label(std::size_t index, Language language) noexcept;
    [[nodiscard]] bool open() const noexcept { return open_; }

private:
    void press(std::size_t button);
    [[nodiscard]] std::optional<std::size_t> at(render::Point point) const;  // kButtons = the tab

    Session& session_;
    ui::ScreenStack& stack_;
    std::shared_ptr<const ui::MetalArt> art_{};
    std::uint64_t art_of_ = 0;  // ui::Assets::pictures_number()
    std::optional<std::size_t> held_{};
    bool inside_ = false;
    std::uint32_t moves_ = 0;  // ScreenStack::moves() at the last mouse event
    bool open_ = true;
};

}  // namespace openmoo2::app
