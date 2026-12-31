// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/named_texts.hpp"

#include <algorithm>
#include <array>
#include <map>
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
        const auto* member = std::get_if<std::string>(&at.back());
        const auto* of = at.size() > 1 ? std::get_if<std::string>(&at[1]) : nullptr;
        // "ask" for the player's ruler lets the player type it.
        constexpr std::size_t kOfPlayer = 3;
        if (key.empty() || (key == "ask" && at.size() == kOfPlayer && of != nullptr && *of == "player" &&
                            member != nullptr && *member == "ruler")) {
            return;
        }
        // campaign.json, nodes, its number, places, the number of the place, name
        constexpr std::size_t kList = 3, kOfPlace = 6;
        const auto* places = at.size() == kOfPlace ? std::get_if<std::string>(&at[kList]) : nullptr;
        const bool star = places != nullptr && *places == "places" && member != nullptr && *member == "name";
        const auto* part = at.size() > kList ? std::get_if<std::string>(&at[kList]) : nullptr;
        const bool guide = part != nullptr && *part == "guide";
        if (const auto [known, fresh] = seen_.emplace(key, out.size()); !fresh) {
            NamedText& first = out[known->second];
            first.star = first.star || star;
            first.guide = first.guide || guide;
            return;
        }
        const auto* list = at.size() > 2 ? of : nullptr;
        const auto* node = list != nullptr && *list == kStations ? std::get_if<std::size_t>(&at[2]) : nullptr;
        out.push_back(
            {.key = key,
             .named = at,
             .station = node != nullptr && *node < stations_.size() ? text_in(stations_[*node], "id") : std::string{},
             .star = star,
             .guide = guide});
    }
    const std::vector<JsonValue>& stations_;
    std::map<std::string, std::size_t, std::less<>> seen_{};  // the number of each in `out`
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
