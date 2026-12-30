// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The importer's own sentences in the language of the screen (issue #292): errors, notes about the English texts,
// damaged files. The importer writes them in English (the tool prints them as they are); a screen asks for the same
// sentence in its language here. A sentence is made from a key and the values in it, so the German text carries the
// same file names and numbers. A key this module does not know gives the English text.
#include <string>
#include <string_view>

#include "openmoo2/content/error.hpp"
#include "openmoo2/content/warnings.hpp"

namespace openmoo2::content {

// The sentence in `language` (English: the text the importer wrote). `inner` sentences follow the plain values as
// further "{n}" values, in their own language.
[[nodiscard]] std::string localized_text(const Message& message, UiLanguage language);

// A damaged data file in plain words: what is wrong with it ("the file ends before the end its table gives").
[[nodiscard]] std::string damage_reason(std::string_view code, UiLanguage language);

// The name of a known edition (EditionProfile::label, English) in a language; any other text comes back as it is.
[[nodiscard]] std::string edition_name(std::string_view label, UiLanguage language);
// The same for a line with little room: without what stands in brackets at its end, or a short name of its own.
[[nodiscard]] std::string short_edition_name(std::string_view label, UiLanguage language);

}  // namespace openmoo2::content
