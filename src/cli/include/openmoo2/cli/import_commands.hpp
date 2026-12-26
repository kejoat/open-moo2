// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// `openmoo2-tool import detect|run|verify` (issue #30): find the player's own game, recognise the edition, copy the
// data files into the OpenMOO2 data folder and verify them. Documented in docs/tools/import.md.
#include <vector>

#include "openmoo2/cli/tool.hpp"
#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/source.hpp"

namespace openmoo2::cli {

// `import run` without --source: imports the first of the found installations that can be used. The next one gets its
// turn when this one is no game, damaged, or has a file that cannot be read (#1336); the others also supply texts.
// Any other failure ends it, above all one while files are written (a full disk). `options` holds everything but the
// source. Throws ImportError; with no usable installation the error of the last one. `found` must not be empty.
struct FoundImport {
    content::ImportResult result{};
    content::Candidate from{};
};
[[nodiscard]] FoundImport import_first_usable(const std::vector<content::Candidate>& found,
                                              const content::ImportOptions& options,
                                              const content::EditionTable& table);

void register_import_commands(Tool& tool);

}  // namespace openmoo2::cli
