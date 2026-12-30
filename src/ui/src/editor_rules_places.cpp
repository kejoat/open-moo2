// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Where everything on the page "goals and events" stands (editor_rules.hpp), its spots, its sentences in lines, and
// what the lists offer.
#include "editor_rules_places.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <utility>

#include "editor_places.hpp"
#include "openmoo2/editor/rule_edit.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/editor_chart.hpp"

namespace openmoo2::ui {

using namespace editor_parts;
using namespace editor_rules;
using namespace editor_spot;
using namespace rules_spot;
using editor::EventCard;
using editor::Form;
using editor::FormGroup;
using editor::LineKind;
using editor::Rule;
using editor::RuleKind;
using editor::RuleLine;
using editor::Slot;
using editor::SlotKind;

namespace {

// The columns of the panel, as on the other large pages; the sentences need a little more than the chart.
std::int32_t panel_of(std::int32_t width) {
    if (width < kConsoleMiddle) {
        return 0;
    }
    const std::int32_t more = access_look().large_boxes ? std::min((width - kConsoleMiddle) / 4, 40) : 0;
    if (width < kConsoleWide) {
        return (352 + more + (width - kConsoleMiddle) / 4) / 2 * 2;
    }
    return 2 * std::clamp(width / 5 + 40 + more, 370 + more, 640) + kColumnGap;
}

constexpr std::array<FormGroup, 7> kGroups{FormGroup::time,    FormGroup::places,  FormGroup::empires, FormGroup::ships,
                                           FormGroup::battles, FormGroup::science, FormGroup::story};
constexpr std::array<Bilingual, 7> kGroupNames{{{"Time", "Zeit"},
                                                {"Places", "Orte"},
                                                {"Empires", "Reiche"},
                                                {"Ships", "Schiffe"},
                                                {"Battles", "Schlachten"},
                                                {"Knowledge and spies", "Wissen und Spione"},
                                                {"The story", "Die Geschichte"}}};

struct GoalCard {
    std::string_view form;
    Bilingual title;
};
// The eight cards of the simple view.
constexpr std::array<GoalCard, 8> kGoalCards{
    {{"owns_systems", {"Hold star systems", "Sternsysteme halten"}},
     {"owns_star", {"Settle or take a star", "Einen Stern besiedeln oder erobern"}},
     {"eliminated", {"Destroy an empire", "Ein Reich vernichten"}},
     {"treaty", {"Make a treaty", "Einen Vertrag schließen"}},
     {"turn_reached", {"Survive for some time", "Eine Zeit lang durchhalten"}},
     {"treasury", {"Save money", "Geld sparen"}},
     {"technology", {"Know a technology", "Eine Technologie kennen"}},
     {"ships_at", {"Bring ships to a star", "Schiffe zu einem Stern bringen"}}}};
constexpr std::array<Bilingual, editor::kEventCards> kEventNames{
    {{"The player reads a message", "Der Spieler liest eine Nachricht"},
     {"Help arrives: ships", "Hilfe kommt: Schiffe"},
     {"An attack on the home", "Ein Angriff auf die Heimat"},
     {"A new goal appears", "Ein neues Ziel erscheint"},
     {"The player gets money", "Der Spieler bekommt Geld"},
     {"The player learns something", "Der Spieler lernt etwas"},
     {"War breaks out", "Krieg bricht aus"},
     {"The time is over: defeat", "Die Zeit ist um: Niederlage"}}};

// Whether the row has these letters, whatever their size.
bool has_letters(std::string_view text, std::string_view wanted) {
    // In small letters, the umlauts too: in UTF-8 a large one is 0xC3 and a byte 0x20 below that of the small one.
    const auto small = [](std::string_view words) {
        std::string out{words};
        for (std::size_t i = 0; i < out.size(); ++i) {
            const auto c = static_cast<unsigned char>(out[i]);
            const bool umlaut =
                i > 0 && static_cast<unsigned char>(out[i - 1]) == 0xC3 && (c == 0x84 || c == 0x96 || c == 0x9C);
            if (umlaut || (c >= 'A' && c <= 'Z')) {
                out[i] = static_cast<char>(c + 0x20);
            }
        }
        return out;
    };
    return wanted.empty() || small(text).find(small(wanted)) != std::string::npos;
}

}  // namespace

// ---- places ---------------------------------------------------------------------------------------------------------

Places MapRulesScreen::places() const {
    Places out;
    const RulesPlace& p = place_->rules;
    const render::Size canvas{std::max(canvas_width(), kScreenSize.w), std::max(canvas_height(), kScreenSize.h)};
    out.frame = {canvas, panel_of(canvas.w)};
    const ReadingFont font(letters_of(canvas));
    const std::int32_t pitch = font.pitch();
    out.font = font;
    out.row_pitch = pitch + 3;
    const bool narrow = out.frame.panel == 0, wide = canvas.w >= kConsoleWide;

    render::Rect work = out.frame.work();
    const std::int32_t status = 2 * pitch + 6;
    out.status = {work.x, work.y + work.h - status, work.w, status};
    const std::int32_t in_status = out.status.y + (status - kButtonHeight) / 2;
    constexpr std::int32_t kWide = 130, kNarrow = 96;
    out.repair = {work.x + work.w - kEdge - kWide, in_status, kWide, kButtonHeight};
    out.show_me = {out.repair.x - 14 - kNarrow, in_status, kNarrow, kButtonHeight};
    out.list_all = {out.show_me.x - 14 - kListWidth, in_status, kListWidth, kButtonHeight};
    work.h -= status;

    render::Rect side = narrow ? work : out.frame.side();
    out.saved = {side.x + (wide ? (side.w - kColumnGap) / 2 : side.w) - kEdge, side.y + 5};
    if (narrow) {
        for (std::int32_t i = 0; i < 3; ++i) {
            out.tabs.push_back({side.x + kEdge + i * 118, side.y + 5, 112, kButtonHeight});
        }
        // The line at the bottom needs its room for the sentence.
        out.list_all = {out.tabs.back().x + out.tabs.back().w + 14, side.y + 5, kListWidth, kButtonHeight};
        work.y += kHeadingRows + 6;
        work.h -= kHeadingRows + 6;
        side = work;
    } else {  // the lamp's word stands in the row of the heading
        side.y += 3;
        side.h -= 3;
    }
    // What is asked while something is chosen from a list stands in the list; so the list comes into sight for it.
    const Tab tab = taking() ? Tab::list : p.tab;
    const bool map = !narrow || tab == Tab::map, list = !narrow || tab == Tab::list;
    const bool sentence = narrow ? tab == Tab::sentence : wide || !taking();

    // How a field is answered: the question, then a number, a name or a text.
    constexpr std::int32_t kAnswerRows = 72;
    const std::int32_t question = 2 * pitch + 4, answer = question + std::max(kAnswerRows, 3 * pitch + 6 + 24);
    const auto answer_in = [&](render::Rect box) {
        out.answer = box;
        const std::int32_t y = box.y + question, right = box.x + box.w - kSocket;
        out.less = {box.x + kSocket, y, 36, kButtonHeight};
        out.more = {out.less.x + 134, y, 36, kButtonHeight};
        out.by_level = {right - 120, y, 120, kButtonHeight};
        const std::int32_t third = (box.w - 8) / 3;
        for (std::int32_t i = 0; i < 3; ++i) {
            out.levels[static_cast<std::size_t>(i)] = {box.x + i * (third + 4), y + 27, third, 17};
        }
        out.share = {box.x + kSocket, y + 26, 164, kButtonHeight};
        out.name = {box.x, y, std::min(22 * font.width("n") + 8, box.w - 80), pitch + 4};
        const std::int32_t rows = std::max((box.y + box.h - 26 - y - 6) / pitch, 1);
        out.text_rows = static_cast<std::size_t>(rows);
        out.text = {box.x, y, box.w, rows * pitch + 6};
        out.drop = {right - 120, box.y + box.h - kButtonHeight - 3, 120, kButtonHeight};
        out.open_list = {box.x + kSocket, out.drop.y, 120, kButtonHeight};
    };

    constexpr std::int32_t kAddsRow = kButtonHeight + 8, kTimeRows = 46;
    if (map) {
        render::Rect box = work;
        if (!narrow) {
            box.h -= kAddsRow;
            out.adds_row = {work.x + kEdge, box.y + box.h, work.w - 2 * kEdge, kAddsRow};
        } else if (!place_of_field().empty()) {  // a star is asked for: its question and its name stay in sight
            box.h -= answer;
            answer_in({work.x + kEdge, box.y + box.h, work.w - 2 * kEdge, answer});
        }
        box.h -= kTimeRows;
        out.time = {box.x, box.y + box.h, box.w, kTimeRows};
        out.map = box;
    }
    const auto list_in = [&](render::Rect box) {
        out.heading = {box.x + kEdge, box.y, box.w - 2 * kEdge, kButtonHeight + 2};
        out.close = {box.x + box.w - kEdge - 80 - kSocket, box.y + 1, 80, kButtonHeight};
        const std::int32_t top = box.y + kButtonHeight + 6;
        const std::int32_t rows = std::max((box.y + box.h - top - 4) / out.row_pitch, 1);
        out.list = {box.x + kEdge, top, box.w - 2 * kEdge, rows * out.row_pitch};
    };
    const auto sentence_in = [&](render::Rect box) {
        constexpr std::int32_t kButtons = 2 * (kButtonHeight + 6) + 4;
        const std::int32_t left = box.x + kEdge, room = box.w - 2 * kEdge;
        answer_in({left, box.y + box.h - answer, room, answer});
        const std::int32_t top = box.y + box.h - answer - kButtons;
        const std::int32_t three = (room - 2 * kSocket - 2 * 14) / 3;
        for (std::int32_t i = 0; i < 3; ++i) {
            out.line_buttons[static_cast<std::size_t>(i)] = {left + kSocket + i * (three + 14), top + 2, three,
                                                             kButtonHeight};
        }
        // What is done with the line: out, not, group, up, down.
        constexpr std::int32_t kSmall = 26, kGap = 12;
        const std::int32_t each = (room - 2 * kSocket - 2 * kSmall - 4 * kGap) / 3;
        std::int32_t x = left + kSocket;
        for (std::size_t i = 3; i < kLineButtons; ++i) {
            const std::int32_t width = i < 6 ? each : kSmall;
            out.line_buttons[i] = {x, top + 2 + kButtonHeight + 6, width, kButtonHeight};
            x += width + kGap;
        }
        out.sentences = {left, box.y, room, top - box.y - 4};
    };
    if (wide) {
        const std::int32_t column = (side.w - kColumnGap) / 2;
        list_in({side.x, side.y, column, side.h});
        sentence_in({side.x + column + kColumnGap, side.y, side.w - column - kColumnGap, side.h});
    } else if (narrow) {
        if (list) {
            render::Rect box = work;
            if (!taking()) {
                box.h -= kAddsRow;
                out.adds_row = {work.x + kEdge, box.y + box.h, work.w - 2 * kEdge, kAddsRow};
            }
            list_in(box);
        } else if (sentence) {
            sentence_in(work);
        }
    } else if (taking()) {
        list_in(side);
    } else {
        // As many rows as there are, at least three, and never more than leaves the sentences their room.
        const auto count = static_cast<std::int32_t>(std::min<std::size_t>(rows().size(), 100));
        const std::int32_t head = kButtonHeight + 10;
        const std::int32_t most = std::max((side.h - answer - 190 - head) / out.row_pitch, 3);
        const std::int32_t height = head + std::clamp(count, 3, most) * out.row_pitch;
        list_in({side.x, side.y, side.w, height});
        sentence_in({side.x, side.y + height, side.w, side.h - height});
    }
    if (out.adds_row.w > 0) {
        constexpr std::int32_t kLabel = 62, kGap = 14;
        const std::int32_t count = p.extended ? 4 : 2;
        const std::int32_t width =
            std::min((out.adds_row.w - kLabel - kSocket - (count - 1) * kGap) / count, p.extended ? 126 : 150);
        for (std::int32_t i = 0; i < count; ++i) {
            out.adds[static_cast<std::size_t>(i)] = {out.adds_row.x + kLabel + i * (width + kGap), out.adds_row.y + 4,
                                                     width, kButtonHeight};
        }
    }
    return out;
}

// ---- the time line --------------------------------------------------------------------------------------------------

int MapRulesScreen::turns_shown() const {
    int last = 0;
    for (const Rule& r : rules()) {
        last = std::max({last, r.turn, r.until});
    }
    // A turn far beyond every game (only by hand) has its mark at the end of the line, with its number beside it
    // (#2202).
    constexpr int kFewest = 40, kMost = 9999;
    return std::max(kFewest, (std::min(last, kMost) * 11 / 10 + 9) / 10 * 10);
}

namespace {
constexpr std::int32_t kTimeLeft = 26, kTimeRight = 26, kMarkSize = 9;
}  // namespace

std::int32_t MapRulesScreen::turn_at(const Places& at, int turn) const {
    const std::int64_t room = at.time.w - kTimeLeft - kTimeRight;
    return at.time.x + kTimeLeft +
           static_cast<std::int32_t>(room * std::clamp(turn, 0, turns_shown()) / std::max(turns_shown(), 1));
}
int MapRulesScreen::turn_under(const Places& at, std::int32_t x) const {
    const std::int64_t room = std::max(at.time.w - kTimeLeft - kTimeRight, 1);
    const std::int64_t shown = turns_shown(), from = x - at.time.x - kTimeLeft;
    return static_cast<int>(std::clamp<std::int64_t>((from * shown + room / 2) / room, 1, shown));
}

std::vector<MapRulesScreen::Mark> MapRulesScreen::marks(const Places& at) const {
    std::vector<Mark> out;
    if (at.time.w == 0) {
        return out;
    }
    const std::vector<Rule>& all = rules();
    const std::int32_t line = at.time.y + at.time.h - 16;
    for (std::size_t i = 0; i < all.size(); ++i) {
        const bool limit = all[i].ref.kind == RuleKind::goal;
        const bool moves = dragging_ && drag_turn_ && place_->rules.rule == all[i].ref;
        const int turn = moves ? *drag_turn_ : limit ? all[i].until : all[i].turn;
        if (turn <= 0) {
            continue;
        }
        const std::int32_t x = turn_at(at, turn) - kMarkSize / 2;
        // Those of one turn stand above each other, as far as there is room.
        std::int32_t y = line - kMarkSize - 1;
        for (const Mark& m : out) {
            if (m.rect.x < x + kMarkSize && x < m.rect.x + m.rect.w && y - kMarkSize - 1 > at.time.y) {
                y = std::min(y, m.rect.y - kMarkSize);
            }
        }
        out.push_back({i, {x, std::max(y, at.time.y + 2), kMarkSize, kMarkSize}, limit});
    }
    return out;
}

std::optional<render::Rect> MapRulesScreen::mark_rect(const editor::RuleRef& rule) const {
    for (const Mark& m : marks(places())) {
        if (rules()[m.rule].ref == rule) {
            return m.rect;
        }
    }
    return std::nullopt;
}

// ---- what the lists offer -------------------------------------------------------------------------------------------

const std::vector<Rule>& MapRulesScreen::rules() const {
    return shown().rules;
}

const std::vector<MapRulesScreen::Row>& MapRulesScreen::rows() const {
    Shown& s = const_cast<Shown&>(shown());  // NOLINT(cppcoreguidelines-pro-type-const-cast) a cache of this screen
    const RulesPlace& p = place_->rules;
    std::string of = std::format("{} {} {} {} {}", s.version, static_cast<int>(p.open), p.extended, p.find, s.german);
    if (taking()) {
        of += editor::path_text(p.line) + editor::path_text(p.part) + p.member +
              (p.rule ? std::format(" {} {}", static_cast<int>(p.rule->kind), p.rule->number) : std::string{});
    }
    if (s.rows_of != of) {
        s.rows.clear();
        s.choices.clear();
        if (!taking()) {
            rows_of_rules(s.rows);
        } else if (p.open == Open::value) {
            s.choices = [&] {
                const Field f = open_field();
                return f.slot != nullptr && f.part != nullptr
                           ? editor::choices_for(work().document(), station(), p.part, *f.slot, said_names_, german())
                           : std::vector<editor::RuleChoice>{};
            }();
            rows_of_choices(s.rows);
        } else {
            rows_of_cards(s.rows);
        }
        s.rows_of = std::move(of);
    }
    return s.rows;
}

void MapRulesScreen::rows_of_rules(std::vector<Row>& out) const {
    constexpr std::array<Bilingual, 4> kHeadings{{{"Goals", "Ziele"},
                                                  {"What loses the map", "Was die Karte verliert"},
                                                  {"Events", "Ereignisse"},
                                                  {"At the start", "Am Anfang"}}};
    const std::vector<Rule>& all = rules();
    std::optional<RuleKind> last;
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (last != all[i].ref.kind) {
            last = all[i].ref.kind;
            out.push_back({.text = say(kHeadings[static_cast<std::size_t>(*last)]), .heading = true, .enabled = false});
        }
        out.push_back({.text = all[i].short_words, .number = i});
    }
}

