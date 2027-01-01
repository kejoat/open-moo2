// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The page "console" of the campaign editor (editor_screen.hpp, docs/design/campaign-editor-steps.md section 3.12,
// #1726): the map with its goals and words at once, in the frame of the main screen. Here is where everything stands on
// a canvas of any size, and what only this page does; the drawing is in editor_console_draw.cpp.
#include <algorithm>
#include <cstdlib>

#include "editor_parts.hpp"
#include "editor_places.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/editor_screen.hpp"

namespace openmoo2::ui {

using namespace editor_spot;
using namespace editor_places;
using namespace editor_parts;
using editor::FieldKind;

namespace {

constexpr std::int32_t kGoalLeft = 32;     // in front of a goal: its switch
constexpr std::int32_t kGoalEdge = 5;      // between a goal's words and the edge of its box
constexpr std::int32_t kCountRow = 20;     // below the words: how many lines there are
constexpr std::int32_t kLongestLine = 90;  // letters, about; longer lines are hard to follow

// The columns of the panel: none, one or two.
std::int32_t panel_of(std::int32_t width) {
    if (width < kConsoleMiddle) {
        return 0;
    }
    // For larger letters, as far as the keys below the map keep their room.
    const std::int32_t more = access_look().large_boxes ? std::min((width - kConsoleMiddle) / 4, 40) : 0;
    if (width < kConsoleWide) {
        return (320 + more + (width - kConsoleMiddle) / 4) / 2 * 2;
    }
    return 2 * std::clamp(width / 5 + 40 + more, 360 + more, 640) + kColumnGap;
}

}  // namespace

std::optional<OwnSize> EditorScreen::own_size() const {
    return console_ ? std::optional{OwnSize{kConsoleLeast, place_->finer}} : std::nullopt;
}

void EditorScreen::own_size_room(bool larger, bool finer, std::int32_t steps) {
    size_room_ = {larger, finer};
    place_->finer = steps;  // steps this window does not have would swallow the next presses of Zoom
}

Places EditorScreen::console_places() const {
    Places out;
    const render::Size canvas{std::max(canvas_width(), kScreenSize.w), std::max(canvas_height(), kScreenSize.h)};
    out.frame = {canvas, panel_of(canvas.w)};
    const ReadingFont font(letters_of(canvas));
    const std::int32_t pitch = font.pitch();
    out.font = font;
    const bool narrow = out.frame.panel == 0, wide = canvas.w >= kConsoleWide;
    const ConsoleView view = !narrow && place_->view == ConsoleView::map ? ConsoleView::goals : place_->view;
    const bool map = !narrow || view == ConsoleView::map;
    const bool goals = wide || view == ConsoleView::goals;
    const bool words = wide || view == ConsoleView::words;

    // The line that says what is missing, at the bottom of the window.
    render::Rect work = out.frame.work();
    const std::int32_t status = 2 * pitch + 6;
    out.status = {work.x, work.y + work.h - status, work.w, status};
    const std::int32_t in_status = out.status.y + (status - kButtonHeight) / 2;
    out.repair = {work.x + work.w - kEdge - 130, in_status, 130, kButtonHeight};
    out.list_all = {out.repair.x - 14 - kListWidth, in_status, kListWidth, kButtonHeight};
    work.h -= status;

    // Tabs: over everything, or over the panel; the wide panel shows both of its parts.
    const render::Rect side = narrow ? work : out.frame.side();
    const std::int32_t tabs = narrow ? 3 : wide ? 0 : 2, tab_width = narrow ? 112 : 100;
    for (std::int32_t i = 0; i < tabs; ++i) {
        out.tabs.push_back({side.x + kEdge + i * (tab_width + 6), side.y + 5, tab_width, kButtonHeight});
    }
    if (narrow) {
        out.list_all = {out.tabs.back().x + tab_width + 14, side.y + 5, kListWidth, kButtonHeight};
    }
    out.saved = {side.x + (wide ? (side.w - kColumnGap) / 2 : side.w) - kEdge, side.y + 5};

    // How a field is answered: the question in two lines, below it a number or a name.
    const std::int32_t field = pitch + 4, answer = std::max(field, kButtonHeight);
    const std::int32_t open = 2 * pitch + 4 + answer + 6;
    const auto answer_in = [&](render::Rect box) {
        out.open = box;
        const std::int32_t y = box.y + 2 * pitch + 4;
        out.less = {box.x + kSocket, y + (answer - kButtonHeight) / 2, 36, kButtonHeight};
        out.more = {out.less.x + 126, out.less.y, 36, kButtonHeight};
        out.star_name = {box.x, y + (answer - field) / 2, std::min(16 * font.width("n") + 8, box.w - 70), field};
    };
    const auto cards_in = [&](render::Rect row) {
        constexpr std::int32_t kLabel = 108, kGap = 4;
        out.cards_row = row;
        const auto count = static_cast<std::int32_t>(out.cards.size());
        out.more_goals = {row.x + kSocket, row.y + 4, 94, kButtonHeight};  // the way to everything else
        const std::int32_t width = (row.w - kLabel - kSocket - (count - 1) * kGap) / count;
        for (std::int32_t c = 0; c < count; ++c) {
            out.cards[static_cast<std::size_t>(c)] = {row.x + kLabel + c * (width + kGap), row.y + 4, width,
                                                      kButtonHeight};
        }
    };
    constexpr std::int32_t kCardsRow = kButtonHeight + 8;

    if (map) {
        render::Rect box = work;
        if (narrow) {
            box = {work.x, work.y + kHeadingRows + 6, work.w, work.h - kHeadingRows - 6 - open};
            answer_in({work.x + kEdge, box.y + box.h + 3, work.w - 2 * kEdge, open - 3});
        } else {
            box.h -= kCardsRow;
            cards_in({work.x + kEdge, box.y + box.h, work.w - 2 * kEdge, kCardsRow});
        }
        out.map = box;
    }
    if (goals) {
        out.goals = {side.x, side.y, wide ? (side.w - kColumnGap) / 2 : side.w, side.h};
        const std::int32_t top = out.goals.y + kHeadingRows + 6 + kGoalEdge;
        std::int32_t bottom = out.goals.y + out.goals.h;
        if (narrow) {
            bottom -= kCardsRow;
            cards_in({side.x + kEdge, bottom, side.w - 2 * kEdge, kCardsRow});
        }
        bottom -= open;
        answer_in({side.x + kEdge, bottom, out.goals.w - 2 * kEdge, open});
        out.sentences = {out.goals.x + kEdge + kGoalLeft, top, out.goals.w - 2 * kEdge - kGoalLeft - kGoalEdge,
                         bottom - top - kGoalEdge};
        // Many goals get smaller letters, so that all of them stay in sight.
        for (std::int32_t height = font.height(); height >= kReadingHeights.front(); --height) {
            out.goal_font = ReadingFont(height);
            out.sentence_pitch = out.goal_font->pitch() + 4;
            out.sentence_gap = 2 * kGoalEdge + 3;
            out.field_up = 1;
            out.field_height = out.goal_font->pitch() + 2;
            if (sentences(out).bottom - out.sentence_gap <= out.sentences.y + out.sentences.h) {
                break;
            }
        }
    }
    if (words) {
        const std::int32_t left = wide ? side.x + (side.w + kColumnGap) / 2 : side.x;
        out.words = {left, side.y, side.x + side.w - left, side.h};
        // The second word is the longer one in both languages.
        const std::int32_t both = std::min(out.words.w - 2 * kEdge, 440), first = both * 9 / 20;
        const std::int32_t switches = side.y + kHeadingRows + 8;
        out.which = {{{left + kEdge, switches, first - 4, 17}, {left + kEdge + first, switches, both - first, 17}}};
        const std::int32_t top = out.which[0].y + 24;
        const std::int32_t longest = kLongestLine * font.width("The neighbours claim the gate.") / 30;
        out.area_pitch = pitch;
        out.area_lines = static_cast<std::size_t>(std::max((side.y + side.h - kCountRow - top - 6) / pitch, 1));
        out.area = {left + kEdge, top, std::min(out.words.w - 2 * kEdge, longest + 8),
                    static_cast<std::int32_t>(out.area_lines) * pitch + 6};
    }
    return out;
}

// Every part in sight in the order of Tab: from the top left to the keys of the frame.
void EditorScreen::console_spots(std::vector<Spot>& out) const {
    const Places at = console_places();
    constexpr std::array<Bilingual, 3> kTabs{{{"Map", "Karte"}, {"Goals", "Ziele"}, {"Words", "Text"}}};
    const std::size_t first_tab = kTabs.size() - at.tabs.size();
    for (std::size_t i = 0; i < at.tabs.size(); ++i) {
        const auto view = static_cast<ConsoleView>(first_tab + i);
        out.push_back({.id = kTab + static_cast<int>(first_tab + i),
                       .rect = at.tabs[i],
                       .label = say(kTabs[first_tab + i]),
                       .on = (view == ConsoleView::words   ? at.words.w
                              : view == ConsoleView::goals ? at.goals.w
                                                           : at.map.w) > 0});
    }
    if (at.map.w > 0) {
        out.push_back({.id = kMap, .kind = Spot::Kind::map, .rect = at.map});
    }
    if (at.goals.w > 0) {
        goal_spots(out, at);
    } else if (at.open.w > 0 && place_->field == FieldKind::star && chosen_task() != nullptr) {
        out.push_back({.id = kStarName, .kind = Spot::Kind::text, .rect = at.star_name});
    }
    if (at.cards_row.w > 0) {
        card_spots(out, at);
        out.push_back({.id = kRulesPage, .rect = at.more_goals, .label = say({"Events ...", "Ereignisse"})});
    }
    if (at.words.w > 0) {
        words_spots(out);
    }
    status_spots(out);

    // The keys of the frame. A narrow one gets the shorter word.
    struct LargeKey {
        int id;
        Bilingual word, longer;
        bool enabled;
    };
    const std::array<LargeKey, kConsoleKeys> keys{{{kBack, {"Back", "Zurück"}, {}, true},
                                                   {kUndo, {"Undo", "Rückgängig"}, {}, !work().undo_name().empty()},
                                                   {kRedo, {"Redo", "Erneut"}, {}, !work().redo_name().empty()},
                                                   // Beside a text "Remove" would read as if it took the text away.
                                                   {kRemoveTask,
                                                    {"Remove", "Entfernen"},
                                                    {"Remove goal", "Ziel entfernen"},
                                                    chosen_task() != nullptr && at.goals.w > 0},
                                                   {kShow, {"Show it", "Zeigen"}, {}, true},
                                                   {kHelp, {"Help", "Hilfe"}, {}, true}}};
    for (std::size_t i = 0; i < keys.size(); ++i) {
        constexpr std::int32_t kLongWord = 104;
        const LargeKey& k = keys[i];
        const bool longer = !k.longer.en.empty() && at.frame.word(i).w >= kLongWord;
        out.push_back({.id = k.id,
                       .kind = Spot::Kind::key,
                       .rect = at.frame.key(i),
                       .label = say(longer ? k.longer : k.word),
                       .enabled = k.enabled});
        if (i == 2) {
            for (std::size_t z = 0; z < size_room_.size(); ++z) {
                out.push_back({.id = kZoom + static_cast<int>(z),
                               .kind = Spot::Kind::key,
                               .rect = at.frame.zoom(z),
                               .label = z == 0 ? "+" : "-",
                               .enabled = size_room_[z]});
            }
        }
    }
    out.push_back({.id = kPlay,
                   .kind = Spot::Kind::key,
                   .rect = at.frame.go(),
                   .label = say({"Play", "Spielen"}),
                   .enabled = work().advice().kind != editor::Advice::Kind::stop});
}

// ---- what only this page does
// -----------------------------------------------------------------------------------------

void EditorScreen::show_view(ConsoleView view) {
    place_->view = view;
    first_line_ = 0;
    const Places at = console_places();
    if (view == ConsoleView::words && at.area.w > 0) {
        put_focus(kArea);
        return;
    }
    if (chosen_task() == nullptr) {
        place_->task = plan().tasks.empty() ? std::string{} : plan().tasks.front().id;
        place_->field = FieldKind::none;
    }
    if (view == ConsoleView::map && at.map.w > 0) {
        put_focus(kMap);
        return;
    }
    // The first field of the goals, else a card for the first goal.
    const std::vector<Spot> all = spots();
    const auto field = std::ranges::find_if(all, [](const Spot& s) { return s.id >= kHandGoal; });
    put_focus(field != all.end() ? field->id : kCard);
}

// Page Up and Page Down: the next part, round the end.
void EditorScreen::next_view(int by) {
    const Places at = console_places();
    const int first = at.map.w > 0 && at.tabs.size() != 3 ? 1 : 0, count = 3 - first;
    const int now = std::max(static_cast<int>(place_->view), first) - first;
    show_view(static_cast<ConsoleView>(first + (now + by + count) % count));
}

// Zoom, another window or another setting: the part the keys are at stays in sight, and in a text its cursor.
void EditorScreen::canvas_changed() {
    if (!console_) {
        return;  // the guide is a box and shows the same on every canvas
    }
    seen_star_ = -1;
    keep_in_sight();
    if (console_places().area.w > 0) {
        show_cursor();
    }
}

void EditorScreen::keep_in_sight() {
    const auto seen = [&] {
        const std::vector<Spot> all = spots();
        return std::ranges::find(all, place_->focus, &Spot::id) != all.end();
    };
    if (seen()) {
        return;
    }
    if (const int id = place_->focus; console_) {
        const bool goals = (id >= kLess && id < kCard + static_cast<int>(editor::kCards)) || id >= kHandGoal;
        place_->view = id == kMap                                          ? ConsoleView::map
                       : id == kArea || (id >= kWhich && id <= kWhich + 1) ? ConsoleView::words
                       : goals                                             ? ConsoleView::goals
                                                                           : place_->view;
    }
    if (!seen()) {
        step_focus(1);
    }
}

void EditorScreen::to_the_map() {
    if (console_ && console_places().map.w == 0) {
        place_->view = ConsoleView::map;
        put_focus(kMap);
    }
}

Transition EditorScreen::press_console(int id) {
    if (id >= kTab && id < kTab + 3) {
        show_view(static_cast<ConsoleView>(id - kTab));
    } else if (id == kZoom || id == kZoom + 1) {
        // The app makes the canvas anew and says what is left then (own_size_room).
        const auto end = static_cast<std::size_t>(id - kZoom);
        if (size_room_[end]) {
            place_->finer += end == 0 ? -1 : 1;
            OPENMOO2_LOG_DEBUG("ui", "campaign editor: {} steps finer", place_->finer);
        }
    } else if (id == kHelp && art_ && art_->metal && art_->metal->help) {
        return Transition::push(std::make_unique<HelpBoxScreen>(
            art_->metal->help, say({"All at once", "Alles zugleich"}),
            say({"In the middle is the map of your campaign: click a star to choose it for a goal. The goals are "
                 "sentences, and their bright words can be changed. The words are what the player reads at the start "
                 "and after the victory. The line below the map says what is missing. A right click explains "
                 "everything else.",
                 "In der Mitte liegt die Karte deiner Kampagne: Klicke einen Stern an, um ihn für ein Ziel zu wählen. "
                 "Die Ziele sind Sätze, ihre hellen Wörter lassen sich ändern. Der Text ist das, was der Spieler am "
                 "Anfang und nach dem Sieg liest. Die Zeile unter der Karte sagt, was fehlt. Ein Rechtsklick erklärt "
                 "alles andere."})));
    }
    return Transition::stay();
}

}  // namespace openmoo2::ui
