// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The reference page of the information screen (docs/re/info-screen.md "Reference"): the lists of categories and
// topics, the entries of a category with the text of the chosen one, and a topic's text.
#include <algorithm>
#include <cstring>
#include <iterator>
#include <map>
#include <optional>

#include "info_draw.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::ui::info {
namespace {

// The white panels of the three views.
std::array<Plate, 4> main_plates(const InfoPlaces& p) {
    const std::int32_t h = p.half();
    const std::int32_t right = 613 + p.extra();
    const std::int32_t bottom = 413 + p.down();
    return {
        {{218, 60, 414 + h, 86}, {218, 93, 414 + h, bottom}, {418 + h, 60, right, 86}, {418 + h, 93, right, bottom}}};
}
std::array<Plate, 2> topic_plates(const InfoPlaces& p) {
    return {{{218, 60, 610 + p.extra(), 86}, {218, 93, 610 + p.extra(), 416 + p.down()}}};
}
std::array<Plate, 3> category_plates(const InfoPlaces& p, int columns) {
    const std::int32_t right = 613 + p.extra();
    const std::int32_t bottom = 413 + p.down();
    return {{{218, 60, right, 86},
             {218, 93, 414 + p.entries(columns), bottom},
             {418 + p.entries(columns), 93, right, bottom}}};
}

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

// A text of a fixed-size field.
std::string text_at(std::span<const std::uint8_t> bytes, std::size_t at, std::size_t length) {
    std::string out;
    for (std::size_t k = at; k < bytes.size() && k < at + length && bytes[k] != 0; ++k) {
        out.push_back(static_cast<char>(bytes[k]));
    }
    return out;
}

// The topic or category that is open, null if none.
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

// The entries of a category stand in one or two columns, each of them a page of the original's layout.
int columns_of(const InfoReference::Category& category, const InfoPlaces& places) {
    return places.entry_columns(page_count(category.entries));
}
// Which page an entry is on, how many pages, and an entry's width.
std::size_t shown_page(const InfoListEntry& entry, int columns) {
    return entry.page / static_cast<std::size_t>(columns);
}
std::size_t shown_pages(const InfoReference::Category& category, int columns) {
    return category.entries.empty() ? 1 : shown_page(category.entries.back(), columns) + 1;
}
std::int32_t entry_width(const InfoPlaces& places, int columns) {
    return kListWidth + (columns == 1 ? places.entries(columns) : 0);
}

// The main page: the two lists.
void draw_main(Surface& surface, const InfoArt& art, const InfoState& state) {
    const InfoReference& reference = art.reference;
    const render::FontSet& fonts = *art.fonts;
    const std::int32_t topics_x = kTopicX + state.places.half();
    draw_plates(surface, main_plates(state.places));
    print(surface, fonts, style(4, kNormal), {224, 67}, reference.categories_heading);
    print(surface, fonts, style(4, kNormal), {topics_x + 3, 67}, reference.topics_heading);
    const auto row = [&](std::int32_t x, std::size_t k, const std::string& text, bool hovered) {
        print(surface, fonts, style(art.body_font, hovered ? kChosen : kNormal),
              {x, kRowTop + kRowPitch * static_cast<std::int32_t>(k)}, "^ " + text);
    };
    for (std::size_t k = 0; k < reference.categories.size(); ++k) {
        row(kCategoryX, k, reference.categories[k].label, state.hovered == static_cast<int>(k));
    }
    for (std::size_t k = 0; k < reference.topics.size(); ++k) {
        row(topics_x, k, reference.topics[k].text, state.hovered == kInfoTopicHover + static_cast<int>(k));
    }
}

// A topic's title and text.
void draw_topic(Surface& surface, const InfoArt& art, const InfoListEntry& topic, const InfoPlaces& places) {
    const InfoReference::Record& record = art.reference.records[topic.record];
    draw_plates(surface, topic_plates(places));
    print_centred(surface, *art.fonts, style(4, kNormal), 414 + places.middle(), 67,
                  art.reference.topic_prefix + record.title);
    const std::int32_t left = 224 + (381 + places.extra() - places.topic_text()) / 2;
    print_justified(surface, *art.fonts, style(art.body_font, kNormal), {left, 99}, places.topic_text(), record.text);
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

// A category's entries and the chosen one's text.
void draw_category(Surface& surface, const InfoArt& art, const InfoState& state,
                   const InfoReference::Category& category) {
    const render::FontSet& fonts = *art.fonts;
    const InfoPlaces& places = state.places;
    const int columns = columns_of(category, places);
    const std::int32_t wider = places.entries(columns);
    draw_plates(surface, category_plates(places, columns));
    print_centred(surface, fonts, style(4, kNormal), 416 + places.middle(), 67,
                  art.reference.category_prefix + category.label);
    draw_arrows(surface, art, {kArrowUpAt.x + wider, kArrowUpAt.y},
                {kArrowDownAt.x + wider, kArrowDownAt.y + places.down()}, state.category_page,
                shown_pages(category, columns));
    for (std::size_t k = 0; k < category.entries.size(); ++k) {
        const InfoListEntry& entry = category.entries[k];
        if (shown_page(entry, columns) == state.category_page) {
            const std::int32_t x = kListX + wider * (static_cast<std::int32_t>(entry.page) % columns);
            print_squeezed(surface, fonts, style(3, k == state.chosen_entry ? kChosen : kNormal), {x, entry.y},
                           entry_width(places, columns), entry.text);
        }
    }
    if (state.chosen_entry < category.entries.size()) {
        const InfoReference::Record& record = art.reference.records[category.entries[state.chosen_entry].record];
        const std::int32_t text_x = 422 + wider + (186 + places.extra() - wider - places.entry_text(columns)) / 2;
        print_block(surface, fonts, style(4, kNormal), {text_x, 128}, places.entry_text(columns), record.title);
        print_justified(surface, fonts, style(3, kNormal), {text_x, 160}, places.entry_text(columns), record.text);
    }
}

}  // namespace

// Loads the headings, the categories with their sorted entries and the topics; returns the first error.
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
                out.records.push_back(
                    {assets.shown_text(text_at(*records, from, kListTitle)),
                     assets.shown_text(text_at(*records, from + kHelpText, kHelpRecord - kHelpText))});
            }
            InfoListEntry entry;
            entry.text = assets.shown_text(text_at(*bytes, at, kListTitle));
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
    OPENMOO2_LOG_TRACE("ui", "reference page loaded: {} categories, {} topics", out.categories.size(),
                       out.topics.size());
    return error;
}