void MapRulesScreen::rows_of_choices(std::vector<Row>& out) const {
    const std::vector<editor::RuleChoice>& all = shown_->choices;
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (has_letters(all[i].words, place_->rules.find)) {
            out.push_back({.text = all[i].words, .on = all[i].on, .number = i});
        }
    }
}

void MapRulesScreen::rows_of_cards(std::vector<Row>& out) const {
    const RulesPlace& p = place_->rules;
    const editor::RuleEdit edit{work().document(), station(), galaxy()};
    std::vector<Row> found;
    const auto offer = [&](std::string text, std::size_t number, bool enabled) {
        if (has_letters(text, p.find)) {
            found.push_back({.text = std::move(text), .enabled = enabled, .number = number});
        }
    };
    const auto under = [&](const std::string& heading) {  // the rows found so far get their heading
        if (!found.empty()) {
            out.push_back({.text = heading, .heading = true, .enabled = false});
            std::ranges::move(found, std::back_inserter(out));
            found.clear();
        }
    };
    const auto forms = [&](const std::vector<Form>& all, bool simple) {
        for (std::size_t g = 0; g < kGroups.size(); ++g) {
            for (std::size_t i = 0; i < all.size(); ++i) {
                if (all[i].group == kGroups[g] && (!simple || all[i].simple)) {
                    offer(said(all[i].title), i, edit.why_not(all[i]).en.empty());
                }
            }
            under(say(kGroupNames[g]));
        }
    };
    switch (p.open) {
        case Open::goal:
            if (p.extended) {
                forms(editor::condition_forms(), false);
                break;
            }
            for (const GoalCard& card : kGoalCards) {
                const Form* form = editor::condition_form(card.form);
                offer(say(card.title), static_cast<std::size_t>(form - editor::condition_forms().data()),
                      edit.why_not(*form).en.empty());
            }
            std::ranges::move(found, std::back_inserter(out));
            break;
        case Open::event:
            for (std::size_t i = 0; i < kEventNames.size(); ++i) {
                offer(say(kEventNames[i]), kEventCardRow + i, true);
            }
            if (!p.extended) {
                std::ranges::move(found, std::back_inserter(out));
                break;
            }
            under(say({"Ready-made", "Fertige"}));
            forms(editor::effect_forms(), false);
            break;
        case Open::defeat:
            forms(editor::condition_forms(), false);
            break;
        case Open::condition:
            forms(editor::condition_forms(), !p.extended);
            break;
        case Open::start:
            forms(editor::effect_forms(), false);
            break;
        case Open::effect:
            forms(editor::effect_forms(), !p.extended);
            break;
        case Open::more: {
            const std::vector<Extra> all = extras();
            for (const bool whole : {false, true}) {
                for (std::size_t i = 0; i < all.size(); ++i) {
                    if (all[i].whole == whole) {
                        offer(said(all[i].slot->add), i, true);
                    }
                }
                under(whole ? say({"For all of it", "Für das Ganze"}) : say({"For this line", "Für diese Zeile"}));
            }
            break;
        }
        case Open::none:
        case Open::value:
            break;
    }
}

