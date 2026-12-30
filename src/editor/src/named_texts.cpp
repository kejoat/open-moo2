// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/named_texts.hpp"

#include <algorithm>
#include <array>
#include <set>
#include <utility>

#include "json_parts.hpp"
#include "openmoo2/campaign/package.hpp"
#include "own_text.hpp"

namespace openmoo2::editor {

using namespace parts;

namespace {

// The members whose word is the name of a text (used_texts() of the game's check knows the same ones).
bool names_text(std::string_view member) noexcept {
    constexpr std::array<std::string_view, 6> kTexts{"title", "summary", "ruler", "text", "name", "needs_text"};
    return std::ranges::find(kTexts, member) != kTexts.end();
}

class Collector {
public:
    explicit Collector(const std::vector<JsonValue>& stations) : stations_(stations) {}

    void walk(const JsonValue& value, Path& at) {
        for (std::size_t i = 0; i < value.items.size(); ++i) {
            at.emplace_back(i);
            walk(value.items[i], at);
            at.pop_back();
        }
        for (const JsonMember& m : value.members) {
            // The people who made the campaign have names, not texts.
            if (at.size() == 2 && m.key == "authors") {
                continue;
            }
            at.emplace_back(m.key);
            if (m.value.is_string() && names_text(m.key)) {
                add(m.value.string, at);
            } else {
                walk(m.value, at);
            }
            at.pop_back();
        }
    }
    std::vector<NamedText> out{};

private:
    void add(const std::string& key, const Path& at) {
        // "ask" for the ruler lets the player type it.
        const auto* member = std::get_if<std::string>(&at.back());
        if (key.empty() || (member != nullptr && *member == "ruler" && key == "ask") || !seen_.insert(key).second) {
            return;
        }
        const auto* list = at.size() > 2 ? std::get_if<std::string>(&at[1]) : nullptr;
        const auto* node = list != nullptr && *list == kStations ? std::get_if<std::size_t>(&at[2]) : nullptr;
        out.push_back(
            {.key = key,
             .named = at,
             .station = node != nullptr && *node < stations_.size() ? text_in(stations_[*node], "id") : std::string{}});
    }
    const std::vector<JsonValue>& stations_;
    std::set<std::string, std::less<>> seen_{};
};

}  // namespace

std::vector<NamedText> named_texts(const Document& document) {
    const JsonValue* file = document.find({std::string{kMain}});
    if (file == nullptr) {
        return {};
    }
    Collector all{list_in(*file, kStations)};
    Path at{std::string{kMain}};
    all.walk(*file, at);
    return std::move(all.out);
}

std::vector<std::string> languages_of(const Document& document) {
    const JsonValue* package = document.find({std::string{kMain}, std::string{"package"}});
    if (package == nullptr) {
        return {};
    }
    std::vector<std::string> out;
    const auto add = [&](const std::string& language) {
        if (!campaign::text_file_name(language).empty() && std::ranges::find(out, language) == out.end()) {
            out.push_back(language);
        }
    };
    add(text_in(*package, "default_language"));
    for (const JsonValue& language : list_in(*package, "languages")) {
        if (language.is_string()) {
            add(language.string);
        }
    }
    return out;
}

std::vector<NamedText> not_translated(const Document& document, const std::vector<NamedText>& texts,
                                      std::string_view language) {
    const JsonValue* words = document.find({words_file_of(document)});
    const JsonValue* other = document.find({campaign::text_file_name(language)});
    std::vector<NamedText> out;
    if (words == nullptr || other == nullptr) {
        return out;
    }
    // A campaign may have thousands of texts, and find() looks at each member.
    std::set<std::string_view> has, there;
    for (const JsonMember& m : words->members) {
        has.insert(m.key);
    }
    for (const JsonMember& m : other->members) {
        there.insert(m.key);
    }
    std::ranges::copy_if(texts, std::back_inserter(out),
                         [&](const NamedText& t) { return has.contains(t.key) && !there.contains(t.key); });
    return out;
}

}  // namespace openmoo2::editor
