// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The turn summary page of the information screen (docs/re/info-screen.md "Turn summary").
#include <algorithm>
#include <format>
#include <iterator>
#include <optional>

#include "info_draw.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/ui/build_screen.hpp"

namespace openmoo2::ui::info {
namespace {

// Message numbers, name list places and layout of the list.
constexpr Plate kPlate{218, 60, 612, 414};
constexpr std::size_t kMsgNone = 16;
constexpr std::size_t kMsgHeading = 26;
constexpr std::size_t kAndWord = 24;           // message of KENTEXT1.LBX
constexpr std::size_t kFirstPlaceWord = 0xA0;  // H string: the planet at the first place
constexpr std::size_t kRefitShip = 0x2D;       // E string: "<refit> <ship>"
constexpr std::size_t kTechnologyNames = 83;   // the applications follow the fields in the name list
constexpr std::size_t kHullNames = 542;        // six hull classes in the name list
constexpr std::int32_t kListTop = 96;
constexpr std::int32_t kListBottom = 408;
constexpr std::int32_t kEntryGap = 8;
constexpr std::int32_t kMarkX = kListX + 13;  // the list mark
constexpr std::int32_t kTextX = kMarkX + 13;
constexpr render::Point kArrowUpAt{592, 84};
constexpr render::Point kArrowDownAt{592, 395};

// The texts of the player's data the values of a message need.
struct Texts {
    std::shared_ptr<const formats::StringTable> r{};
    BuildScreenTexts items{};  // the E and H strings and the name list, with the names of the production items
    std::string and_word{};
    bool german = false;  // the language of the game's data