std::vector<MapRulesScreen::Extra> MapRulesScreen::extras() const {
    std::vector<Extra> out;
    const Rule* rule = chosen();
    if (rule == nullptr) {
        return out;
    }
    const auto add = [&](const Form& form, const editor::Path& part, bool whole) {
        const JsonValue* v = in_map(part);
        for (const Slot& slot : form.slots) {
            if (v != nullptr && v->is_object() && slot.optional && !slot.add.en.empty() &&
                v->find(slot.member) == nullptr && (place_->rules.extended || slot.simple)) {
                out.push_back({&slot, part, whole});
            }
        }
    };
    if (const RuleLine* line = chosen_line();
        line != nullptr && (line->kind == LineKind::condition || line->kind == LineKind::effect)) {
        const JsonValue* v = in_map(line->part);
        const bool asks = line->kind == LineKind::condition;
        const JsonValue* name = v != nullptr ? v->find(asks ? "is" : "do") : nullptr;
        const Form* form = name == nullptr || !name->is_string() ? nullptr
                           : asks                                ? editor::condition_form(name->string)
                                                                 : editor::effect_form(name->string);
        if (form != nullptr) {
            add(*form, line->part, false);
        }
    }
    if (rule->ref.kind != RuleKind::start) {
        add(rule->ref.kind == RuleKind::goal     ? editor::goal_form()
            : rule->ref.kind == RuleKind::defeat ? editor::defeat_form()
                                                 : editor::event_form(),
            rule->at, true);
    }
    return out;
}

