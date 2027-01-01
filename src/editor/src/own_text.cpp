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
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/campaign/texts.hpp"

namespace openmoo2::editor {

using namespace parts;

namespace {

// `first`: the text whose second one is meant, when there may be one; only a guide shows it.
std::size_t count_text(const JsonValue& v, std::string_view text, std::string_view first, bool guide) {
    std::size_t out = 0;
    for (const JsonValue& item : v.items) {
        out += count_text(item, text, first, guide);
    }
    for (const JsonMember& m : v.members) {
        if (m.value.is_string()) {
            const bool shows = m.value.string == text || (guide && !first.empty() && m.value.string == first);
            out += shows && names_text(v, m.key) ? std::size_t{1} : std::size_t{0};
        } else {
            out += count_text(m.value, text, first, guide || m.key == "guide");
        }
    }
    return out;
}

}  // namespace

bool names_text(std::string_view member) noexcept {
    constexpr std::array<std::string_view, 6> kTexts{"title", "summary", "ruler", "text", "name", "needs_text"};
    return std::ranges::find(kTexts, member) != kTexts.end();
}

bool names_text(const JsonValue& part, std::string_view member) noexcept {
    return names_text(member) || (member == "show" && part.find("type") != nullptr);
}

std::string words_file_of(const Document& document) {
    const JsonValue* package = document.find({std::string{kMain}, std::string{"package"}});
    return package != nullptr ? campaign::text_file_name(text_in(*package, "default_language")) : std::string{};
}

std::size_t uses_of_text(const Document& document, std::string_view name) {
    const JsonValue* file = document.find({std::string{kMain}});
    const bool second = name.ends_with(campaign::kLightText) && has_text(document, name);
    const std::string_view first =
        second ? name.substr(0, name.size() - campaign::kLightText.size()) : std::string_view{};
    return file != nullptr ? count_text(*file, name, first, false) : std::size_t{0};
}

bool has_text(const Document& document, std::string_view name) {
    return std::ranges::any_of(document.file_names(), [&](const std::string& file) {
        return file.starts_with("text/") && document.find({file, std::string{name}}) != nullptr;
    });
}

bool has_script(const Document& document) {
    return document.find({std::string{campaign::kScriptFile}}) != nullptr ||
           document.find({std::string{kMain}, std::string{"script"}}) != nullptr;
}

void erase_text(const Document& document, std::string_view name, std::vector<Command>& out) {
    if (has_script(document)) {
        return;
    }
    for (const std::string& file : document.file_names()) {
        Path at{file, std::string{name}};
        if (const JsonValue* words = file.starts_with("text/") ? document.find(at) : nullptr;
            words != nullptr && words->is_string()) {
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
    // A page of a guide may have a second text beside its own, which has to go along (#2743).
    constexpr std::size_t kPart = 3;
    const auto* part = named.size() > kPart ? std::get_if<std::string>(&named[kPart]) : nullptr;
    const bool guide = part != nullptr && *part == "guide";
    const std::string light{guide ? campaign::kLightText : std::string_view{}};
    // Another language may have one that the main language lacks: it belongs to somebody else.
    for (int n = 2; has_text(document, name) || uses_of_text(document, name) != 0 ||
                    (taken != nullptr && taken->contains(name)) || (guide && has_text(document, name + light));
         ++n) {
        const std::string end = std::format(".{}", n);
        name = base.substr(0, campaign::kMaxKeyLength - end.size() - light.size());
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
        const JsonValue* second =
            guide && file.starts_with("text/") && !old.empty() ? document.find({file, old + light}) : nullptr;
        if (second != nullptr) {
            out.before.push_back(set_value({file, name + light}, *second));
        }
    }
    return out;
}

OwnText title_text(const Document& document, Ids* taken) {
    const Path named{std::string{kMain}, std::string{"package"}, std::string{"title"}};
    const std::string words = words_file_of(document);
    const JsonValue* now = document.find(named);
    const std::string name = now != nullptr && now->is_string() ? now->string : std::string{};
    if (name.empty() || words.empty() || document.find({words}) == nullptr) {
        return {};
    }
    std::vector<Path> along;  // the maps that have no name of their own; an ending was called so by its author (#2757)
    const JsonValue* stations = document.find({std::string{kMain}, std::string{kStations}});
    for (std::size_t i = 0; stations != nullptr && i < stations->items.size(); ++i) {
        if (text_in(stations->items[i], "title") == name && text_in(stations->items[i], "kind") == "map") {
            along.push_back({std::string{kMain}, std::string{kStations}, i, std::string{"title"}});
        }
    }
    if (uses_of_text(document, name) == along.size() + 1) {
        return {.at = {words, name}};
    }
    OwnText out = own_text(document, named, {}, taken);
    const auto* fresh = out.at.empty() ? nullptr : std::get_if<std::string>(&out.at.back());
    for (Path& title : along) {
        if (fresh != nullptr) {
            out.before.push_back(set_value(std::move(title), text_value(*fresh)));
        }
    }
    return out;
}

}  // namespace openmoo2::editor
