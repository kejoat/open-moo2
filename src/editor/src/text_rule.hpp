// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The rule that keeps the texts of an author (#2738, docs/design/campaign-editor-steps.md section 3.17): what somebody
// has written stays, in every language and wherever the player reads it, until its author changes or removes it. Work
// tries every step on a copy first and asks here; a step that would take a text with it is not done. So a mistake in
// one of the many ways to change a campaign costs a refusal and no text.
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/editor/document.hpp"

namespace openmoo2::editor {

// The file and the name of a text: "text/de.json", "title".
using TextName = std::pair<std::string, std::string>;

// What a step is meant to do with texts that are there.
struct Meant {
    std::set<TextName> words{};  // these get other words or go: the author types in them or has said so
    bool story = false;          // the stations of a ready-made story take the place of all others
    // An id has got another name: what stands for it in the texts, and what then ("{place:gate}", "{place:door}").
    std::vector<std::pair<std::string, std::string>> renamed{};
};

// The first text the way from one state to the other would take; none = the rule is kept. A text may
// - get other words or go when it is `meant`, but only when it is a text: what somebody has put there by a slip stays,
// - go together with the last part of the campaign that showed it,
// - name the same thing by its new id.
// And a part that is new, or shows another text than before, must not find words in any language that were there for
// something else.
[[nodiscard]] std::optional<TextName> lost_text(const Document& before, const Document& after, const Meant& meant);
// The refusal of such a step, for the author; it is noted in the log, too, for the step was made wrong.
[[nodiscard]] Words words_of_loss(const TextName& lost);

}  // namespace openmoo2::editor
