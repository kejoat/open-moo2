// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a campaign tells, one thing after the other (#1937, docs/design/campaign.md section 23): boxes with a title,
// somebody who speaks in a room of the game, clips. Rooms, portraits and clips are the player's own data at run time;
// what is not there never stops a campaign: its words come in the usual box. campaign_boxes.cpp makes the words.
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/ui/room_screen.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/titled_box.hpp"

namespace openmoo2::app {

// One thing: lines that are spoken in a room (or in the usual box), or a clip. All texts UTF-8.
struct StoryItem {
    std::string title{};  // of the box
    campaign::Room room{};
    std::vector<ui::SpokenLine> lines{};
    int clip = -1;  // place in campaign::kClipNames; then the rest is empty
};

// Shows them, then does what `then` says; Escape leaves all that is left of them and does the same. Without the
// fonts `then` comes at once, without the pictures of the boxes only what needs one is left out.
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
