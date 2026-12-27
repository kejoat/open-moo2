// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sentences of campaign/fault_words.hpp as the campaign editor shows them (plain_words.hpp).
#include "openmoo2/editor/plain_words.hpp"

#include "openmoo2/campaign/fault_words.hpp"
#include "openmoo2/editor/ids.hpp"

namespace openmoo2::editor {

using campaign::Fault;

std::string plain_words(const campaign::Problem& problem, bool german) {
    const auto own = [&] { return german && !problem.text_de.empty() ? problem.text_de : problem.text; };
    if (problem.fault == Fault::cannot_open) {
        return own();
    }
    const campaign::Said words = campaign::fault_words(problem.fault, problem.values, problem.station, shown_id);
    if (words.en.empty()) {
        return own() + (german ? " (Dieser Teil wurde nicht mit dem Editor gemacht.)"
                               : " (This part was not made with the editor.)");
    }
    return german ? words.de : words.en;
}

}  // namespace openmoo2::editor
