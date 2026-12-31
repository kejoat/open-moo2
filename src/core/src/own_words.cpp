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

bool is_mark(char c) noexcept {
    return static_cast<unsigned char>(c) < 0x20U;
}

std::string_view without_blanks(std::string_view name) {
    name.remove_prefix(std::min(name.find_first_not_of(' '), name.size()));
    return name.substr(0, name.find_last_not_of(' ') + 1);
}

// How many bytes of the text are this name (without blanks at its ends), 0 = none; the marks in both do not count.
std::size_t bytes_of_name(std::string_view text, std::string_view name) {
    std::size_t at = 0;
    for (const char c : name) {
        if (is_mark(c)) {
            continue;
        }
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

std::string name_key(std::string_view name) {
    std::string out{name};
    std::erase_if(out, is_mark);
    return std::string{without_blanks(out)};
}

std::size_t given_bytes(std::string_view rest, std::span<const std::string> keep) {
    std::size_t longest = 0;
    for (const std::string& name : keep) {
        longest = std::max(longest, bytes_of_name(rest, without_blanks(name)));
    }
    return longest;
}

OwnWords::OwnWords(std::vector<Word> words) {
    std::map<std::string, std::string> all;
    for (Word& w : words) {
        const std::string name = name_key(w.name);
        if (name.empty() || !is_word_letter(name.front())) {
            continue;
        }
        const bool stays = w.shown == w.name;
        const auto [at, fresh] = all.emplace(name, stays ? name : w.shown);
        if (!fresh && at->second != (stays ? name : w.shown)) {
            at->second = name;
        }
    }
    first_.resize(256);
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
    if (!changes_ || first_.empty()) {  // empty: moved from
        return std::string{text};
    }
    std::string out;
    out.reserve(text.size() + 16);
    for (std::size_t at = 0; at < text.size();) {
        const std::string_view rest = text.substr(at);
        const std::size_t given = given_bytes(rest, keep);
        std::size_t taken = 0;
        const Word* word = nullptr;
        for (const std::size_t place : first_[static_cast<unsigned char>(text[at])]) {  // no name begins with a sign
            taken = bytes_of_name(rest, words_[place].name);
            if (taken > 0) {
                word = &words_[place];
                break;
            }
        }
        if (given > 0 && given >= taken) {
            out += rest.substr(0, given);
            at += given;
        } else if (word != nullptr) {
            out += word->shown == word->name ? rest.substr(0, taken) : std::string_view{word->shown};
            at += taken;
        } else if (!is_word_letter(text[at])) {
            out += text[at++];
        } else {  // a word that is none
            while (at < text.size() && (is_word_letter(text[at]) || text[at] == kSoftHyphen)) {
                out += text[at++];
            }
        }
    }
    return out;
}

}  // namespace openmoo2
