// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "book_texts.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "openmoo2/render/text.hpp"

namespace openmoo2::app {
namespace {

constexpr auto kSentences = std::to_array<OwnSentence>({
#include "book_texts.inc"
});

struct Page {
    std::int16_t app;
    std::array<std::int16_t, 4> sentences;
};
constexpr auto kPages = std::to_array<Page>({
#include "book_texts_pages.inc"
});

// The sentence with the names of the player's data in it.
std::optional<std::string> with_names(std::string_view text, const OwnTextGame& game) {
    std::string out;
    while (true) {
        const std::size_t open = text.find('{');
        out += render::utf8_to_font_text(text.substr(0, open));
        if (open == std::string_view::npos) {
            return out;
        }
        const std::size_t close = text.find('}', open);
        const bool modification = text[open + 1] == 'm';
        int number = 0;
        std::from_chars(text.data() + open + (modification ? 2 : 1), text.data() + close, number);
        const auto& name = modification ? game.modification : game.name;
        const std::string word = name ? name(number) : std::string{};
        if (word.empty()) {
            return std::nullopt;
        }
        out += word;
        text.remove_prefix(close + 1);
    }
}

}  // namespace

// At most one optional part per sentence, ending at the last brace. It can contain names itself (#2930).
std::string OwnSentence::words(Language language, bool androids, bool torpedoes) const {
    const std::string_view text = language == Language::german ? german : english;
    const auto at = text.find("{?");
    if (at == text.npos) {
        return std::string{text};
    }
    const auto end = text.rfind('}');
    std::string out{text.substr(0, at)};
    if (text[at + 2] == 'a' ? androids : torpedoes) {
        out += text.substr(at + 3, end - at - 3);
    }
    out += text.substr(end + 1);
    return out;
}

std::span<const OwnSentence> own_sentences() noexcept {
    return kSentences;
}

std::vector<const OwnSentence*> own_sentences_of(int app) {
    std::vector<const OwnSentence*> out;
    const auto page = std::ranges::find(kPages, app, &Page::app);  // no pointer with MSVC
    if (page != kPages.end()) {
        for (const std::int16_t n : page->sentences) {
            if (n >= 0) {
                out.push_back(&kSentences.at(static_cast<std::size_t>(n)));
            }
        }
    }
    return out;
}

std::string own_text(int app, Language language, const OwnTextGame& game) {
    std::string out;
    for (const OwnSentence* const s : own_sentences_of(app)) {
        if ((s->of_tables && game.changed_numbers) ||
            (!s->untrue_with.empty() && game.option_on && game.option_on(s->untrue_with))) {
            continue;
        }
        const auto text = s->words(language, game.androids, game.torpedoes);
        if (text.empty()) {
            continue;
        }
        if (const auto words = with_names(text, game)) {
            out += (out.empty() ? "" : " ") + *words;
        }
    }
    return out;
}

}  // namespace openmoo2::app
