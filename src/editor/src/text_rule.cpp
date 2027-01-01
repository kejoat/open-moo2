// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "text_rule.hpp"

#include <format>
#include <map>
#include <string_view>
#include <vector>

#include "json_parts.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/named_texts.hpp"
#include "own_text.hpp"

namespace openmoo2::editor {
namespace {

using namespace parts;

// Which texts campaign.json names: `any` = by a member that names one, `shown` = those the player reads, `whole` =
// those of the campaign itself and not of a station.
struct Names {
    std::set<std::string, std::less<>> any{}, shown{}, whole{};
};
void collect(const JsonValue& v, std::set<std::string, std::less<>>& out) {
    for (const JsonValue& item : v.items) {
        collect(item, out);
    }
    for (const JsonMember& m : v.members) {
        if (!m.value.is_string()) {
            collect(m.value, out);
        } else if (names_text(v, m.key)) {
            out.insert(m.value.string);
        }
    }
}
Names names_in(const Document& document) {
    Names out;
    if (const JsonValue* file = document.find({std::string{kMain}})) {
        collect(*file, out.any);
        for (const JsonMember& m : file->members) {
            if (m.key != kStations) {
                collect(m.value, out.whole);
            }
        }
    }
    for (NamedText& text : named_texts(document)) {
        if (text.guide) {  // its second text belongs to it, and no part names that one
            const std::string light = text.key + std::string{campaign::kLightText};
            out.any.insert(light);
            out.shown.insert(light);
        }
        out.shown.insert(std::move(text.key));
    }
    return out;
}

// Whether the words are the old ones with nothing else but the new names of what was renamed; which of them count
// depends on where the text is shown, so any part of the list will do.
bool only_renamed(const std::string& old, const std::string& now,
                  const std::vector<std::pair<std::string, std::string>>& renamed) {
    for (std::size_t which = 1; which < (std::size_t{1} << renamed.size()); ++which) {
        std::string said = old;
        for (std::size_t i = 0; i < renamed.size(); ++i) {
            const auto& [from, to] = renamed[i];
            for (std::size_t at = (which >> i) % 2 != 0 ? said.find(from) : std::string::npos; at != std::string::npos;
                 at = said.find(from, at + to.size())) {
                said.replace(at, from.size(), to);
            }
        }
        if (said == now) {
            return true;
        }
    }
    return false;
}

}  // namespace

Words words_of_loss(const TextName& lost) {
    const auto& [file, text] = lost;
    constexpr std::size_t kLetters = 60;  // in a file by hand the name may be anything
    const std::string name = text.empty() ? file : std::format("\"{}\" ({})", shortened(text, kLetters), file);
    OPENMOO2_LOG_ERROR("editor", "a step is not done, it would take a text: {}", log::untrusted(name));
    return {std::format("Nothing was changed: this text would have been lost: {}", name),
            std::format("Es wurde nichts geändert: Dieser Text wäre verloren gegangen: {}", name)};
}

std::optional<TextName> lost_text(const Document& before, const Document& after, const Meant& meant) {
    const Names was = names_in(before), is = names_in(after);
    // A script may show any text, so none goes with a part.
    const bool parts_take = !has_script(before) && !has_script(after);
    for (const std::string& file : before.file_names()) {
        if (!file.starts_with("text/")) {
            continue;
        }
        const JsonValue& old = *before.find({file});
        const JsonValue* now = after.find({file});
        if (!old.is_object()) {  // no list of texts, by a slip: whatever it is, it is somebody's
            if (now == nullptr || !same_json(old, *now)) {
                return TextName{file, std::string{}};
            }
            continue;
        }
        std::map<std::string_view, const JsonValue*> there;  // there can be thousands
        if (now != nullptr) {
            for (const JsonMember& m : now->members) {
                there.emplace(m.key, &m.value);
            }
        }
        for (const JsonMember& m : old.members) {
            if (m.value.is_string() && trimmed(m.value.string).empty()) {
                continue;  // nothing was said here
            }
            const auto found = there.find(m.key);
            const JsonValue* words = found != there.end() ? found->second : nullptr;
            if (words != nullptr && same_json(m.value, *words)) {
                if (is.shown.contains(m.key) && !was.shown.contains(m.key) && !was.any.contains(m.key)) {
                    return TextName{file, m.key};  // it would speak for something it was not written for
                }
                continue;
            }
            if (!m.value.is_string()) {
                return TextName{file, m.key};  // no step is meant for it, also not one that takes its part out
            }
            const bool only_names =
                words != nullptr && words->is_string() && only_renamed(m.value.string, words->string, meant.renamed);
            const bool of_author = meant.words.contains({file, m.key});
            const bool with_part = words == nullptr && parts_take && was.any.contains(m.key) && !is.any.contains(m.key);
            const bool of_story = meant.story && was.any.contains(m.key) && !was.whole.contains(m.key);
            if (!only_names && !of_author && !with_part && !of_story) {
                return TextName{file, m.key};
            }
        }
    }
    return std::nullopt;
}

}  // namespace openmoo2::editor