void place_reference(InfoArt& art, const InfoPlaces& places) {
    for (InfoReference::Category& category : art.reference.categories) {
        place_entries(category.entries, kListTop, kListBottom + places.down(), 0);
    }
}

// Draws whichever of the three views is open.
void draw_reference_page(Surface& surface, const InfoArt& art, const InfoState& state) {
    if (const InfoListEntry* topic = open_topic(art, state)) {
        draw(surface, art.back_button[0], {kBackAt.x + state.places.middle(), kBackAt.y + state.places.down()});
        draw_topic(surface, art, *topic, state.places);
    } else if (const InfoReference::Category* category = open_category(art, state)) {
        draw(surface, art.back_button[0], {kBackAt.x + state.places.middle(), kBackAt.y + state.places.down()});
        draw_category(surface, art, state, *category);
    } else {
        draw_main(surface, art, state);
    }
}

namespace {
// Names of the places: the rows of the main page (category, then topic) and the entries of a category.
constexpr std::int64_t kCategoryNames = 1000, kTopicNames = 2000, kEntryNames = 10'000;
}  // namespace

render::Rect reference_back(const InfoArt& art, const InfoState& state) {
    const bool open = open_topic(art, state) != nullptr || open_category(art, state) != nullptr;
    return open ? field_of(art.back_button[0], {kBackAt.x + state.places.middle(), kBackAt.y + state.places.down()})
                : render::Rect{};
}

std::optional<std::int64_t> opened_row(const InfoState& state) {
    return state.topic >= 0      ? std::optional{kTopicNames + state.topic}
           : state.category >= 0 ? std::optional{kCategoryNames + state.category}
                                 : std::nullopt;
}

void mark_reference(const InfoArt& art, const InfoState& state, MarkFields& out) {
    if (open_topic(art, state) != nullptr) {
        return;
    }
    const auto line = [&out](const render::Rect& field, std::int64_t name) {
        out.add(field, name);
        out.lit_rows.push_back(field);
    };
    const InfoPlaces& places = state.places;
    if (const InfoReference::Category* category = open_category(art, state)) {
        if (category->entries.empty()) {
            return;
        }
        const int columns = columns_of(*category, places);
        const std::int32_t wider = places.entries(columns);
        out.begin_area();
        for (std::size_t k = 0; k < category->entries.size(); ++k) {
            const InfoListEntry& entry = category->entries[k];
            if (shown_page(entry, columns) != state.category_page) {
                continue;
            }
            if (k == state.chosen_entry) {
                out.areas.back().first = out.places.size();
            }
            line({kListX + wider * (static_cast<std::int32_t>(entry.page) % columns), entry.y,
                  entry_width(places, columns) + 1, entry.height},
                 kEntryNames + static_cast<std::int64_t>(k));
        }
        if (state.category_page > 0) {
            out.page_up = field_of(art.arrows[0], {kArrowUpAt.x + wider, kArrowUpAt.y});
        }
        if (state.category_page + 1 < shown_pages(*category, columns)) {
            out.page_down = field_of(art.arrows[1], {kArrowDownAt.x + wider, kArrowDownAt.y + places.down()});
        }
        return;
    }
    if (art.reference.categories.empty() && art.reference.topics.empty()) {
        return;
    }
    out.begin_area();
    const auto rows = [&](std::int32_t x, std::size_t count, std::int64_t names) {
        for (std::size_t k = 0; k < count; ++k) {
            line({x, kRowTop - 2 + kRowPitch * static_cast<std::int32_t>(k), kRowWidth + places.half() + 1, kRowPitch},
                 names + static_cast<std::int64_t>(k));
        }
    };
    rows(kCategoryX, art.reference.categories.size(), kCategoryNames);
    rows(kTopicX + places.half(), art.reference.topics.size(), kTopicNames);
}

