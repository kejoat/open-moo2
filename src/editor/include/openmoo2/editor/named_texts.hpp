// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Every text a campaign names, with the place in campaign.json that names it (#2491). The game's reader knows only the
// name of a text that is missing; an author wants to be led to where it is shown.
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/editor/document.hpp"

namespace openmoo2::editor {

struct NamedText {
    std::string key{};      // its name in the files of the languages
    Path named{};           // the member of campaign.json with that name
    std::string station{};  // the station it lies in, "" = it belongs to the campaign or to a scene
    bool star = false;      // here or somewhere else it is the name of a star, which has little room
    bool guide = false;     // here or somewhere else a guide shows it, which may have a second text for it
};
// In the order of the file, each name once, at its first place. A script may show more texts than these.
[[nodiscard]] std::vector<NamedText> named_texts(const Document& document);

// The languages the campaign offers, its main one first.
[[nodiscard]] std::vector<std::string> languages_of(const Document& document);
// The texts that the main language has and this one lacks; empty as well when there is no file of this language.
[[nodiscard]] std::vector<NamedText> not_translated(const Document& document, const std::vector<NamedText>& texts,
                                                    std::string_view language);

}  // namespace openmoo2::editor