std::optional<render::Rect> MapRulesScreen::row_rect(std::size_t row) const {
    const Places at = places();
    const std::size_t first = first_row();
    const std::int32_t seen = at.list.h / std::max(at.row_pitch, 1);
    if (at.list.w == 0 || row < first || row >= first + static_cast<std::size_t>(seen) || row >= rows().size()) {
        return std::nullopt;
    }
    return render::Rect{at.list.x, at.list.y + static_cast<std::int32_t>(row - first) * at.row_pitch, at.list.w,
                        at.row_pitch};
}

// ---- the sentences --------------------------------------------------------------------------------------------------

const Flow& MapRulesScreen::flow(const Places& at) const {
    Shown& s = const_cast<Shown&>(shown());  // NOLINT(cppcoreguidelines-pro-type-const-cast) a cache of this screen
    const Rule* rule = chosen();
    std::string of = std::format("{} {} {} {}", s.version, at.sentences.w, at.font->height(), s.german) +
                     (rule != nullptr ? editor::path_text(rule->at) : "-");
    if (s.flow_of == of) {
        return s.flow;
    }
    s.flow_of = std::move(of);
    Flow& out = s.flow;
    out = {};
    if (rule == nullptr) {
        return out;
    }
    const ReadingFont& font = *at.font;
    constexpr std::int32_t kSpace = 5, kInField = 4, kHandleRoom = 18, kStep = 14, kDeepest = 5, kScrollBar = 8;
    const std::int32_t pitch = font.pitch() + 5, right = at.sentences.w - kScrollBar;
    std::int32_t y = 0;
    for (std::size_t l = 0; l < rule->lines.size(); ++l) {
        const RuleLine& line = rule->lines[l];
        const bool head = line.kind == LineKind::head;
        const std::int32_t left = (head ? 0 : kHandleRoom) + std::min(line.depth, kDeepest) * kStep;
        const std::int32_t top = y;
        std::int32_t x = left;
        const auto put = [&](std::int32_t w) {
            if (x > left && x + w > right) {
                x = left + (head ? 0 : kSpace);
                y += pitch;
            }
            const render::Point corner{x, y};
            x += w + kSpace;
            return corner;
        };
        for (std::size_t i = 0; i < line.pieces.size(); ++i) {
            const editor::RulePiece& piece = line.pieces[i];
            if (piece.slot != nullptr) {
                const std::int32_t w = std::min(font.width(piece.text) + 2 * kInField, right - left - kSpace);
                const render::Point corner = put(w);
                out.fields.push_back({l, i, {corner.x, corner.y, w, font.pitch() + 3}});
                continue;
            }
            for (std::size_t from = 0; from < piece.text.size();) {
                const std::size_t to = std::min(piece.text.find(' ', from), piece.text.size());
                std::string word = piece.text.substr(from, to - from);
                from = to + 1;
                if (word.empty()) {
                    continue;
                }
                const std::int32_t w = font.width(word);
                // A comma or a colon stands close to what is before it.
                if (word == "," || word == ":" || word == ".") {
                    x -= kSpace - 1;
                    out.words.push_back({{x, y + 1}, std::move(word), false, head});
                    x += w + kSpace;
                    continue;
                }
                const render::Point corner = put(w);
                out.words.push_back({{corner.x, corner.y + 1}, std::move(word), line.kind == LineKind::by_hand, head});
            }
        }
        y += pitch;
        if (!head) {
            out.handles.push_back({l, {std::min(line.depth, kDeepest) * kStep, top + 1, 14, font.pitch()}, y});
        }
        y += head ? 0 : 2;
    }
    out.bottom = y;
    return out;
}

