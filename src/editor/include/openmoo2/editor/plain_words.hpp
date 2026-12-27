// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What is wrong with a campaign, in words for somebody who has never seen its file (#1498, docs/design/
// campaign-editor.md section 5), English and German. Whether something is wrong only the game's reader says.
#include <string>

#include "openmoo2/campaign/campaign.hpp"

namespace openmoo2::editor {

// One sentence, without the place (Finding::at has it). A mistake that cannot be made in the editor keeps the sentence
// of the reader, with the hint that the part was written by hand.
[[nodiscard]] std::string plain_words(const campaign::Problem& problem, bool german);

}  // namespace openmoo2::editor
