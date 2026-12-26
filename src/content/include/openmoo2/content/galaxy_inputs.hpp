// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the galaxy generator reads from the player's own data files (docs/re/galaxy-generator.md, "Data from the
// player's files"): the star name list, the map label font and the nebula pictures. Read at run time, never stored.
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"

namespace openmoo2::content {

// Reads the entries from the data folder; errors name the archive, the entry and what is wrong.
[[nodiscard]] Expected<sim::GalaxyInputs, std::string> load_galaxy_inputs(DataFiles& data);
// Only the star names among them, in the order of the file.
[[nodiscard]] Expected<std::vector<std::string>, std::string> load_star_names(DataFiles& data);

}  // namespace openmoo2::content