void MapRulesScreen::sentence_spots(std::vector<Spot>& out, const Places& at, bool all) const {
    const Rule* rule = chosen();
    if (rule == nullptr) {
        return;
    }
    const Flow& f = flow(at);
    const std::int32_t scroll = place_->rules.scroll;
    const auto moved = [&](render::Rect r) {
        return render::Rect{r.x + at.sentences.x, r.y + at.sentences.y - scroll, r.w, r.h};
    };
    const auto seen = [&](const render::Rect& r) {
        return r.y >= at.sentences.y && r.y + r.h <= at.sentences.y + at.sentences.h;
    };
    // In the order of the lines: the line itself, then its fields.
    std::size_t field = 0;
    const auto fields_of = [&](std::size_t line) {
        for (; field < f.fields.size() && f.fields[field].line == line; ++field) {
            const Flow::FieldAt& at_field = f.fields[field];
            const editor::RulePiece& piece = rule->lines[line].pieces[at_field.piece];
            const render::Rect r = moved(at_field.rect);
            if (all || seen(r)) {
                const auto [part, member] = field_at(line, at_field.piece);
                out.push_back({.id = kRuleField + static_cast<int>(field),
                               .kind = Spot::Kind::field,
                               .rect = r,
                               .label = piece.text,
                               .on = member == place_->rules.member && part == place_->rules.part});
            }
        }
    };
    std::size_t handle = 0;
    for (std::size_t l = 0; l < rule->lines.size(); ++l) {
        if (handle < f.handles.size() && f.handles[handle].line == l) {
            const render::Rect r = moved(f.handles[handle++].rect);
            if (all || seen(r)) {
                out.push_back({.id = kHandle + static_cast<int>(l),
                               .kind = Spot::Kind::lamp,
                               .rect = r,
                               .label = {},
                               .on = chosen_line() == &rule->lines[l]});
            }
        }
        fields_of(l);
    }
}

