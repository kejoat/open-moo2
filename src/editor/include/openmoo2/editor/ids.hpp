// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The names by which the parts of a campaign call each other (#1498). An author never writes them: they are made from
// what is typed, shown with spaces, and renamed everywhere at once.
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/editor/document.hpp"

namespace openmoo2::editor {

enum class IdKind : std::uint8_t {
    station,
    variable,  // these two are known in the whole campaign, the others on one map
    empire,
    place,
    goal,
    design,
    group,  // of ships
    failure,
    trigger,
    guide_step,
    result,  // of a map: an event gives it, a link waits for it
};
using Ids = std::set<std::string, std::less<>>;

// "The envoy is safe!" becomes "the_envoy_is_safe": always a good id, and none of `taken`.
[[nodiscard]] std::string id_from(std::string_view words, const Ids& taken = {});
// The same id for a person: "the envoy is safe".
[[nodiscard]] std::string shown_id(std::string_view id);

// The ids of a kind there are; `station` is the map's, for a station or a variable it does not matter.
[[nodiscard]] Ids ids_of(const Document& document, IdKind kind, std::string_view station = {});

// Gives an id another name wherever it is used, the texts among them ({place:gate}), as one step to undo; `step` = its
// name, "" = made from both. Refused, with
// the reason: an id that is not there, a new one that is taken or none, when the game would find a mistake in the
// campaign that it had not before (a text that another map shows, too), and when a text would say something else but
// for the id. `known`: what the game says about the document as it is; filled here when it is empty, for whoever tries
// one name after the other.
using KnownProblems = std::optional<std::vector<campaign::Problem>>;
[[nodiscard]] Expected<std::monostate, Words> rename_id(Document& document, IdKind kind, std::string_view station,
                                                        std::string_view from, std::string_view to,
                                                        std::string step = {}, KnownProblems* known = nullptr);

}  // namespace openmoo2::editor
