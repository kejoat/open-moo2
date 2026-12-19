// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The reference page of the information screen (docs/re/info-screen.md "Reference"): the lists of categories and
// topics, the entries of a category with the text of the chosen one, and a topic's text.
#include <algorithm>
#include <cstring>
#include <map>
#include <optional>

#include "info_draw.hpp"

namespace openmoo2::ui::info {
namespace {

constexpr std::array<Plate, 4> kMainPlates{
    {{218, 60, 414, 86}, {218, 93, 414, 413}, {418, 60, 613, 86}, {418, 93, 613, 413}}};
constexpr std::array<Plate, 2> kTopicPlates{{{218, 60, 610, 86}, {218, 93, 610, 416}}};
constexpr std::array<Plate, 3> kCategoryPlates{{{218, 60, 613, 86}, {218, 93, 414, 413}, {418, 93, 613, 413}}};

constexpr std::size_t kMsgCategories = 10;
constexpr std::size_t kMsgTopics = 11;
constexpr std::size_t kMsgCategoryPrefix = 12;
constexpr std::size_t kMsgTopicPrefix = 13;
constexpr std::size_t kEStringCategory = 660;  // of the first help category
constexpr std::size_t kCategories = 16;
constexpr std::size_t kTopicList = 15;  // the category whose entries are the topics

// Help archive: tables with a 4-byte header.
constexpr std::size_t kTableHeader = 4;
constexpr std::size_t kListRecord = 84;
constexpr std::size_t kListTitle = 80;
constexpr std::size_t kHelpRecord = 1403;
constexpr std::size_t kHelpText = 103;

// The two lists of the main page: a row every 20 pixels, its area starts two pixels above the text.
constexpr std::int32_t kRowTop = 100;
constexpr std::int32_t kRowPitch = 20;
constexpr std::int32_t kCategoryX = 221;
constexpr std::int32_t kTopicX = 421;
constexpr std::int32_t kRowWidth = 190;
// The list of a category.
constexpr std::int32_t kListTop = 96;
constexpr std::int32_t kListBottom = 410;
constexpr std::int32_t kListPitch = 17;
constexpr std::int32_t kListWidth = 175;
constexpr render::Point kArrowUpAt{398, 96};
constexpr render::Point kArrowDownAt{398, 396};
constexpr render::Point kBackAt{386, 427};

std::string text_at(std::span<const std::uint8_t> bytes, std::size_t at, std::size_t length) {
    std::string out;
    for (std::size_t k = at; k < bytes.size() && k < at + length && bytes[k] != 0; ++k) {
        out.push_back(static_cast<char>(bytes[k]));
    }
    return out;
}

const InfoListEntry* open_topic(const InfoArt& art, const InfoState& state) {
    const auto& topics = art.reference.topics;
    const bool open = state.topic >= 0 && static_cast<std::size_t>(state.topic) < topics.size();
    return open ? &topics[static_cast<std::size_t>(state.topic)] : nullptr;
}

const InfoReference::Category* open_category(const InfoArt& art, const InfoState& state) {
    const auto& categories = art.reference.categories;
    const bool open = state.category >= 0 && static_cast<std::size_t>(state.category) < categories.size();
    return open ? &categories[static_cast<std::size_t>(state.category)] : nullptr;
}

void draw_main(Surface& surface, const InfoArt& art, const InfoState& state) {
    const InfoReference& reference = art.reference;
    const render::FontSet& fonts = *art.fonts;
    draw_plates(surface, kMainPlates);
    print(surface, fonts, style(4, kNormal), {224, 67}, reference.categories_heading);
    print(surface, fonts, style(4, kNormal), {424, 67}, reference.topics_heading);
    const auto row = [&](std::int32_t x, std::size_t k, const std::string& text, bool hovered) {
        print(surface, fonts, style(art.body_font, hovered ? kChosen : kNormal),
              {x, kRowTop + kRowPitch * static_cast<std::int32_t>(k)}, "^ " + text);
    };
    for (std::size_t k = 0; k < reference.categories.size(); ++k) {
        row(kCategoryX, k, reference.categories[k].label, state.hovered == static_cast<int>(k));
    }
    for (std::size_t k = 0; k < reference.topics.size(); ++k) {
        row(kTopicX, k, reference.topics[k].text, state.hovered == kInfoTopicHover + static_cast<int>(k));
    }
}

void draw_topic(Surface& surface, const InfoArt& art, const InfoListEntry& topic) {
    const InfoReference::Record& record = art.reference.records[topic.record];
    draw_plates(surface, kTopicPlates);
    print_centred(surface, *art.fonts, style(4, kNormal), 414, 67, art.reference.topic_prefix + record.title);
    print_justified(surface, *art.fonts, style(art.body_font, kNormal), {224, 99}, 381, record.text);
}

// One line that shrinks until it fits: the blanks down to a pixel, then the space between the letters down to one.
void print_squeezed(Surface& surface, const render::FontSet& fonts, const render::TextStyle& text, render::Point at,
                    std::int32_t width, const std::string& words) {
    const render::FontFace& face = fonts.faces[text.font];
    std::int32_t blank = face.advance[static_cast<std::uint8_t>(' ')];
    std::int32_t spacing = face.hspace;
    const auto advance = [&](char c) {
        return (c == ' ' ? blank : std::int32_t{face.advance[static_cast<std::uint8_t>(c)]}) + spacing;
    };
    const auto too_wide = [&] {
        std::int32_t sum = 0;
        for (const char c : words) {
            sum += advance(c);
        }
        return sum > width;
    };
    while (blank > 1 && too_wide()) {
        --blank;
    }
    while (spacing > 1 && too_wide()) {
        --spacing;
    }
    for (std::size_t k = 0; k < words.size(); ++k) {
        print(surface, fonts, text, at, std::string_view{words}.substr(k, 1));
        at.x += advance(words[k]);
    }
}

void draw_category(Surface& surface, const InfoArt& art, const InfoState& state,
                   const InfoReference::Category& category) {
    const render::FontSet& fonts = *art.fonts;
    draw_plates(surface, kCategoryPlates);
    print_centred(surface, fonts, style(4, kNormal), 416, 67, art.reference.category_prefix + category.label);
    draw_arrows(surface, art, kArrowUpAt, kArrowDownAt, state.category_page, page_count(category.entries));
    for (std::size_t k = 0; k < category.entries.size(); ++k) {
        if (category.entries[k].page == state.category_page) {
            print_squeezed(surface, fonts, style(3, k == state.chosen_entry ? kChosen : kNormal),
                           {kListX, category.entries[k].y}, kListWidth, category.entries[k].text);
        }
    }
    if (state.chosen_entry < category.entries.size()) {
        const InfoReference::Record& record = art.reference.records[category.entries[state.chosen_entry].record];
        print_block(surface, fonts, style(4, kNormal), {422, 128}, 186, record.title);
        print_justified(surface, fonts, style(3, kNormal), {422, 160}, 186, record.text);
    }
}

}  // namespace

std::string load_reference(Assets& assets, InfoArt& art) {
    InfoReference& out = art.reference;
    std::string error;
    const auto message = [&](std::size_t number) {
        auto text = assets.language_message("BILLTEXT.LBX", number);
        if (!text && error.empty()) {
            error = text.error();
        }
        return text ? *text : std::string{};
    };
    out.categories_heading = message(kMsgCategories);
    out.topics_heading = message(kMsgTopics);
    out.category_prefix = message(kMsgCategoryPrefix);
    out.topic_prefix = message(kMsgTopicPrefix);
    auto strings = assets.e_strings();
    if (!strings) {
        return strings.error();
    }
    auto records = assets.help_entry(0);
    if (!records) {
        return records.error();
    }
    std::map<std::size_t, std::size_t> known;  // help record -> index in out.records
    const auto list_of = [&](std::size_t number) {
        std::vector<InfoListEntry> entries;
        auto bytes = assets.help_entry(number);
        if (!bytes) {
            error = error.empty() ? bytes.error() : error;
            return entries;
        }
        for (std::size_t at = kTableHeader; at + kListRecord <= bytes->size(); at += kListRecord) {
            const std::span<const std::uint8_t> raw = bytes->subspan(at + kListTitle, 4);
            const std::size_t index = raw[0] | (std::size_t{raw[1]} << 8U) | (std::size_t{raw[2]} << 16U);
            const auto [place, added] = known.try_emplace(index, out.records.size());
            if (added) {
                const std::size_t from = kTableHeader + index * kHelpRecord;
                out.records.push_back({text_at(*records, from, kListTitle),
                                       text_at(*records, from + kHelpText, kHelpRecord - kHelpText)});
            }
            InfoListEntry entry;
            entry.text = text_at(*bytes, at, kListTitle);
            std::erase(entry.text, '\b');  // a soft hyphen has no width in a list
            entry.height = kListPitch;
            entry.record = place->second;
            entries.push_back(std::move(entry));
        }
        return entries;
    };
    for (std::size_t k = 1; k <= kCategories; ++k) {
        const auto label = (*strings)->at(kEStringCategory + k - 1);
        if (!label || label->empty() || label->front() <= '9') {
            continue;  // a list without a name is not offered
        }
        InfoReference::Category category{std::string{*label}, list_of(k)};
        std::ranges::stable_sort(category.entries, [](const InfoListEntry& a, const InfoListEntry& b) {
            return std::strcmp(a.text.c_str(), b.text.c_str()) < 0;
        });
        place_entries(category.entries, kListTop, kListBottom, 0);
        out.categories.push_back(std::move(category));
    }
    out.topics = list_of(kTopicList);
    return error;
}

void draw_reference_page(Surface& surface, const InfoArt& art, const InfoState& state) {
    if (const InfoListEntry* topic = open_topic(art, state)) {
        draw(surface, art.back_button[0], kBackAt);
        draw_topic(surface, art, *topic);
    } else if (const InfoReference::Category* category = open_category(art, state)) {
        draw(surface, art.back_button[0], kBackAt);
        draw_category(surface, art, state, *category);
    } else {
        draw_main(surface, art, state);
    }
}

void hover_reference(const InfoArt& art, InfoState& state, render::Point at) {
    const InfoReference& reference = art.reference;
    if (open_topic(art, state) != nullptr) {
        return;
    }
    if (const InfoReference::Category* category = open_category(art, state)) {
        const int hit = list_entry_at(category->entries, state.category_page, kListX, kListWidth, at);
        if (hit >= 0) {
            state.chosen_entry = static_cast<std::size_t>(hit);
        }
        return;
    }
    state.hovered = -1;
    const std::int32_t row = at.y - (kRowTop - 2);
    if (row < 0) {
        return;
    }
    const auto k = static_cast<std::size_t>(row / kRowPitch);
    if (at.x >= kCategoryX && at.x <= kCategoryX + kRowWidth && k < reference.categories.size()) {
        state.hovered = static_cast<int>(k);
    } else if (at.x >= kTopicX && at.x <= kTopicX + kRowWidth && k < reference.topics.size()) {
        state.hovered = kInfoTopicHover + static_cast<int>(k);
    }
}

// A new page starts with its first entry chosen.
void turn_category_page(const InfoArt& art, InfoState& state, int step) {
    const InfoReference::Category* category = open_category(art, state);
    const int page = static_cast<int>(state.category_page) + step;
    if (category == nullptr || page < 0 || page >= static_cast<int>(page_count(category->entries))) {
        return;
    }
    state.category_page = static_cast<std::size_t>(page);
    const auto first = std::ranges::find(category->entries, state.category_page, &InfoListEntry::page);
    state.chosen_entry = static_cast<std::size_t>(first - category->entries.begin());
}

void click_reference(const InfoArt& art, InfoState& state, render::Point at) {
    const InfoReference::Category* category = open_category(art, state);
    const bool topic = open_topic(art, state) != nullptr;
    if (topic || category != nullptr) {
        if (sprite_hit(art.back_button[0], kBackAt, at)) {
            state.topic = -1;
            state.category = -1;
            hover_reference(art, state, at);
            return;
        }
        if (topic) {
            return;
        }
        if (sprite_hit(art.arrows[0], kArrowUpAt, at)) {
            turn_category_page(art, state, -1);
        } else if (sprite_hit(art.arrows[1], kArrowDownAt, at)) {
            turn_category_page(art, state, 1);
        }
        return;
    }
    hover_reference(art, state, at);
    if (state.hovered >= kInfoTopicHover) {
        state.topic = state.hovered - kInfoTopicHover;
    } else if (state.hovered >= 0) {
        state.category = state.hovered;
        state.category_page = 0;
        state.chosen_entry = 0;
    }
}

}  // namespace openmoo2::ui::info
