// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Stories to begin with (#1948, docs/design/campaign-editor.md section 2 A): each is a whole campaign that can be
// played as it is. The author's first map stays in all of them, so the way from one map to a story and back loses it
// never.
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/editor/document.hpp"
#include "openmoo2/editor/plan.hpp"
#include "openmoo2/editor/storage.hpp"

namespace openmoo2::editor {

enum class Story : std::uint8_t {
    one_map,     // and an ending: what the guide makes
    two_maps,    // one after the other
    choice,      // a choice in the middle and two endings
    three_acts,  // three maps with a scene before each
    last_stand,  // one map, and an ending for the defeat, too
};
inline constexpr std::size_t kStories = 5;

// Makes a campaign with a new map that has a goal of this card.
using NewMap = std::function<Expected<Document, std::string>(Card card)>;

// The campaign with this story in place of its own. `first` = the id of the map that stays, "" = none does.
[[nodiscard]] Expected<Document, Words> make_story(Document from, Story story, std::string_view first,
                                                   const NewMap& new_map);

}  // namespace openmoo2::editor
