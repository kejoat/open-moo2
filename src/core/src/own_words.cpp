// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own names inside finished texts (own_words.hpp).
#include "openmoo2/core/own_words.hpp"

#include <algorithm>
#include <map>
#include <utility>

namespace openmoo2 {
namespace {

constexpr char kSoftHyphen = '\x08';  // where a long word may be parted, in some texts and names of the data

std::string without_hyphens(std::string_view name) {
    std::string out{name};
    std::erase_if(out, [](char c) { return static_cast<unsigned char>(c) < 0x20U; });
    return out;
}

// How many bytes of the text are this name, 0 = none; a soft hyphen in the text does not count.
std::size_t bytes_of_name(std::string_view text, std::string_view name) {
    std::size_t at = 0;
    for (const char c : name) {
        while (at < text.size() && text[at] == kSoftHyphen) {
            ++at;
        }
        if (at == text.size() || text[at] != c) {
            return 0;
        }
        ++at;
    }
    std::size_t next = at;
    while (next < text.size() && text[next] == kSoftHyphen) {
        ++next;
    }
    return next < text.size() && is_word_letter(text[next]) ? 0 : at;
}

}  // namespace

OwnWords::OwnWords(std::vector<Word> words) {
    std::map<std::string, std::string> all;
    for (Word& w : words) {
        // Some names of the data begin or end with a blank (#1841); in a text it is the blank to the next word. Another
        // sign at the end, as in a word cut short, belongs to the name.
        std::string name = without_hyphens(w.name);
        name.erase(0, std::min(name.find_first_not_of(' '), name.size()));
        name.erase(name.find_last_not_of(' ') + 1);
        if (name.empty() || !is_word_letter(name.front())) {
            continue;
        }
        const bool stays = w.shown == w.name;
        const auto [at, fresh] = all.emplace(name, stays ? name : w.shown);
        if (!fresh && at->second != (stays ? name : w.shown)) {
            at->second = name;
        }
    }
    for (auto& [name, shown] : all) {
        changes_ = changes_ || shown != name;
        first_[static_cast<unsigned char>(name.front())].push_back(words_.size());
        words_.push_back({.name = name, .shown = std::move(shown)});
    }
    for (std::vector<std::size_t>& places : first_) {
        std::ranges::stable_sort(
            places, [this](std::size_t a, std::size_t b) { return words_[a].name.size() > words_[b].name.size(); });
    }
}

std::string OwnWords::in_text(std::string_view text, std::span<const std::string> keep) const {
    if (!changes_) {
        return std::string{text};
    }
    std::string out;
    out.reserve(text.size() + 16);
    for (std::size_t at = 0; at < text.size();) {
        if (!is_word_letter(text[at])) {
            out += text[at++];
            continue;
        }
        const std::string_view rest = text.substr(at);
        const auto kept = std::ranges::find_if(keep, [&](const std::string& k) {
            return !k.empty() && rest.starts_with(k) && bytes_of_name(rest, k) > 0;
        });
        if (kept != keep.end()) {
            out += *kept;
            at += kept->size();
            continue;
        }
        std::size_t taken = 0;
        for (const std::size_t place : first_[static_cast<unsigned char>(text[at])]) {
            const Word& w = words_[place];
            taken = bytes_of_name(rest, w.name);
            if (taken > 0) {
                out += w.shown == w.name ? rest.substr(0, taken) : std::string_view{w.shown};
                break;
            }
        }
        at += taken;
        // The rest of a word that is none.
        while (taken == 0 && at < text.size() && (is_word_letter(text[at]) || text[at] == kSoftHyphen)) {
            out += text[at++];
        }
    }
    return out;
}

}  // namespace openmoo2