std::optional<std::int64_t> next_reference_entry(const InfoArt& art, InfoState& state, std::int64_t name,
                                                 MarkStep step) {
    const InfoReference::Category* category = open_category(art, state);
    if (category == nullptr || name < kEntryNames || name >= kEntryNames + std::ssize(category->entries) ||
        (step != MarkStep::up && step != MarkStep::down)) {
        return std::nullopt;
    }
    const std::size_t next = beside(static_cast<std::size_t>(name - kEntryNames), category->entries.size(), step);
    state.category_page = shown_page(category->entries[next], columns_of(*category, state.places));
    return kEntryNames + static_cast<std::int64_t>(next);
}

// The pointer chooses an entry or lights a row.
void hover_reference(const InfoArt& art, InfoState& state, render::Point at) {
    const InfoReference& reference = art.reference;
    if (open_topic(art, state) != nullptr) {
        return;
    }
    if (const InfoReference::Category* category = open_category(art, state)) {
        const int columns = columns_of(*category, state.places);
        for (int column = 0; column < columns; ++column) {
            const std::size_t page =
                state.category_page * static_cast<std::size_t>(columns) + static_cast<std::size_t>(column);
            const int hit = list_entry_at(category->entries, page, kListX + state.places.entries(columns) * column,
                                          entry_width(state.places, columns), at);
            if (hit >= 0) {
                state.chosen_entry = static_cast<std::size_t>(hit);
            }
        }
        return;
    }
    state.hovered = -1;
    const std::int32_t row = at.y - (kRowTop - 2);
    if (row < 0) {
        return;
    }
    const auto k = static_cast<std::size_t>(row / kRowPitch);
    const std::int32_t topics_x = kTopicX + state.places.half();
    if (at.x >= kCategoryX && at.x <= kCategoryX + kRowWidth + state.places.half() && k < reference.categories.size()) {
        state.hovered = static_cast<int>(k);
    } else if (at.x >= topics_x && at.x <= topics_x + kRowWidth + state.places.half() && k < reference.topics.size()) {
        state.hovered = kInfoTopicHover + static_cast<int>(k);
    }
}

// A new page starts with its first entry chosen.
void turn_category_page(const InfoArt& art, InfoState& state, int step) {
    const InfoReference::Category* category = open_category(art, state);
    const int page = static_cast<int>(state.category_page) + step;
    if (category == nullptr || page < 0) {
        return;
    }
    const int columns = columns_of(*category, state.places);
    if (page >= static_cast<int>(shown_pages(*category, columns))) {
        return;
    }
    state.category_page = static_cast<std::size_t>(page);
    const auto first = std::ranges::find_if(category->entries, [&](const InfoListEntry& entry) {
        return shown_page(entry, columns) == state.category_page;
    });
    OPENMOO2_LOG_DEBUG("ui", "reference page: category page {}", state.category_page);
    state.chosen_entry = static_cast<std::size_t>(first - category->entries.begin());
}

// Back, the page arrows, or opens a topic or category.
void click_reference(const InfoArt& art, InfoState& state, render::Point at) {
    const InfoReference::Category* category = open_category(art, state);
    const bool topic = open_topic(art, state) != nullptr;
    if (topic || category != nullptr) {
        if (sprite_hit(art.back_button[0], {kBackAt.x + state.places.middle(), kBackAt.y + state.places.down()}, at)) {
            OPENMOO2_LOG_DEBUG("ui", "reference page: back to the lists");
            state.topic = -1;
            state.category = -1;
            hover_reference(art, state, at);
            return;
        }
        if (topic) {
            return;
        }
        at.x -= state.places.entries(columns_of(*category, state.places));
        if (sprite_hit(art.arrows[0], kArrowUpAt, at)) {
            turn_category_page(art, state, -1);
        } else if (sprite_hit(art.arrows[1], {kArrowDownAt.x, kArrowDownAt.y + state.places.down()}, at)) {
            turn_category_page(art, state, 1);
        }
        return;
    }
    hover_reference(art, state, at);
    if (state.hovered >= kInfoTopicHover) {
        OPENMOO2_LOG_DEBUG("ui", "reference page: topic {}", state.hovered - kInfoTopicHover);
        state.topic = state.hovered - kInfoTopicHover;
    } else if (state.hovered >= 0) {
        state.category = state.hovered;
        OPENMOO2_LOG_DEBUG("ui", "reference page: category {}", state.hovered);
        state.category_page = 0;
        state.chosen_entry = 0;
    }
}

}  // namespace openmoo2::ui::info