    [[nodiscard]] std::string name(std::size_t index) const {
        return items.tech && index < items.tech->size() ? (*items.tech)[index] : std::string{};
    }
    [[nodiscard]] std::string r_string(int number, std::span<const FormatArg> args) const {
        const auto format = r->at(static_cast<std::size_t>(std::max(number, 0)));
        return format ? format_game_text(*format, args) : std::string{};
    }
};

// The words of one value of a message.
std::string value_text(const sim::SummaryValue& value, const Texts& texts) {
    using Kind = sim::SummaryValue::Kind;
    const auto index = static_cast<std::size_t>(std::max(value.value, 0));
    switch (value.kind) {
        case Kind::number:
            return {};
        case Kind::name:
        case Kind::race:
            return value.name;
        case Kind::planet: {
            constexpr std::array<std::string_view, 6> kPlaces{"", "I", "II", "III", "IV", "V"};
            const std::string place = value.value == 1 ? texts.items.h_string(kFirstPlaceWord)
                                                       : std::string{kPlaces[std::min<std::size_t>(index, 5)]};
            return std::format("{} {}", value.name, place);
        }
        case Kind::r_string: {
            const std::array<FormatArg, 1> args{std::string_view{value.name}};
            return texts.r_string(value.value, args);
        }
        case Kind::building:
            return texts.name(sim::kBuildingNameBase + index);
        case Kind::item: {
            if (value.name.empty()) {
                const std::size_t number = build_item_name_string(static_cast<std::int16_t>(value.value));
                return number != 0 ? texts.items.e_string(number) : std::string{};
            }
            const std::string refit = texts.items.e_string(build_item_name_string(-8));
            const std::array<FormatArg, 2> args{std::string_view{refit}, std::string_view{value.name}};
            return format_game_text(texts.items.e_string(kRefitShip), args);
        }
        case Kind::ship_class:
            return texts.name(kHullNames + index);
        case Kind::technologies: {
            std::string out = texts.name(kTechnologyNames + index);
            if (value.other != 0) {
                out += std::format(" {} {}", texts.and_word,
                                   texts.name(kTechnologyNames + static_cast<std::size_t>(value.other)));
            }
            return out;
        }
    }
    return {};
}

// One message from its parts and formats.
std::string message_text(const sim::SummaryMessage& message, const Texts& texts) {
    std::string out;
    for (const sim::SummaryPart& part : message.parts) {
        std::vector<std::string> words;  // owns what the arguments point to
        words.reserve(part.values.size());
        for (const sim::SummaryValue& value : part.values) {
            words.push_back(value_text(value, texts));
        }
        std::vector<FormatArg> args;
        for (std::size_t k = 0; k < words.size(); ++k) {
            if (part.values[k].kind == sim::SummaryValue::Kind::number) {
                args.emplace_back(static_cast<std::int32_t>(part.values[k].value));
            } else {
                args.emplace_back(std::string_view{words[k]});
            }
        }
        out += part.r_string < 0 ? format_game_text(own_summary_format(part, texts.german), args)
                                 : texts.r_string(part.r_string, args);
    }
    return out;
}

// A message wrapped to the list's width.
render::ParagraphLayout layout_of(const InfoArt& art, const std::string& text, const Colours& colours,
                                  const InfoPlaces& places) {
    render::ParagraphStyle paragraph;
    paragraph.font = 4;
    paragraph.colours.fill(colours);
    paragraph.outline_style = 0;
    return render::layout_paragraph(*art.fonts, paragraph, text, places.message_width());
}

// The message chosen on this page, -1 for none.
int chosen_message(const InfoState& state) {
    return state.summary_page < state.chosen_messages.size() ? state.chosen_messages[state.summary_page] : -1;
}

}  // namespace

// Loads the heading and the turn's messages; returns the first error.
std::string load_summary(Assets& assets, const sim::InfoView& view, std::span<const SummaryRow> own_rows,
                         InfoArt& art) {
    auto heading = assets.language_message("BILLTEXT.LBX", kMsgHeading);
    auto none = assets.language_message("BILLTEXT.LBX", kMsgNone);
    if (!heading || !none) {
        return heading ? none.error() : heading.error();
    }
    for (const char c : *heading) {
        if (static_cast<unsigned char>(c) == 0x88) {  // the code of a stardate in the game's messages
            const std::int32_t date = view.stardate + view.date_shift;
            art.summary.heading += std::format("{}{}{}", date / 10, art.date_separator, date % 10);
        } else {
            art.summary.heading += c;
        }
    }
    art.summary.none = *none;
    auto lines = summary_texts(assets, view.messages);
    if (!lines) {
        return lines.error();
    }
    for (std::size_t k = 0; k < lines->size(); ++k) {
        InfoListEntry entry;
        entry.text = std::move((*lines)[k]);
        entry.colony = view.messages[k].colony;
        art.summary.messages.push_back(std::move(entry));
    }
    for (const SummaryRow& row : own_rows) {
        InfoListEntry entry;
        entry.text = row.text;
        entry.colony = row.colony;
        art.summary.messages.push_back(std::move(entry));
    }
    OPENMOO2_LOG_TRACE("ui", "turn summary loaded: {} messages", art.summary.messages.size());
    place_summary(art, {});
    return {};
}

// Entry heights and pages for these places.
void place_summary(InfoArt& art, const InfoPlaces& places) {
    for (InfoListEntry& entry : art.summary.messages) {
        // The list counts in rows of ten pixels although the lines stand further apart.
        const auto layout = layout_of(art, entry.text, kNormal, places);
        entry.height = static_cast<std::int32_t>(layout.lines.size()) * layout.pitch / 10 * 10;
    }
    place_entries(art.summary.messages, kListTop, kListBottom + places.down(), kEntryGap);
}

// Draws the page.
void draw_summary_page(Surface& surface, const InfoArt& art, const InfoState& state) {
    const render::FontSet& fonts = *art.fonts;
    const InfoPlaces& places = state.places;
    Plate plate = kPlate;
    plate.x2 += places.extra();
    plate.y2 += places.down();
    draw_plates(surface, std::array{plate});
    print_centred(surface, fonts, style(4, kNormal), 414 + places.middle(), 66, art.summary.heading);
    line(surface, {238, 81}, {580 + places.extra(), 81}, kNormal[4]);
    const auto& messages = art.summary.messages;
    draw_arrows(surface, art, {kArrowUpAt.x + places.extra(), kArrowUpAt.y},
                {kArrowDownAt.x + places.extra(), kArrowDownAt.y + places.down()}, state.summary_page,
                page_count(messages));
    if (messages.empty()) {
        print_centred(surface, fonts, style(4, kNormal), 414 + places.middle(), 216, art.summary.none);
        return;
    }
    for (std::size_t k = 0; k < messages.size(); ++k) {
        const InfoListEntry& entry = messages[k];
        if (entry.page != state.summary_page) {
            continue;
        }
        const Colours& colours = static_cast<int>(k) == chosen_message(state) ? kChosen : kNormal;
        print(surface, fonts, style(4, colours), {kMarkX, entry.y}, "^");
        render::draw_paragraph(surface.pixels(), fonts, layout_of(art, entry.text, colours, places), {kTextX, entry.y},
                               nullptr);
    }
}

// The message under the pointer.
int message_at(const InfoArt& art, const InfoState& state, render::Point at) {
    return list_entry_at(art.summary.messages, state.summary_page, kListX, state.places.message_width(), at);
}

// Pointing chooses a message.
void hover_summary(const InfoArt& art, InfoState& state, render::Point at) {
    if (const int hit = message_at(art, state, at); hit >= 0) {
        if (state.chosen_messages.size() <= state.summary_page) {
            state.chosen_messages.resize(state.summary_page + 1, -1);
        }
        state.chosen_messages[state.summary_page] = hit;
    }
}

void mark_summary(const InfoArt& art, const InfoState& state, MarkFields& out) {
    const auto& messages = art.summary.messages;
    if (messages.empty()) {
        return;
    }
    out.begin_area();
    for (std::size_t k = 0; k < messages.size(); ++k) {
        if (messages[k].page != state.summary_page) {
            continue;
        }
        if (static_cast<int>(k) == chosen_message(state)) {
            out.areas.back().first = out.places.size();
        }
        const render::Rect field{kListX, messages[k].y, state.places.message_width() + 1, messages[k].height};
        out.add(field, static_cast<std::int64_t>(k));
        out.lit_rows.push_back(field);
    }
    if (state.summary_page > 0) {
        out.page_up = field_of(art.arrows[0], {kArrowUpAt.x + state.places.extra(), kArrowUpAt.y});
    }
    if (state.summary_page + 1 < page_count(messages)) {
        out.page_down =
            field_of(art.arrows[1], {kArrowDownAt.x + state.places.extra(), kArrowDownAt.y + state.places.down()});
    }
}

std::optional<std::int64_t> next_message(const InfoArt& art, InfoState& state, std::int64_t name, MarkStep step) {
    const auto& messages = art.summary.messages;
    if (name < 0 || name >= std::ssize(messages) || (step != MarkStep::up && step != MarkStep::down)) {
        return std::nullopt;
    }
    const std::size_t next = beside(static_cast<std::size_t>(name), messages.size(), step);
    state.summary_page = messages[next].page;
    return static_cast<std::int64_t>(next);
}

// Pages the list.
void turn_summary_page(const InfoArt& art, InfoState& state, int step) {
    const int page = static_cast<int>(state.summary_page) + step;
    if (page >= 0 && page < static_cast<int>(page_count(art.summary.messages))) {
        state.summary_page = static_cast<std::size_t>(page);
        OPENMOO2_LOG_DEBUG("ui", "turn summary: page {}", state.summary_page);
    }
}

// The page arrows.
void click_summary(const InfoArt& art, InfoState& state, render::Point at) {
    at.x -= state.places.extra();
    if (sprite_hit(art.arrows[0], kArrowUpAt, at)) {
        turn_summary_page(art, state, -1);
    } else if (sprite_hit(art.arrows[1], {kArrowDownAt.x, kArrowDownAt.y + state.places.down()}, at)) {
        turn_summary_page(art, state, 1);
    }
}

}  // namespace openmoo2::ui::info