// The part of the file a field stands in, and its name there.
std::pair<editor::Path, std::string> MapRulesScreen::field_at(std::size_t line, std::size_t piece) const {
    const RuleLine& l = chosen()->lines[line];
    const Slot& slot = *l.pieces[piece].slot;
    editor::Path part = l.part;
    if (&slot == &editor::join_slot()) {  // the word stands in front of the second one, but it is that of the group
        part = {l.outer.begin(), l.outer.end() - 2};
    }
    return {std::move(part), std::string{slot.member}};
}

// ---- spots ----------------------------------------------------------------------------------------------------------

std::vector<MapRulesScreen::Spot> MapRulesScreen::spots() const {
    return make_spots(false);
}

std::vector<MapRulesScreen::Spot> MapRulesScreen::make_spots(bool all) const {
    std::vector<Spot> out;
    const Places at = places();
    constexpr std::array<Bilingual, 3> kTabs{{{"Map", "Karte"}, {"List", "Liste"}, {"Chosen one", "Gewähltes"}}};
    const Tab tab = taking() ? Tab::list : place_->rules.tab;
    for (std::size_t i = 0; i < at.tabs.size(); ++i) {
        out.push_back({.id = kRulesTab + static_cast<int>(i),
                       .rect = at.tabs[i],
                       .label = say(kTabs[i]),
                       .on = static_cast<std::size_t>(tab) == i,
                       .enabled = i != 2 || chosen() != nullptr});
    }
    if (at.map.w > 0) {
        out.push_back({.id = kMap, .kind = Spot::Kind::map, .rect = at.map, .enabled = galaxy() != nullptr});
        out.push_back({.id = kTimeLine, .kind = Spot::Kind::map, .rect = at.time});
    }
    adds_spots(out, at);
    if (at.list.w > 0) {
        out.push_back(
            {.id = taking() ? kPick : kList, .kind = Spot::Kind::map, .rect = at.list, .enabled = !rows().empty()});
        if (taking()) {
            out.push_back({.id = kClosePick, .rect = at.close, .label = say({"Close", "Zurück"})});
        }
    }
    if (at.sentences.w > 0 && !taking()) {
        sentence_spots(out, at, all);
        line_spots(out, at);
    }
    if (at.answer.w > 0 && !taking()) {
        answer_spots(out, at);
    }
    status_spots(out, at);
    key_spots(out, at);
    return out;
}

