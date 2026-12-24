// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_values.hpp"

#include <algorithm>
#include <format>
#include <string_view>

#include "openmoo2/ui/access.hpp"

namespace openmoo2::ui {
namespace {

// Places and colours: docs/re/galaxy-map.md "Panel values".
constexpr std::int32_t kLeft = 548;
constexpr std::int32_t kBoxWidth = 62;
constexpr std::int32_t kCentre = kLeft + kBoxWidth / 2;
constexpr std::int32_t kFitWidth = 67;  // a text must be narrower than this
constexpr std::int32_t kTaxTop = 51;    // our own line, not the original's
constexpr std::int32_t kMoneyTop = 97;
constexpr std::int32_t kCommandTop = 181;
constexpr std::int32_t kFoodTop = 255;
constexpr std::int32_t kFreightersTop = 330;
constexpr std::int32_t kResearchTop = 403;

// Numbers of the data's texts.
constexpr std::size_t kTextOneTurn = 0xE1;  // H strings
constexpr std::size_t kTextTurns = 0xE2;
constexpr std::size_t kTextPending = 0x183;
constexpr std::size_t kTextNoTarget = 0x188;

// Colours of plain and negative values.
constexpr std::uint8_t kNormal[2] = {14, 23};
constexpr std::uint8_t kNegative[2] = {75, 77};
constexpr std::uint8_t kNegativeOutline = 73;

// Prints the values of the map's right panel.
class Writer {
public:
    Writer(Surface& surface, const render::FontSet& fonts, std::uint8_t pulse, render::Point shift)
        : surface_(surface), fonts_(fonts), glow_(pulse * 4 / 7), shift_(shift) {}

