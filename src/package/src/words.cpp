// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Files of words (words.hpp).
#include "openmoo2/package/words.hpp"

#include <format>
#include <utility>

#include "openmoo2/core/json.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/package/fields.hpp"
#include "openmoo2/package/names.hpp"

namespace openmoo2::package {

void Words::read(std::string_view language, std::string_view json, std::string_view file,
                 std::vector<Problem>& problems) {
    const Fields fields(file, problems);
    const JsonParseResult parsed = parse_json(json);
    const JsonValue* all = fields.object_of(parsed);
    if (all == nullptr) {
        return;
    }
    if (all->members.size() > kMostWords) {
        fields.mistake(0, std::format("{} texts, at most {} are allowed", all->members.size(), kMostWords),
                       std::format("{} Texte, erlaubt sind höchstens {}", all->members.size(), kMostWords));
        return;
    }
    List list;
    bool good = true;
    for (const auto& [word, value] : all->members) {
        constexpr std::size_t kShown = 60;
        const std::string shown = log::untrusted(word, kShown);
        if (!is_text_key(word)) {
            fields.mistake(value.line,
                           std::format("the name \"{}\" must have small letters, digits, _ and dots only", shown),
                           std::format("der Name \"{}\" darf nur Kleinbuchstaben, Ziffern, _ und Punkte haben", shown));
            good = false;
        } else if (!value.is_string() || utf8_length(value.string) > kLongestWords) {
            fields.mistake(value.line,
                           std::format("\"{}\" must be a text of at most {} characters", shown, kLongestWords),
                           std::format("\"{}\" muss ein Text mit höchstens {} Zeichen sein", shown, kLongestWords));
            good = false;
        } else if (const auto sign = hidden_sign(value.string, true)) {
            fields.mistake(value.line, std::format("\"{}\" has a sign that cannot be seen ({})", shown, *sign),
                           std::format("\"{}\" enthält ein unsichtbares Zeichen ({})", shown, *sign));
            good = false;
        } else {
            list.emplace(word, value.string);
        }
    }
    if (good) {
        languages_[std::string{language}] = std::move(list);
    }
}

void Words::each(std::string_view language, const std::function<void(const std::string&, std::string&)>& look) {
    if (const auto list = languages_.find(language); list != languages_.end()) {
        for (auto& [name, text] : list->second) {
            look(name, text);
        }
    }
}

bool Words::has(std::string_view name, std::string_view language) const {
    const auto list = languages_.find(language);
    return list != languages_.end() && list->second.contains(name);
}

std::string Words::find(std::string_view name, std::string_view language, std::string_view default_language) const {
    for (const std::string_view l : {language, default_language}) {
        if (const auto list = languages_.find(l); list != languages_.end()) {
            if (const auto text = list->second.find(name); text != list->second.end()) {
                return text->second;
            }
        }
    }
    return std::string{name};
}

}  // namespace openmoo2::package