void MapRulesScreen::adds_spots(std::vector<Spot>& out, const Places& at) const {
    constexpr std::array<Bilingual, kAddKinds> kNames{
        {{"Goal", "Ziel"}, {"Event", "Ereignis"}, {"Defeat", "Niederlage"}, {"At the start", "Am Anfang"}}};
    std::array<std::size_t, kAddKinds> count{};
    for (const Rule& r : rules()) {
        ++count[static_cast<std::size_t>(r.ref.kind)];
    }
    // In the order of the buttons; how much there can be of each.
    constexpr std::array<RuleKind, kAddKinds> kKinds{RuleKind::goal, RuleKind::event, RuleKind::defeat,
                                                     RuleKind::start};
    constexpr std::array<std::size_t, kAddKinds> kMost{editor::kMostRuleGoals, editor::kMostRuleEvents,
                                                       editor::kMostRuleDefeats, 2};
    for (std::size_t i = 0; i < kNames.size(); ++i) {
        if (at.adds_row.w > 0 && at.adds[i].w > 0) {
            out.push_back({.id = kAddRule + static_cast<int>(i),
                           .rect = at.adds[i],
                           .label = say(kNames[i]),
                           .enabled = count[static_cast<std::size_t>(kKinds[i])] < kMost[i]});
        }
    }
}

// What can be added to the chosen one, and what is done with its line.
void MapRulesScreen::line_spots(std::vector<Spot>& out, const Places& at) const {
    const Rule* rule = chosen();
    if (rule == nullptr) {
        return;
    }
    const RuleLine* line = chosen_line();
    const bool extended = place_->rules.extended, readable = in_map(rule->at) != nullptr;
    const bool asks = line != nullptr && !line->outer.empty() && line->outer.size() > 2 &&
                      line->outer[2] == editor::Step{std::string{"when"}};
    const bool part = line != nullptr && line->outer.size() > rule->at.size() && line->kind != LineKind::head &&
                      line->kind != LineKind::extras;
    const auto* number = part ? std::get_if<std::size_t>(&line->outer.back()) : nullptr;
    const JsonValue* list = number != nullptr ? in_map({line->outer.begin(), line->outer.end() - 1}) : nullptr;
    const std::size_t count = list != nullptr ? list->items.size() : 0;
    struct Button {
        int id;
        Bilingual word;
        bool shown, enabled;
    };
    const std::array<Button, kLineButtons> buttons{
        {{kAddCondition, {"Condition", "Bedingung"}, true, readable && rule->ref.kind != RuleKind::start},
         {kAddEffect,
          {"What happens", "Wirkung"},
          extended || rule->ref.kind == RuleKind::event,
          readable && rule->ref.kind != RuleKind::defeat},
         {kAddMore, {"More ...", "Mehr ..."}, true, !extras().empty()},
         {kLineOut, {"Line out", "Zeile weg"}, true, part},
         {kTurnRound, {"Not", "Nicht"}, extended, part && asks},
         {kGroup, {"Group", "Gruppe"}, extended, part && asks},
         {kUp, {"", ""}, extended, number != nullptr && *number > 0},
         {kDown, {"", ""}, extended, number != nullptr && *number + 1 < count}}};
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        if (buttons[i].shown) {
            out.push_back({.id = buttons[i].id,
                           .rect = at.line_buttons[i],
                           .label = say(buttons[i].word),
                           .enabled = buttons[i].enabled});
        }
    }
}

