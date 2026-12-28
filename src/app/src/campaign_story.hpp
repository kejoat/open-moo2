// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a campaign tells, one thing after the other (#1937, docs/design/campaign.md section 23): boxes with a title,
// somebody who speaks in a room of the game, clips. Rooms, portraits and clips are the player's own data at run time;
// what is not there never stops a campaign: its words come in the usual box. campaign_boxes.cpp makes the words.
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/room_screen.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/titled_box.hpp"

namespace openmoo2::app {

// What the player is asked at the end of a talk (#2101), in the usual box, over the room when there is one. All texts
// UTF-8. `choose` and `leave` go on as every window of a story does.
struct StoryQuestion {
    std::string text{};  // the words it answers to
    std::vector<ui::ChoiceOption> options{};
    std::function<ui::Transition(std::size_t option)> choose{};
    std::function<ui::Transition()> leave{};  // Escape or CLOSE at the question; empty = only an answer goes on
    std::size_t by_itself = 0;                // the option that counts when no window can be shown
};

// One thing: lines that are spoken in a room (or in the usual box), a question behind them, or a clip. All texts
// UTF-8.
struct StoryItem {
    std::string title{};  // of the box
    campaign::Room room{};
    std::vector<ui::SpokenLine> lines{};
    int clip = -1;                               // place in campaign::kClipNames; then the rest is empty
    std::shared_ptr<const StoryQuestion> ask{};  // only the last thing of a story asks something
    bool there = false;                          // the talk goes on in the room that is shown already
};

// Shows them, then does what `then` says; Escape leaves all that is left of them and does the same, but it stops at a
// question, whose answer goes its own way. Without the fonts nothing can be shown: `then` comes at once, or the answer
// `by_itself`. Without the pictures of the boxes the words stand in a plain one.
[[nodiscard]] ui::Transition show_story(Session& session, std::vector<StoryItem> items,
                                        std::function<ui::Transition()> then, ui::BoxPlace place = ui::BoxPlace::map);

// The file of the player's data behind a clip, and whether it is one of the small ones, which the game shows in a
// frame.
struct ClipFile {
    std::string_view file{};
    bool small = false;
};
[[nodiscard]] ClipFile clip_file(std::size_t clip) noexcept;

}  // namespace openmoo2::app
