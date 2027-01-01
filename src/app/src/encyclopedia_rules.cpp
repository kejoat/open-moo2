// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Puts the encyclopedia's pages about the rules together (encyclopedia_rules.hpp, rule_writer.hpp).
#include "encyclopedia_rules.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <format>
#include <utility>

#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/rule_numbers.hpp"
#include "openmoo2/ui/planet_words.hpp"
#include "rule_writer.hpp"

namespace openmoo2::app {

bool RuleWriter::shown(std::initializer_list<int> technologies) const {
    return std::ranges::any_of(technologies, [this](int app) { return !book_.technology(app).empty(); });
}

bool RuleWriter::torpedoes() const {
    constexpr int kTorpedo = 2;
    return std::ranges::any_of(rules().design.weapon,
                               [this](const auto& row) { return row[0] > 0 && row[1] == kTorpedo && shown({row[0]}); });
}

// The text with its values and names; nothing when a name in it is hidden.
std::optional<std::string> RuleWriter::filled(std::string_view text, const Values& values,
                                              std::string_view quote) const {
    std::string out;
    while (!text.empty()) {
        const std::size_t mark = text.find_first_of("%{<|>");
        out += render::utf8_to_font_text(text.substr(0, mark));
        if (mark == std::string_view::npos) {
            break;
        }
        text.remove_prefix(mark);
        if (text[0] == '<' || text[0] == '|' || text[0] == '>') {  // of a link: BookLinker reads the plain sign, and
            out += text[0];                                        // some data have another code for it (#2817)
            text.remove_prefix(1);
            continue;
        }
        if (text[0] == '%') {
            if (text.size() > 1 && text[1] >= '1' && text[1] <= '9') {
                out += values.at(static_cast<std::size_t>(text[1] - '1'));
                text.remove_prefix(2);
            } else {
                out += '%';
                text.remove_prefix(1);
            }
            continue;
        }
        const std::size_t close = text.find('}');
        const char kind = text[1];
        if (kind == '?') {
            if (text[2] == 'a' ? androids() : torpedoes()) {
                out += render::utf8_to_font_text(text.substr(3, close - 3));
            }
            text.remove_prefix(close + 1);
            continue;
        }
        const bool plain = kind >= '0' && kind <= '9';
        int number = 0;
        std::from_chars(text.data() + (plain ? 1 : 2), text.data() + close, number);
        text.remove_prefix(close + 1);
        if (kind == 'r') {  // a link: the pass that makes it writes the title
            out += std::format("\"<r{}>\"", number);
            continue;
        }
        if (kind == 'w') {
            out += book_.word(static_cast<std::size_t>(number));
            continue;
        }
        if (kind == 't') {
            out += book_.title(static_cast<std::uint16_t>(number));
            continue;
        }
        const std::string name = plain ? book_.technology(number) : book_.modification(number);
        if (name.empty()) {
            return std::nullopt;
        }
        out += quote;
        out += name;
        out += quote;
    }
    for (std::size_t at = 0; (at = out.find(" BC", at)) != std::string::npos; ++at) {
        out.replace(at + 1, 2, book_.money);
    }
    return out;
}

RuleWriter& RuleWriter::heading(std::string_view english, std::string_view german) {
    headings_.push_back({render::utf8_to_font_text(in(english, german)), {}});
    return *this;
}

RuleWriter& RuleWriter::page(std::string_view id, std::string_view english, std::string_view german,
                             std::string_view words_english, std::string_view words_german) {
    headings_.back().pages.push_back({.id = std::string{id},
                                      .name = render::utf8_to_font_text(in(english, german)),
                                      .also = std::string{in(words_english, words_german)}});
    new_part_ = false;
    return *this;
}

RuleWriter& RuleWriter::found_by_modification(int number) {
    now().names += " " + book_.modification(number);
    return *this;
}

RuleWriter& RuleWriter::part() {
    new_part_ = true;
    return *this;
}

RuleWriter& RuleWriter::say(std::string_view english, std::string_view german, const Values& values) {
    if (const auto text = filled(in(english, german), values, "\"")) {
        std::string& page = now().text;
        page += page.empty() ? "" : new_part_ ? "\n\n" : " ";
        page += *text;
        new_part_ = false;
    }
    return *this;
}

RuleWriter& RuleWriter::fact(std::string_view label_english, std::string_view label_german, std::string_view english,
                             std::string_view german, const Values& values) {
    auto label = filled(in(label_english, label_german), values, "");
    auto value = filled(in(english, german), values, "");
    if (label && value) {
        now().facts.push_back({label->ends_with('.') ? *label : *label + ":", std::move(*value)});  // "1." is a place
    }
    return *this;
}

std::string num(std::int64_t value) {
    return std::format("{}", value);
}

std::string signed_num(std::int64_t value) {
    return std::format("{:+}", value);
}

std::string decimal(std::int64_t value, int parts, Language language) {
    std::int64_t rest = std::abs(value) % parts;
    std::string digits;
    for (int place = parts / 10; place > 0 && rest > 0; place /= 10) {
        digits += static_cast<char>('0' + rest / place);
        rest %= place;
    }
    return std::format("{}{}{}{}", value < 0 ? "-" : "", std::abs(value) / parts,
                       digits.empty() ? "" : (language == Language::german ? "," : "."), digits);
}

std::vector<RuleHeading> rule_pages(const RulesBook& book) {
    RuleWriter writer(book);
    colony_pages(writer);
    money_pages(writer);
    research_pages(writer);
    empire_pages(writer);
    travel_pages(writer);
    battle_pages(writer);
    galaxy_pages(writer);
    return std::move(writer).finish();
}

RulePage gravity_lines(const RulesBook& book) {
    constexpr int kQuarter = 25;  // percent
    constexpr std::uint16_t kLightRace = 452, kHeavyRace = 453;
    const auto percent = [&book](int gravity, bool light, bool heavy) {
        return std::format("{}{}", (sim::gravity_quarters(gravity, light, heavy) - 4) * kQuarter,
                           book.language == Language::german ? " %" : "%");
    };
    RuleWriter w(book);
    w.heading("", "").page("gravity", "", "", "low heavy normal worlds", "Schwerkraft leicht schwer");
    for (int gravity = 0; gravity < static_cast<int>(ui::kPlanetGravityWords.size()); ++gravity) {
        const std::string all = percent(gravity, false, false);
        std::string value = all;
        for (const std::uint16_t race : {kLightRace, kHeavyRace}) {  // only where it is another number
            if (const std::string own = percent(gravity, race == kLightRace, race == kHeavyRace); own != all) {
                value += std::format(" ({}: {})", book.title(race), own);
            }
        }
        const std::string label =
            "{w" + num(static_cast<std::int64_t>(ui::kPlanetGravityWords.at(static_cast<std::size_t>(gravity)))) + "}";
        w.fact(label, label, "%1", "%1", {value});
    }
    w.say(
         "The table shows how much less farmers, workers and scientists make than their <rule:jobs|basis>. "
         "Natives{?a and androids} do not mind gravity, and it changes neither how many people a planet holds nor how "
         "fast they multiply.",
         "Die Tabelle zeigt, wie viel weniger als ihre <rule:jobs|Grundleistung> Farmer, Arbeiter und Wissenschaftler "
         "leisten. Eingeborenen{?a und Androiden} macht die Schwerkraft nichts aus, und sie ändert weder, wie viele "
         "Leute auf "
         "einen Planeten passen, noch wie schnell sie sich vermehren.")
        .say("{131}: nobody in the colony suffers any more.", "{131}: Niemand in der Kolonie leidet mehr darunter.");
    return std::move(std::move(w).finish().front().pages.front());
}

namespace {

// A price as the data writes it, "[-4]" or "(6)", in one language with the word for it inside, "(Costo: 6)": its end, 0
// when there is none at `at`. `named`: whether the word stands inside.
std::size_t price_end(std::string_view text, std::size_t at, bool* named = nullptr) {
    constexpr std::size_t kLongestWord = 12;
    const char open = text[at];
    if (open != '[' && open != '(') {
        return 0;
    }
    const auto digit = [&text](std::size_t k) { return k < text.size() && text[k] >= '0' && text[k] <= '9'; };
    std::size_t k = at + 1;
    const std::size_t colon = text.find_first_of(":()[]", k);
    const bool word = colon != std::string_view::npos && text[colon] == ':' && colon - k <= kLongestWord;
    if (word) {
        k = text.find_first_not_of(' ', colon + 1);
    }
    k += k < text.size() && (text[k] == '-' || text[k] == '+') ? std::size_t{1} : std::size_t{0};
    const std::size_t digits = k;
    while (digit(k)) {
        ++k;
    }
    if (named != nullptr) {
        *named = word;
    }
    return k != digits && k < text.size() && text[k] == (open == '[' ? ']' : ')') ? k + 1 : 0;
}

}  // namespace

std::string without_pick_prices(std::string text) {
    constexpr std::size_t kLongestWord = 16;  // "Cost", "Kosten" and their like, before the price of an ability
    const auto blank = [](char c) { return c == ' ' || c == '\n'; };
    for (std::size_t at = 0; at < std::min(text.size(), kLongestWord); ++at) {
        bool named = false;
        const std::size_t end = price_end(text, at, &named);
        if (end != 0) {
            const bool colon = end < text.size() && text[end] == ':';
            if (colon || (named && at == 0)) {
                std::size_t begin = end + (colon ? std::size_t{1} : std::size_t{0});
                while (begin < text.size() && blank(text[begin])) {
                    ++begin;
                }
                if (begin < text.size()) {
                    text.erase(0, begin);
                }
            }
            break;
        }
    }
    // The steps of a trait: the last sentence, when it has two prices or more and ends with one.
    std::size_t first = 0;
    std::size_t last_end = 0;
    int prices = 0;
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (const std::size_t end = price_end(text, at); end != 0) {
            first = prices == 0 ? at : first;
            last_end = end;
            ++prices;
        }
    }
    if (prices < 2 || text.find_first_not_of(". \n", last_end) != std::string::npos) {
        return text;
    }
    std::size_t begin = first;
    while (begin > 1 && !(blank(text[begin - 1]) && (text[begin - 2] == '.' || text[begin - 2] == '!'))) {
        --begin;
    }
    if (begin > 1) {
        text.erase(begin);
        text.erase(text.find_last_not_of(" \n") + 1);
    }
    return text;
}

}  // namespace openmoo2::app
