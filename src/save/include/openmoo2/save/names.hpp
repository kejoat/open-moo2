// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where the names of a game stand in its save (#2149, docs/design/data-language.md "Names in a game"): the title,
// stars, rulers, races, designs, ships (also those an order of this turn has taken off the map) and leaders.
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/design_spec.hpp"

namespace openmoo2::save {

// Gives back a name in other signs, as many bytes as it got.
using NameChange = std::function<std::string(std::string_view)>;

// Puts every name of the game through `change`. No other byte changes, not even those behind the end of a name.
void change_names(SaveFile& save, const NameChange& change);

// The same for the design of an order, which has the name of the design in its first bytes.
void change_design_name(sim::DesignRecordBytes& record, const NameChange& change);

// The names of all leaders, whoever they work for. A leader keeps the record and the name after a death, too.
[[nodiscard]] std::vector<std::string> leader_names(const SaveFile& save);

}  // namespace openmoo2::save