namespace openmoo2::ui {

// The formats of the program instead of the player's texts. Those about settlers who are gone (fix.ui.settlers_lost),
// about a spy without room (fix.colony.spy_without_room) and about the war after a refused election (#2326) speak the
// language of the game's data, as the lines around them.
std::string own_summary_format(const sim::SummaryPart& part, bool german) {
    const bool one = !part.values.empty() && part.values.front().value == 1;
    switch (part.r_string) {
        case sim::kOwnSettlersStarClosed:
            return render::utf8_to_font_text(
                german ? (one ? "%d Siedler ist auf dem Weg nach %s verloren gegangen: Eine Raumanomalie verschließt "
                                "das System."
                              : "%d Siedler sind auf dem Weg nach %s verloren gegangen: Eine Raumanomalie verschließt "
                                "das System.")
                       : (one ? "%d settler was lost on the way to %s: a space anomaly closes the system."
                              : "%d settlers were lost on the way to %s: a space anomaly closes the system."));
        case sim::kOwnSettlersColonyGone:
            return render::utf8_to_font_text(
                german ? (one ? "%d Siedler ist auf dem Weg nach %s verloren gegangen: Die Kolonie dort gehört dir "
                                "nicht mehr."
                              : "%d Siedler sind auf dem Weg nach %s verloren gegangen: Die Kolonie dort gehört dir "
                                "nicht mehr.")
                       : (one ? "%d settler was lost on the way to %s: the colony there is no longer yours."
                              : "%d settlers were lost on the way to %s: the colony there is no longer yours."));
        case sim::kOwnSpyWithoutRoom:
            return render::utf8_to_font_text(
                german ? "%s: Kein Platz für einen weiteren Spion. Die Produktion wurde verkauft, und die Spione sind "
                         "aus der Bauliste gestrichen."
                       : "%s: no room for another spy. The production was sold and the spies left the build list.");
        case sim::kOwnElectionWar:
            return render::utf8_to_font_text(
                german ? "%s: Der Krieg hat begonnen, weil du deine Wahl durch den Rat abgelehnt hast."
                       : "%s: the war has begun, because you refused to be elected by the council.");
        default:
            return "  %s";
    }
}

// The texts of the turn's messages from the player's strings.
Expected<std::vector<std::string>, std::string> summary_texts(Assets& assets,
                                                              std::span<const sim::SummaryMessage> messages,
                                                              bool stored) {
    std::vector<std::string> out;
    if (messages.empty()) {
        return out;
    }
    auto r = stored ? assets.data_r_strings() : assets.r_strings();
    auto e = stored ? assets.data_e_strings() : assets.e_strings();
    auto h = stored ? assets.data_h_strings() : assets.h_strings();
    auto names = stored ? assets.tech_names() : assets.shown_tech_names();
    auto and_word = stored ? assets.data_message("KENTEXT1.LBX", info::kAndWord)
                           : assets.language_message("KENTEXT1.LBX", info::kAndWord);
    for (const std::string* error : {r ? nullptr : &r.error(), e ? nullptr : &e.error(), h ? nullptr : &h.error(),
                                     names ? nullptr : &names.error(), and_word ? nullptr : &and_word.error()}) {
        if (error != nullptr) {
            return Unexpected<std::string>{*error};
        }
    }
    info::Texts texts;
    texts.r = *r;
    texts.items.e = *e;
    texts.items.h = *h;
    texts.items.tech = *names;
    texts.and_word = *and_word;
    texts.german = assets.language() == 1;
    for (const sim::SummaryMessage& message : messages) {
        out.push_back(info::message_text(message, texts));
    }
    return out;
}

}  // namespace openmoo2::ui
