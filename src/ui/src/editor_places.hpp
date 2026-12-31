// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The places of the campaign editor's pages inside kEditorPanel, for the drawing and the input (#1638).
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "metal_list.hpp"
#include "openmoo2/ui/console_frame.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/reading_font.hpp"
#include "openmoo2/ui/text_edit.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui::editor_places {

inline constexpr std::int32_t kLeft = 54, kRight = 584, kTop = 62;  // of the pages, inside the dark field
inline constexpr std::int32_t kStatusRule = 377, kStatusText = 385, kStatusPitch = 12;

// The row at the bottom: back, undo, play, next.
inline constexpr std::array<render::Rect, 4> kFooter{
    {{40, 418, 124, 20}, {184, 418, 124, 20}, {332, 418, 124, 20}, {476, 418, 124, 20}}};
inline constexpr render::Rect kRepairButton{454, 384, 130, 20}, kTakeItButton{316, 384, 130, 20};

// Page 1.
inline constexpr render::Rect kTitleField{kLeft, 146, 440, 18};

// Page 2: who plays at the left, the peoples beside them, the chosen one at the right.
[[nodiscard]] constexpr render::Rect seat_rect(std::size_t seat) noexcept {
    return {kLeft, kTop + static_cast<std::int32_t>(seat) * 48, 176, 40};
}
[[nodiscard]] constexpr render::Rect race_rect(std::size_t race) noexcept {
    return {248, kTop + static_cast<std::int32_t>(race) * 17, 126, 17};
}
[[nodiscard]] constexpr render::Rect strength_rect(std::size_t strength) noexcept {
    return {248 + static_cast<std::int32_t>(strength) * 112, 300, 110, 17};
}
inline constexpr render::Rect kRemoveRivalButton{kLeft, 300, 130, 20};
inline constexpr render::Point kPortraitAt{392, kTop};
inline constexpr render::Rect kAboutText{392, 160, kRight - 392, 132};
inline constexpr render::Point kStrengthText{248, 322};

// Page 3.
inline constexpr render::Rect kGalaxyMap{kLeft, kTop, 346, 268};
[[nodiscard]] constexpr render::Rect size_rect(std::size_t size) noexcept {
    return {420, kTop + 20 + static_cast<std::int32_t>(size) * 18, 160, 17};
}
inline constexpr render::Rect kNewGalaxyButton{420, 176, 160, 20}, kGalaxyBeforeButton{420, 206, 160, 20};
inline constexpr render::Point kGalaxyText{kLeft, 340};

// Page 4: the map and what is open below it at the left, the sentences at the right, the cards below.
inline constexpr render::Rect kTaskMap{kLeft, kTop, 240, 188};
inline constexpr render::Point kFieldText{kLeft, 256};
inline constexpr render::Rect kLessButton{kLeft, 282, 36, 20}, kMoreButton{kLeft + 110, 282, 36, 20};
inline constexpr render::Rect kStarNameField{kLeft, 283, 150, 18};
inline constexpr render::Rect kRemoveTaskButton{kLeft, 308, 176, 20};
inline constexpr render::Rect kSentences{336, kTop, kRight - 336, 252};
inline constexpr std::int32_t kSentencePitch = 15, kSentenceGap = 6;
inline constexpr render::Point kCardsText{kLeft, 333};
[[nodiscard]] constexpr render::Rect card_rect(std::size_t card) noexcept {
    return {kLeft + static_cast<std::int32_t>(card) * 89, 351, 85, 20};
}

// Page 5: the box as the player will see it, with the text inside.
[[nodiscard]] constexpr render::Rect which_rect(std::size_t which) noexcept {
    return {140 + static_cast<std::int32_t>(which) * 190, 58, 180, 17};
}
inline constexpr render::Point kWordsBox{130, 80};
inline constexpr std::int32_t kWordsPitch = 15;
inline constexpr render::Rect kWordsField{kWordsBox.x + 16, kWordsBox.y + 40, 348,
                                          static_cast<std::int32_t>(kEditorLines) * kWordsPitch};
inline constexpr render::Rect kShowButton{250, 346, 140, 20};
// "11 / 14", when the text goes on: right of the box, beside its last line (#2572). The row below it is full of
// buttons.
inline constexpr render::Rect kWordsCount{514, kWordsField.y + kWordsField.h - 12, kRight - 514, 12};
// What can be changed and what is chosen: the green of the game's boxes, brighter, as wide as the labels.
inline constexpr TextLook kBright{.font = 2, .shade = {6, 24, 6}, .body = {30, 60, 26}, .hspace = 1};
inline constexpr TextLook kHeading{.font = 3, .shade = {20, 20, 22}, .body = {41, 41, 44}, .outline = 4};
inline constexpr TextLook kWordsLook{.font = 3, .shade = {0, 14, 0}, .body = {18, 36, 14}};

// The way to the chart, on the first and the last page.
inline constexpr render::Rect kStoryOfName{kLeft, 346, 180, 20}, kStoryOfWords{444, 346, 140, 20};
// The way to the page "console", on the pages it shows at once.
inline constexpr render::Rect kConsoleOfTasks{444, 322, 140, 20}, kConsoleOfWords{54, 346, 140, 20};
// The way to all goals and events.
inline constexpr render::Rect kRulesOfTasks{288, 322, 140, 20};

// Where the parts are that the guide and the page "console" have both. A part that is not in sight has no size.
struct Places {
    render::Rect map{};
    render::Rect sentences{};
    std::int32_t sentence_pitch = kSentencePitch, sentence_gap = kSentenceGap;
    std::int32_t field_up = 2, field_height = kSentencePitch - 1;  // of a field, from the top of its words
    std::array<render::Rect, editor::kCards> cards{};
    render::Rect less{}, more{}, star_name{};
    std::array<render::Rect, 2> which{};
    render::Rect area{};
    std::int32_t area_pitch = kWordsPitch;
    std::size_t area_lines = kEditorLines;
    render::Rect repair = kRepairButton, take = kTakeItButton;

    // Only the page "console": its letters, its frame and the parts nobody clicks.
    std::optional<ReadingFont> font{};       // of the texts
    std::optional<ReadingFont> goal_font{};  // smaller where many goals must have room
    ConsoleFrame frame{};
    std::vector<render::Rect> tabs{};  // map, goals, words; without the map where that is always in sight
    render::Rect goals{}, words{};     // the parts of the panel with their headings
    render::Rect open{};               // what the open field asks, and below it how it is answered
    render::Rect cards_row{};
    render::Rect more_goals{};  // the way to all goals and events
    render::Rect status{}, list_all{};
    render::Point saved{};  // the right end of the lamp's word
};
// The places of a page of the guide.
[[nodiscard]] Places guide_places(EditorPage page);

// Pixels of a text; without the game's fonts (tests) six for each letter.
[[nodiscard]] inline TextWidth measure(const MetalArt* art, const TextLook& look = metal_list::kLabel) {
    if (art != nullptr && art->fonts) {
        return look_width(art->fonts.get(), look);
    }
    return [](std::string_view text) { return static_cast<std::int32_t>(text.size()) * 6; };
}

}  // namespace openmoo2::ui::editor_places
