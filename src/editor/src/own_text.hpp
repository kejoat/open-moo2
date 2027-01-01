// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Texts that several parts of a campaign share: files written by hand do that, and a map takes the campaign's title
// until it gets one of its own. Whoever changes or removes the text of one part must not touch that of another (#1948).
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/editor/document.hpp"
#include "openmoo2/editor/ids.hpp"

namespace openmoo2::editor {

// "text/en.json" of the main language; "" = the file names none.
[[nodiscard]] std::string words_file_of(const Document& document);
// Whether the word of a member is the name of a text (the game's check knows the same ones). Any other word of the
// file may be the name of a draft, too, and says nothing about it: a kind of station, the id of a place (#2751).
[[nodiscard]] bool names_text(std::string_view member) noexcept;
// The same for a member of this part: "show" names one in a count, and is the kind of a step in a sequence (#2927).
[[nodiscard]] bool names_text(const JsonValue& part, std::string_view member) noexcept;
// How often campaign.json shows this text. A guide shows the second text of its pages without naming it (#2756).
[[nodiscard]] std::size_t uses_of_text(const Document& document, std::string_view name);
// Whether a text of this name stands in the file of any language: a new one would take it, or write over it.
[[nodiscard]] bool has_text(const Document& document, std::string_view name);
// Whether there is a script, also one that campaign.json does not name yet.
[[nodiscard]] bool has_script(const Document& document);
// Takes a text away in every language; something else than a text, a list by a slip, stays where it is (#2752). A
// script may name any text, so with one all of them stay.
void erase_text(const Document& document, std::string_view name, std::vector<Command>& out);

// The text of one part, for whoever writes it. Another part that shares it keeps the old one: `before` gives this part
// a text of its own then, with what it says now in every language.
struct OwnText {
    std::vector<Command> before{};
    Path at{};  // where the words stand
};
// `named` = the member of campaign.json with the name of the text; `wanted` = a new name, "" = made from the old one;
// `taken` = new names that are not in the document yet, the one that is made here goes to them.
[[nodiscard]] OwnText own_text(const Document& document, const Path& named, std::string wanted = {},
                               Ids* taken = nullptr);
// The same for the title of the campaign. A map without a name of its own shares it and goes along; whatever else shows
// that text (a page, the name of a star) keeps it, and the title gets one of its own (#2744).
[[nodiscard]] OwnText title_text(const Document& document, Ids* taken = nullptr);

}  // namespace openmoo2::editor
