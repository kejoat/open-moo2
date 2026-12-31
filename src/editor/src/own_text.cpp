// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "own_text.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "json_parts.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/package.hpp"

namespace openmoo2::editor {

using namespace parts;

namespace {

std::size_t count_text(const JsonValue& v, std::string_view text) {
    std::size_t out = v.is_string() && v.string == text ? std::size_t{1} : std::size_t{0};
    for (const JsonValue& item : v.items) {
        out += count_text(item, text);
    }
    for (const JsonMember& m : v.members) {
        out += !names_id(m.key) ? count_text(m.value, text) : std::size_t{0};
    }
    return out;
}

}  // namespace

bool names_id(std::string_view member) noexcept {
    constexpr std::array<std::string_view, 17> kIds{"id",       "to",     "on",      "start",   "from",  "place",
                                                    "who",      "whom",   "goal",    "look_at", "group", "design",
                                                    "variable", "map_of", "outcome", "event",   "scene"};
    return std::ranges::find(kIds, member) != kIds.end();
}

std::string words_file_of(const Document& document) {
    const JsonValue* package = document.find({std::string{kMain}, std::string{"package"}});
    return package != nullptr ? campaign::text_file_name(text_in(*package, "default_language")) : std::string{};
}

std::size_t uses_of_text(const Document& document, std::string_view name) {
    const JsonValue* file = document.find({std::string{kMain}});
    return file != nullptr ? count_text(*file, name) : std::size_t{0};
}

bool has_text(const Document& document, std::string_view name) {
    return std::ranges::any_of(document.file_names(), [&](const std::string& file) {
        return file.starts_with("text/") && document.find({file, std::string{name}}) != nullptr;
    });
}

void erase_text(const Document& document, std::string_view name, std::vector<Command>& out) {
    if (document.find({std::string{kMain}, std::string{"script"}}) != nullptr) {
        return;
    }
    for (const std::string& file : document.file_names()) {
        if (Path at{file, std::string{name}}; file.starts_with("text/") && document.find(at) != nullptr) {
            out.push_back(erase_value(std::move(at)));
        }
    }
}

OwnText own_text(const Document& document, const Path& named, std::string wanted, Ids* taken) {
    const std::string words = words_file_of(document);
    if (named.empty() || words.empty() || document.find({words}) == nullptr) {
        return {};
    }
    const JsonValue* now = document.find(named);
    const std::string old = now != nullptr && now->is_string() ? now->string : std::string{};
    if (!old.empty() && uses_of_text(document, old) == 1) {
        return {.at = {words, old}};
    }
    const std::string base = !wanted.empty() ? std::move(wanted) : old.empty() ? std::string{"text"} : old;
    std::string name = base;
    // Another language may have one that the main language lacks: it belongs to somebody else.
    for (int n = 2;
         has_text(document, name) || uses_of_text(document, name) != 0 || (taken != nullptr && taken->contains(name));
         ++n) {
        const std::string end = std::format(".{}", n);
        name = base.substr(0, campaign::kMaxKeyLength - end.size());
        if (name.ends_with('.')) {  // two dots in a row are no name
            name.pop_back();
        }
        name += end;
    }
    if (taken != nullptr) {
        taken->insert(name);
    }
    OwnText out{.before = {set_value(named, text_value(name))}, .at = {words, name}};
    for (const std::string& file : document.file_names()) {
        const JsonValue* said = file.starts_with("text/") && !old.empty() ? document.find({file, old}) : nullptr;
        if (said != nullptr) {
            out.before.push_back(set_value({file, name}, *said));
        }
    }
    return out;
}

}  // namespace openmoo2::editor