    // The colour slots depend on the font: slot 0 has its own colour, in the fonts 2 and 3 slot 2 is one step above it.
    [[nodiscard]] render::TextStyle style(ValueFit fit, bool negative) const {
        const std::uint8_t* c = negative ? kNegative : kNormal;
        render::TextStyle s;
        s.font = fit.font;
        s.hspace = fit.spacing;
        s.colours.fill(c[1]);
        s.colours[0] = c[0];
        if (fit.font >= 2) {
            s.colours[2] = std::min<std::uint8_t>(static_cast<std::uint8_t>(c[0] + 1), c[1]);
        }
        s.outline_style = 4;
        s.outline_colour = negative ? kNegativeOutline : 2;
        s.outline_slot0 = negative ? kNegativeOutline : std::uint8_t{1};
        if (negative) {
            for (std::size_t slot = 1; slot < s.colours.size(); ++slot) {
                s.colours[slot] = static_cast<std::uint8_t>(s.colours[slot] + glow_);
            }
        }
        return s;
    }
    [[nodiscard]] std::int32_t width(const render::TextStyle& s, std::string_view text) const {
        return render::text_width(fonts_, s, text);
    }
    [[nodiscard]] std::int32_t height(std::size_t font) const { return fonts_.faces[font].height; }
    void left(const render::TextStyle& s, std::int32_t x, std::int32_t y, std::string_view text) {
        render::draw_text(surface_.pixels(), fonts_, s, {x + shift_.x, y + shift_.y}, text, nullptr);
    }
    void centred(const render::TextStyle& s, std::int32_t y, std::string_view text) {
        left(s, kCentre - width(s, text) / 2, y, text);
    }
    // "value (total)" as two texts with a gap; only the first one turns red.
    void pair(ValueFit fit, bool negative, std::int32_t y, const std::string& value, const std::string& total,
              std::int32_t whole, std::int32_t gap, bool outlined_total) {
        const render::TextStyle first = style(fit, negative);
        render::TextStyle second = style(fit, false);
        if (!outlined_total) {
            second.outline_style = 0;
        }
        const std::int32_t x = kCentre + 2 - whole / 2;
        left(first, x, y, value);
        left(second, x + width(first, value) + gap, y, total);
    }

private:
    Surface& surface_;
    const render::FontSet& fonts_;
    std::int32_t glow_;
    render::Point shift_;
};

// A value with its sign; a text with its number filled in.
std::string with_sign(std::int32_t value, const std::string& number) {
    return value < 0 ? number : "+" + number;
}

std::string fill_number(const std::string& format, std::int32_t value) {
    std::string out = format;
    if (const auto at = out.find("%d"); at != std::string::npos) {
        out.replace(at, 2, std::to_string(value));
    }
    return out;
}

// The research box: turns, chance and points, or why there is nothing to show.
render::TextStyle draw_research(Writer& w, const render::FontSet& fonts, const MapValueTexts& texts,
                                const sim::MapValues& v, std::int32_t pair_height) {
    const auto fitted = [&](const std::string& text) { return w.style(fit_value_text(fonts, text, 1), false); };
    const std::string total = std::format("({})", v.freighters);
    if (v.research_pending) {
        // The small font with its own spacing, in the colour slots of the freighters' font.
        render::TextStyle s =
            fitted(std::format("{} {}", with_sign(v.freighters_free, std::to_string(v.freighters_free)), total));
        s.font = 0;
        s.hspace.reset();
        w.centred(s, kResearchTop, texts.pending);
        return s;
    }
    if (!v.has_target) {
        // The original sizes the font with the text of the freighters' total, not with this text.
        w.centred(fitted(total), kResearchTop, texts.no_target);
        return fitted(total);
    }
    const std::string chance = std::format("{}%", v.research_chance);
    if (v.research_turns < 0) {
        const std::string none = "0 " + texts.research_unit;
        w.centred(fitted(none), kResearchTop, none);
        return fitted(none);
    }
    if (v.research_turns == 0) {
        w.centred(fitted(chance), kResearchTop - 12, chance);
        const std::string points = std::format("{} {}", v.research, texts.research_unit);
        w.centred(fitted(points), kResearchTop - 12 + pair_height, points);
        return fitted(points);
    }
    if (v.research_chance > 0) {
        const render::TextStyle s = fitted(chance);
        w.centred(s, kResearchTop - 2 * w.height(s.font), chance);
    }
    const std::string turns = fill_number(v.research_turns == 1 ? texts.one_turn : texts.turns, v.research_turns);
    // The "about" sign sits three pixels lower than the text; the text alone is centred without it.
    const std::string sign = "@";
    const render::TextStyle s = fitted(sign + turns);
    const std::int32_t y = kResearchTop - w.height(s.font);
    const std::int32_t x = kLeft + (kBoxWidth - w.width(s, turns)) / 2;
    w.left(s, x, y + 3, sign);
    w.left(s, x + w.width(s, sign), y, turns);
    const std::string points = std::format("{} {}", grouped_number(v.research, texts.thousands), texts.research_unit);
    w.centred(fitted(points), kResearchTop, points);
    return fitted(points);
}

}  // namespace

// The units and texts of the panel.
Expected<MapValueTexts, std::string> load_map_value_texts(Assets& assets) {
    // The unit letters are constants of the original's program, not texts of its data files.
    static constexpr std::array<std::string_view, 5> kResearchUnits{"RP", "FP", "PR", "PI", "PR"};
    auto strings = assets.h_strings();
    if (!strings) {
        return Unexpected<std::string>{std::format("map values: {}", strings.error())};
    }
    const unsigned language = assets.language();
    MapValueTexts out;
    out.money_unit = money_unit(language);
    out.research_unit = std::string{kResearchUnits[language < kResearchUnits.size() ? language : 0]};
    out.tax = language == 1 ? "Steuer" : "Tax";  // our own word, in the language of the panel's others
    out.thousands = language == 1 ? ' ' : ',';
    struct Wanted {
        std::size_t number;
        std::string* text;
    };
    for (const Wanted& wanted : {Wanted{kTextPending, &out.pending}, Wanted{kTextNoTarget, &out.no_target},
                                 Wanted{kTextOneTurn, &out.one_turn}, Wanted{kTextTurns, &out.turns}}) {
        auto text = (*strings)->at(wanted.number);
        if (!text) {
            return Unexpected<std::string>{std::format("map values: {}", text.error().message)};
        }
        *wanted.text = std::string{*text};
    }
    return out;
}

// A number with its thousands separated.
std::string grouped_number(std::int32_t value, char separator) {
    const std::int64_t wide = value;
    std::string digits = std::to_string(wide < 0 ? -wide : wide);
    for (std::size_t at = digits.size(); at > 3;) {
        at -= 3;
        digits.insert(at, 1, separator);
    }
    return value < 0 ? "-" + digits : digits;
}

// The largest font and spacing with which a text fits the box.
ValueFit fit_value_text(const render::FontSet& fonts, const std::string& text, std::size_t min_font) {
    ValueFit fit;
    render::TextStyle s;
    while (true) {
        s.font = fit.font;
        s.hspace = fit.spacing;
        if (render::text_width(fonts, s, text) < kFitWidth) {
            return fit;
        }
        if (fit.spacing > 1) {
            --fit.spacing;
        } else if (fit.font > min_font) {
            --fit.font;
            fit.spacing = 2;
        } else {
            return fit;
        }
    }
}

// The glow of negative values goes up and down.
std::uint8_t value_pulse(std::uint32_t steps) noexcept {
    if (access_look().calm) {
        return kValuePulseTop;
    }
    const std::uint32_t at = steps % (2U * kValuePulseTop);
    return static_cast<std::uint8_t>(at <= kValuePulseTop ? at : 2U * kValuePulseTop - at);
}

// Treasury and income, command points, food, freighters and research.
render::TextStyle draw_map_values(Surface& surface, const render::FontSet& fonts, const MapValueTexts& texts,
                                  const sim::MapValues& v, std::uint8_t pulse, render::Point shift) {
    Writer w(surface, fonts, pulse, shift);
    const auto fitted = [&](const std::string& text, bool negative) {
        return w.style(fit_value_text(fonts, text, 1), negative);
    };

    const std::string treasury = std::format("{} {}", grouped_number(v.treasury, texts.thousands), texts.money_unit);
    const std::string income =
        std::format("{} {}", with_sign(v.income, grouped_number(v.income, texts.thousands)), texts.money_unit);
    const render::TextStyle income_style = fitted(income, v.income < 0);
    render::TextStyle treasury_style = fitted(treasury, v.treasury < 0);
    if (v.treasury >= 0) {
        // The original takes the colour slots of the income's font here.
        treasury_style.colours = w.style(fit_value_text(fonts, income, 1), false).colours;
    }
    w.centred(treasury_style, kMoneyTop - 1, treasury);
    w.centred(income_style, kMoneyTop + w.height(income_style.font) - 1, income);

    // The Remake's tax rate (#701): small, in the dark strip above the coins, where nothing else stands.
    if (v.show_tax_rate) {
        w.centred(w.style({.font = 1, .spacing = 1}, false), kTaxTop, std::format("{} {}%", texts.tax, v.tax_rate));
    }

    const std::int32_t left = static_cast<std::int16_t>(v.command_points - v.command_used);
    const std::string balance = with_sign(left, std::to_string(left));
    const std::string points = std::format("({})", v.command_points);
    const ValueFit command_fit = fit_value_text(fonts, balance + " " + points, 0);
    const render::TextStyle command_style = w.style(command_fit, false);
    w.pair(command_fit, left < 0, kCommandTop, balance, points,
           w.width(command_style, balance) + 4 + w.width(command_style, points), 4, false);

    const std::string food = with_sign(v.food, grouped_number(v.food, texts.thousands));
    w.centred(fitted(food, v.food < 0), kFoodTop, food);

    const std::string unused = with_sign(v.freighters_free, std::to_string(v.freighters_free));
    const std::string total = std::format("({})", v.freighters);
    const ValueFit freighter_fit = fit_value_text(fonts, unused + " " + total, 1);
    w.pair(freighter_fit, v.freighters_free < 0, kFreightersTop, unused, total,
           w.width(w.style(freighter_fit, false), unused + " " + total) + 4, 2, true);

    return draw_research(w, fonts, texts, v, w.height(command_fit.font));
}

}  // namespace openmoo2::ui