void MapRulesScreen::answer_spots(std::vector<Spot>& out, const Places& at) const {
    const Field f = open_field();
    if (f.slot == nullptr || f.part == nullptr) {
        return;
    }
    const bool extended = place_->rules.extended;
    const bool number = f.slot->kind == SlotKind::amount || f.slot->kind == SlotKind::whole;
    const bool narrow_map = at.sentences.w == 0;  // only the star and its name
    // What the simple view cannot change has no answers there; "All the same" alone leads back to one number.
    const bool closed = !extended && !field_is_simple(f);
    if (closed && !(number && editor::number_in(*f.part, *f.slot).levels)) {
        return;
    }
    if (number) {
        const editor::RuleNumber n = editor::number_in(*f.part, *f.slot);
        if (!closed) {
            out.push_back({.id = kLess, .rect = at.less, .label = "-"});
            out.push_back({.id = kMore, .rect = at.more, .label = "+"});
        }
        if (f.slot->kind == SlotKind::amount && (extended || n.levels)) {
            out.push_back({.id = kByLevel,
                           .rect = at.by_level,
                           .label = n.levels ? say({"All the same", "Alle gleich"}) : say({"By level", "Je Stufe"})});
        }
        if (n.levels) {
            constexpr std::array<Bilingual, 3> kLevels{{{"easy", "leicht"}, {"normal", "normal"}, {"hard", "schwer"}}};
            for (std::size_t i = 0; i < kLevels.size(); ++i) {
                out.push_back({.id = kLevel + static_cast<int>(i),
                               .kind = Spot::Kind::lamp,
                               .rect = at.levels[i],
                               .label = std::format("{} {}", say(kLevels[i]), n.values[i]),
                               .on = place_->rules.level == i});
            }
        } else if (f.slot->share && (extended || n.share)) {
            out.push_back(
                {.id = kShare,
                 .rect = at.share,
                 .label = n.share ? say({"A number", "Eine Anzahl"}) : say({"% of the start", "% des Anfangs"})});
        }
    } else if (f.slot->kind == SlotKind::text || f.slot->kind == SlotKind::note) {
        out.push_back({.id = kTextField, .kind = Spot::Kind::area, .rect = at.text});
    } else if (typed_of(f)) {
        out.push_back({.id = kNameField, .kind = Spot::Kind::text, .rect = at.name});
    }
    if (!number && f.slot->kind != SlotKind::text && f.slot->kind != SlotKind::note) {
        out.push_back({.id = kOpenList, .rect = at.open_list, .label = say({"Choose ...", "Wählen ..."})});
    }
    if (f.slot->optional && !f.slot->add.en.empty() && f.value != nullptr && !narrow_map) {
        out.push_back({.id = kDropField, .rect = at.drop, .label = say({"Leave it out", "Weglassen"})});
    }
}

void MapRulesScreen::status_spots(std::vector<Spot>& out, const Places& at) const {
    if (work().lamp() == editor::Work::Lamp::outside) {
        out.push_back({.id = kTakeIt, .rect = at.show_me, .label = say({"Take it", "Nehmen"})});
        out.push_back({.id = kRepair, .rect = at.repair, .label = say({"Keep mine", "Meine behalten"})});
        return;
    }
    const std::vector<editor::Point> all = points();
    if (!work().points().empty()) {  // of the whole campaign
        render::Rect list = at.list_all;
        // A narrow line keeps its room for the sentence: without a repair the button stands in the place of that one.
        constexpr std::int32_t kNarrowLine = 300;
        const bool repairs = note_.empty() && !all.empty() &&
                             all[std::min(point_, all.size() - 1)].repair != editor::Point::Repair::none;
        if (list.y >= at.status.y && list.x - at.status.x < kNarrowLine && !repairs) {
            list.x = at.repair.x + at.repair.w - list.w;
        }
        out.push_back({.id = chart_spot::kListAll, .rect = list, .label = say(kListWord)});
    }
    if (!note_.empty() || all.empty()) {
        return;
    }
    const editor::Point& p = all[std::min(point_, all.size() - 1)];
    if (!p.at.empty() || !p.task.empty() || all.size() > 1 || can_show(work(), work().target_of(p))) {
        out.push_back({.id = chart_spot::kShowMe, .rect = at.show_me, .label = say({"Show me", "Zeigen"})});
    }
    if (p.repair != editor::Point::Repair::none) {
        out.push_back({.id = kRepair, .rect = at.repair, .label = said(p.button)});
    }
}

void MapRulesScreen::key_spots(std::vector<Spot>& out, const Places& at) const {
    struct LargeKey {
        int id;
        Bilingual word;
        bool enabled;
    };
    const bool extended = place_->rules.extended;
    const std::array<LargeKey, kConsoleKeys> keys{
        {{kBack, {"Back", "Zurück"}, true},
         {kUndo, {"Undo", "Rückgängig"}, !work().undo_name().empty()},
         {kRedo, {"Redo", "Erneut"}, !work().redo_name().empty()},
         {kRemoveTask, {"Remove", "Entfernen"}, chosen() != nullptr && !taking()},
         {kExtended, extended ? Bilingual{"Simple", "Einfach"} : Bilingual{"Extended", "Erweitert"}, true},
         {kHelp, {"Help", "Hilfe"}, true}}};
    for (std::size_t i = 0; i < keys.size(); ++i) {
        out.push_back({.id = keys[i].id,
                       .kind = Spot::Kind::key,
                       .rect = at.frame.key(i),
                       .label = say(keys[i].word),
                       .enabled = keys[i].enabled});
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
    const std::vector<editor::Point>& all = work().points();
    out.push_back({.id = kPlay,
                   .kind = Spot::Kind::key,
                   .rect = at.frame.go(),
                   .label = say({"Play", "Spielen"}),
                   .enabled = all.empty() || all.front().kind != editor::Advice::Kind::stop});
}

}  // namespace openmoo2::ui
