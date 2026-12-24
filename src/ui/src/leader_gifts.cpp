// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake names what a leader on offer brings along (#704, docs/design/ui-screens.md "Leaders screen"): the sign
// on the portrait, the words and their places in the hire box and on the card.
#include "openmoo2/ui/leader_gifts.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "leaders_parts.hpp"

namespace openmoo2::ui {

std::string leader_gift_known(Language language) {
    return render::utf8_to_font_text(language == Language::german ? "(bekannt)" : "(known)");
}

using namespace leaders_parts;

GiftWords gift_words(const LeadersTexts& texts, const sim::LeaderGifts& gifts, Language language) {
    constexpr std::size_t kGovernments = 636;    // E strings: + number, the names of the governments
    constexpr std::size_t kResearchFields = 83;  // the technology name list starts with the research fields
    GiftWords out;
    for (const sim::LeaderGift& gift : gifts.techs) {
        const std::size_t n = kResearchFields + gift.tech;
        if (texts.tech_names && n < texts.tech_names->size() && !(*texts.tech_names)[n].empty()) {
            out.words.push_back({.text = (*texts.tech_names)[n], .known = gift.known});
        }
    }
    if (gifts.government) {
        if (std::string name = texts.e_string(kGovernments + *gifts.government); !name.empty()) {
            out.words.push_back({.text = std::move(name)});
        }
    }
    std::ranges::stable_partition(out.words, [](const GiftWord& word) { return !word.known; });
    if (!out.words.empty()) {
        out.label = render::utf8_to_font_text(language == Language::german ? "Bringt" : "Brings");
        for (GiftWord& word : out.words) {
            word.text += word.known ? " " + leader_gift_known(language) : std::string{};
        }
    }
    return out;
}

std::string gift_sign(const GiftWords& gifts) {
    const auto fresh = std::ranges::count(gifts.words, false, &GiftWord::known);
    return fresh == 0 ? std::string{} : fresh == 1 ? std::string{"+ Tech"} : std::format("+ {} Tech", fresh);
}

std::string gift_tooltip(const GiftWords& gifts, bool german_data) {
    std::string out;
    for (const GiftWord& word : gifts.words) {
        out += (out.empty() ? gifts.label + " " : ", ") + word.text;
    }
    return render::font_text_to_utf8(out, german_data);
}

GiftPlaces place_gifts(const render::FontSet& fonts, const GiftWords& gifts, std::int32_t width, std::int32_t room,
                       std::int32_t skills) {
    constexpr std::int32_t kTightest = 14;  // the skill lines may move together to this
    GiftPlaces out;
    if (gifts.words.empty()) {
        return out;
    }
    for (std::size_t font = 3; font-- > 0;) {
        out.pieces.clear();
        out.font = font;
        out.line_pitch = fonts.faces[font].height + 2;
        const render::TextStyle style = make_style(font, kNormal, 1, 4);
        const std::int32_t blank = render::text_width(fonts, style, " ") + 1;
        std::int32_t x = 0;
        std::int32_t line = 0;
        bool fits = true;
        // A name is never broken; one that has no room on the line begins the next.
        const auto put = [&](std::string text, bool label, bool known) {
            const std::int32_t w = render::text_width(fonts, style, text);
            if (x > 0 && x + w > width) {
                x = 0;
                ++line;
            }
            fits = fits && w <= width;
            out.pieces.push_back({.x = x, .line = line, .text = std::move(text), .label = label, .known = known});
            x += w + blank;
        };
        put(gifts.label, true, false);
        for (std::size_t i = 0; i < gifts.words.size(); ++i) {
            put(gifts.words[i].text + (i + 1 < gifts.words.size() ? "," : ""), false, gifts.words[i].known);
        }
        const std::int32_t left = room - (line + 1) * out.line_pitch;
        out.skill_pitch = skills == 0 ? kLeaderSkillPitch : std::min(kLeaderSkillPitch, left / skills);
        if (fits && left >= 0 && out.skill_pitch >= kTightest) {
            break;
        }
        out.skill_pitch = std::max(out.skill_pitch, kTightest);
    }
    return out;
}

void leaders_parts::draw_gifts(Surface& surface, const render::FontSet& fonts, const GiftPlaces& places,
                               render::Point at, const Colours& colours) {
    for (const GiftPiece& piece : places.pieces) {
        const Colours& ink = piece.label ? colours : piece.known ? kDim : kHover;
        print(surface, fonts, make_style(places.font, ink, 1, 4), at.x + piece.x, at.y + piece.line * places.line_pitch,
              piece.text);
    }
}

}  // namespace openmoo2::ui
