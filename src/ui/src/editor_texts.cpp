// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The table of all texts of a campaign in two languages: where it stands, what a click or a key does, and what is said
// (editor_texts.hpp). The drawing is in editor_texts_draw.cpp.
#include "openmoo2/ui/editor_texts.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <limits>
#include <utility>

#include "editor_places.hpp"
#include "editor_texts_places.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/editor/named_texts.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/editor_chart.hpp"
#include "openmoo2/ui/editor_check.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {

using namespace editor_parts;
using namespace editor_spot;
using namespace editor_texts;
using namespace texts_spot;
using check_spot::kBefore;
using check_spot::kNextPoint;
using editor::Advice;
using Lamp = editor::Work::Lamp;

namespace {

constexpr int kNoteTicks = 4 * ScreenStack::kTicksPerSecond;
constexpr int kLookOutsideTicks = 2 * ScreenStack::kTicksPerSecond;

render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}
std::size_t letters(std::string_view text) {
    return static_cast<std::size_t>(
        std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));
}

}  // namespace

TextsScreen::TextsScreen(std::shared_ptr<const EditorArt> art, std::shared_ptr<const EditorNames> names,
                         std::shared_ptr<EditorDesk> desk, Language language, EditorHost host)
    : art_(std::move(art)),
      names_(std::move(names)),
      desk_(std::move(desk)),
      place_(&desk_->place),
      language_(language),
      host_(std::move(host)),
      backdrop_(std::make_unique<Backdrop>()),
      large_letters_(access_look().large_boxes) {
    const auto aim = std::exchange(place_->aim, std::nullopt);
    if (aim) {
        place_->texts.other = aim->member;
    }
    if (place_->focus == 0) {
        place_->edit = TextEdit{};
        place_->focus = kTexts;
    }
    keep_in_sight();
    show_row();
    if (aim) {  // the text that is meant, else the first without a version: ready to be written
        const auto& rows = table().rows;
        const auto meant = std::ranges::find(rows, aim->text_key, &editor::TextRow::key);
        if (!aim->text_key.empty() && meant != rows.end()) {
            choose(static_cast<std::size_t>(meant - rows.begin()));
            put_focus(kOtherText);
        } else {
            next_missing(true);
        }
    }
    OPENMOO2_LOG_DEBUG("ui", "campaign editor: the table of {} texts", table().rows.size());
}

TextsScreen::~TextsScreen() = default;

std::optional<OwnSize> TextsScreen::own_size() const {
    return OwnSize{kConsoleLeast, place_->finer};
}
void TextsScreen::own_size_room(bool larger, bool finer, std::int32_t steps) {
    size_room_ = {larger, finer};
    place_->finer = steps;
}

// ---- the table ------------------------------------------------------------------------------------------------------

const editor::TextTable& TextsScreen::table() const {
    std::pair now{work().version(), place_->texts.other};
    if (read_ != now) {
        table_ = work().text_table(place_->texts.other);
        read_ = std::move(now);
    }
    return table_;
}

std::size_t TextsScreen::chosen() const {
    const std::size_t count = table().rows.size();
    return count == 0 ? 0 : std::min(place_->texts.row, count - 1);
}

const editor::TextRow* TextsScreen::row() const {
    return table().rows.empty() ? nullptr : &table().rows[chosen()];
}

// "The gate: page 2"; what belongs to no station only says what it is.
std::string TextsScreen::station_of(const editor::TextRow& row) const {
    return std::format("{}: {}", row.title.empty() ? say({"Campaign", "Kampagne"}) : row.title, said(row.where));
}

// ---- places ---------------------------------------------------------------------------------------------------------

Places TextsScreen::places() const {
    Places out;
    const render::Size canvas{std::max(canvas_width(), kScreenSize.w), std::max(canvas_height(), kScreenSize.h)};
    out.frame = {canvas, 0};
    const ReadingFont font(letters_of(canvas));
    out.font = font;
    const std::int32_t pitch = font.pitch();

    render::Rect work = out.frame.work();
    const std::int32_t status = 2 * pitch + 6;
    out.status = {work.x, work.y + work.h - status, work.w, status};
    const std::int32_t in_status = out.status.y + (status - kButtonHeight) / 2;
    constexpr std::int32_t kButton = 110;
    out.take = {work.x + work.w - kEdge - kButton, in_status, kButton, kButtonHeight};
    out.write = {out.take.x - 14 - kButton, in_status, kButton, kButtonHeight};
    work.h -= status;

    out.heading = {work.x + kEdge, work.y + 8};
    out.saved = {work.x + work.w - kEdge, work.y + 5};
    out.other = {work.x + work.w - kEdge - 260, work.y + 4, 120, kButtonHeight};

    // The two fields at the bottom, side by side, as high as a third of the page allows.
    const std::int32_t inner = work.w - 2 * kEdge, half = (inner - kColumnGap) / 2;
    out.field_rows = static_cast<std::size_t>(std::clamp((work.h / 3 - 6) / pitch, 4, 14));
    const std::int32_t field = static_cast<std::int32_t>(out.field_rows) * pitch + 6;
    const std::int32_t top = work.y + work.h - kEdge - field, label = pitch + 4;
    for (std::int32_t i = 0; i < 2; ++i) {
        const std::int32_t x = work.x + kEdge + i * (half + kColumnGap);
        out.fields[static_cast<std::size_t>(i)] = {x, top, half, field};
        out.labels[static_cast<std::size_t>(i)] = {x, top - label, half, label};
    }
    out.begin = {out.fields[1].x + kSocket, out.fields[1].y + kSocket, std::min(half - 2 * kSocket, 200),
                 kButtonHeight};

    out.list = {work.x + kEdge, work.y + kHeadingRows + 4 + label, inner,
                out.labels[0].y - 4 - (work.y + kHeadingRows + 4 + label)};
    out.row = pitch + 4;
    constexpr std::int32_t kBar = 8, kGap = 8;
    const std::int32_t words = (inner - kBar) * (canvas.w >= kConsoleMiddle ? 38 : 34) / 100;
    const std::int32_t place = inner - kBar - 2 * words;
    out.columns = {out.list.x + 5, out.list.x + place, out.list.x + place + words};
    // With one language its texts have the room of both.
    out.widths = {place - 5 - kGap, (table().other.empty() ? 2 * words : words) - kGap, words - kGap};
    return out;
}

std::size_t TextsScreen::fit(const Places& at) const {
    return static_cast<std::size_t>(std::max(at.list.h / at.row, 1));
}

std::optional<render::Rect> TextsScreen::row_rect(std::size_t row) const {
    const Places at = places();
    const std::size_t first = place_->texts.first;
    if (row < first || row >= std::min(table().rows.size(), first + fit(at))) {
        return std::nullopt;
    }
    return render::Rect{at.list.x, at.list.y + static_cast<std::int32_t>(row - first) * at.row, at.list.w, at.row};
}

// ---- spots ----------------------------------------------------------------------------------------------------------

std::vector<TextsScreen::Spot> TextsScreen::spots() const {
    const Places at = places();
    const editor::TextTable& all = table();
    std::vector<Spot> out;
    if (editor::languages_of(work().document()).size() > 2) {
        out.push_back({.id = kOther, .rect = at.other, .label = said(editor::language_name(all.other))});
    }
    out.push_back({.id = kTexts, .kind = Spot::Kind::map, .rect = at.list, .enabled = !all.rows.empty()});
    if (const editor::TextRow* r = row(); r != nullptr) {
        const auto field = [&](int id, bool main) {
            const TypedField f = field_of(main, at);
            out.push_back({.id = id, .kind = f.lines ? Spot::Kind::area : Spot::Kind::text, .rect = f.rect});
        };
        field(kMainText, true);
        if (!all.other.empty()) {
            field(kOtherText, false);
        }
    }
    if (const std::string fresh = editor::language_to_begin(work().document()); all.other.empty() && !fresh.empty()) {
        out.push_back(
            {.id = kBegin, .rect = at.begin, .label = std::format("+ {}", said(editor::language_name(fresh)))});
    }
    if (work().lamp() == Lamp::outside) {
        out.push_back({.id = kChooseVersion, .rect = at.take, .label = say(editor_parts::kChooseWord)});
    } else if (!all.other.empty()) {
        out.push_back({.id = kWrite, .rect = at.write, .label = say({"Write table", "Schreiben"})});
        out.push_back({.id = kTake, .rect = at.take, .label = say({"Read table", "Einlesen"})});
    }

    struct LargeKey {
        int id;
        Bilingual word;
        bool enabled;
    };
    const std::array<LargeKey, kConsoleKeys> keys{{{kBack, {"Back", "Zurück"}, true},
                                                   {kUndo, {"Undo", "Rückgängig"}, !work().undo_name().empty()},
                                                   {kRedo, {"Redo", "Erneut"}, !work().redo_name().empty()},
                                                   {kBefore, {"Up", "Hinauf"}, chosen() > 0},
                                                   {kNextPoint, {"Down", "Hinab"}, chosen() + 1 < all.rows.size()},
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
    const std::vector<editor::Point>& points = work().points();
    out.push_back({.id = kPlay,
                   .kind = Spot::Kind::key,
                   .rect = at.frame.go(),
                   .label = say({"Play", "Spielen"}),
                   .enabled = points.empty() || points.front().kind != Advice::Kind::stop});
    return out;
}

// ---- texts ----------------------------------------------------------------------------------------------------------

bool TextsScreen::takes_text() const noexcept {
    return place_->focus == kMainText || place_->focus == kOtherText;
}

std::optional<TextsScreen::Typed> TextsScreen::typed() const {
    const editor::TextRow* r = takes_text() ? row() : nullptr;
    if (r == nullptr || (place_->focus == kOtherText && table().other.empty())) {
        return std::nullopt;
    }
    const bool main = place_->focus == kMainText;
    return Typed{.main = main, .text = main ? r->words : r->other, .limit = editor::limit_of(*r, main)};
}

TypedField TextsScreen::field_of(bool main, const Places& at) const {
    TypedField out{.rect = at.fields[main ? 0 : 1], .width = at.font->measure(), .pitch = at.font->pitch()};
    const editor::TextRow* r = row();
    // A text written by hand may have lines where the editor makes none.
    out.lines = r != nullptr &&
                (editor::limit_of(*r, main).lines || (main ? r->words : r->other).find('\n') != std::string::npos);
    if (out.lines) {
        out.rows = at.field_rows;
    } else {
        out.rect.h = at.font->pitch() + 4;
    }
    return out;
}

void TextsScreen::store(const Typed& t) {
    const editor::TextRow* r = row();
    if (r == nullptr) {
        return;
    }
    play_anyway_ = take_anyway_ = false;
    tell({});
    editor::Work& desk = *desk_->work;
    const editor::TextRow now = *r;  // the table is read anew by the change
    const editor::Words fault =
        t.main ? desk.type_row(say({"the words", "der Text"}), now, t.text)
               : desk.type_translation(say({"a translation", "eine Übersetzung"}), now.key, table().other, t.text);
    if (!fault.empty()) {
        tell(said(fault));
        return;
    }
    // A text that several parts share gets a name of its own with the first letter. The part that keeps the old one has
    // a line of its own from now on, perhaps above this one: the typing goes on in the same text.
    const auto& rows = table().rows;
    const auto same = std::ranges::find_if(rows, [&](const editor::TextRow& other) {
        return other.named == now.named && (!now.named.empty() || other.key == now.key);
    });
    const auto at = static_cast<std::size_t>(same - rows.begin());
    if (t.main && same != rows.end() && at != chosen()) {
        place_->texts.row = at;
        show_row();
    }
}

void TextsScreen::show_cursor() {
    if (const auto t = typed()) {
        if (const TypedField field = field_of(t->main, places()); field.lines) {
            field.show_cursor(t->text, place_->edit, place_->texts.first_line);
        }
    }
}

// ---- what is said ---------------------------------------------------------------------------------------------------

void TextsScreen::tell(std::string text, int times) {
    take_anyway_ = false;  // the sentence that asks is gone
    note_ = std::move(text);
    note_ticks_ = note_.empty() ? 0 : times * kNoteTicks;
}

std::string TextsScreen::status() const {
    if (!note_.empty()) {
        return note_;
    }
    if (work().lamp() == Lamp::outside) {
        return say(editor_parts::kTwoVersions);
    }
    if (work().lamp() == Lamp::not_saved) {
        return said(work().why());
    }
    const editor::TextTable& all = table();
    if (all.other.empty()) {
        return say({"The campaign has one language: every player reads it. A second one is an offer.",
                    "Die Kampagne hat eine Sprache: Jeder Spieler liest sie. Eine zweite ist ein Angebot."});
    }
    const std::string language = said(editor::language_name(all.other));
    const std::size_t missing = all.missing();
    return missing == 0 ? std::format("{}: {}", language, say({"every text is there.", "Jeder Text ist da."}))
                        : std::format("{}: {} {} {} {}", language, missing, say({"of", "von"}), all.rows.size(),
                                      say({"texts are missing.", "Texten fehlen."}));
}

// ---- going round ----------------------------------------------------------------------------------------------------

void TextsScreen::put_focus(int id) {
    const int before = std::exchange(place_->focus, id);
    if (before != id) {
        desk_->work->finish_typing();
    } else if (takes_text()) {
        return;
    }
    place_->edit = TextEdit{};
    if (const auto t = typed()) {
        if (field_of(t->main, places()).lines) {
            place_->texts.first_line = 0;
            show_cursor();
        } else {  // one line begins with everything marked
            place_->edit.put(t->text, 0, false);
            place_->edit.put(t->text, t->text.size(), true);
        }
    }
}

void TextsScreen::choose(std::size_t row) {
    if (row == chosen() && row == place_->texts.row) {
        show_row();
        return;
    }
    desk_->work->finish_typing();
    place_->texts.row = std::min(row, table().rows.empty() ? std::size_t{0} : table().rows.size() - 1);
    place_->texts.first_line = 0;
    show_row();
    if (takes_text()) {  // the field stays, with the text of another row
        put_focus(std::exchange(place_->focus, kTexts));
    }
}

void TextsScreen::walk(std::int64_t by) {
    const auto count = static_cast<std::int64_t>(table().rows.size());
    if (count > 0) {
        choose(
            static_cast<std::size_t>(std::clamp<std::int64_t>(static_cast<std::int64_t>(chosen()) + by, 0, count - 1)));
    }
}

void TextsScreen::show_row() {
    const std::size_t rows = fit(places()), count = table().rows.size(), now = chosen();
    std::size_t& first = place_->texts.first;
    first = std::clamp(first, now + 1 > rows ? now + 1 - rows : std::size_t{0}, now);
    first = std::min(first, count > rows ? count - rows : std::size_t{0});
}

// F8: the next text without a version in the other language, round the end; its field is ready.
void TextsScreen::next_missing(bool from_first) {
    const editor::TextTable& all = table();
    if (all.other.empty()) {
        return;
    }
    const std::size_t count = all.rows.size();
    for (std::size_t n = from_first ? 0 : 1; n <= count && count > 0; ++n) {
        const std::size_t at = from_first ? n % count : (chosen() + n) % count;
        if (!all.rows[at].there && !all.rows[at].optional) {
            choose(at);
            put_focus(kOtherText);
            keys_ = true;
            return;
        }
    }
    tell({});
}

void TextsScreen::step_focus(int by) {
    const std::vector<Spot> all = spots();
    const auto count = static_cast<int>(all.size());
    int at = static_cast<int>(std::ranges::find(all, place_->focus, &Spot::id) - all.begin());
    if (at == count) {
        at = by > 0 ? -1 : 0;
    }
    for (int n = 0; n < count; ++n) {
        at = (at + by + count) % count;
        if (all[static_cast<std::size_t>(at)].enabled) {
            put_focus(all[static_cast<std::size_t>(at)].id);
            return;
        }
    }
}

// The nearest spot in the direction of an arrow; what lies beside the way counts three times.
bool TextsScreen::move_focus(int right, int down) {
    const std::vector<Spot> all = spots();
    const auto from = std::ranges::find(all, place_->focus, &Spot::id);
    if (from == all.end()) {
        step_focus(1);
        return true;
    }
    const render::Point a = middle(from->rect);
    std::int32_t least = std::numeric_limits<std::int32_t>::max();
    int best = 0;
    for (const Spot& s : all) {
        const render::Point b = middle(s.rect);
        const std::int32_t along = (b.x - a.x) * right + (b.y - a.y) * down;
        const std::int32_t beside = std::abs((b.x - a.x) * down) + std::abs((b.y - a.y) * right);
        if (s.id != from->id && s.enabled && along > 2 && along + 3 * beside < least) {
            least = along + 3 * beside;
            best = s.id;
        }
    }
    if (best != 0) {
        put_focus(best);
    }
    return best != 0;
}

// The keys never stand on what is not shown now.
void TextsScreen::keep_in_sight() {
    const std::vector<Spot> all = spots();
    const auto at = std::ranges::find(all, place_->focus, &Spot::id);
    if (at == all.end() || !at->enabled) {
        put_focus(table().rows.empty() ? kBack : kTexts);
    }
}

void TextsScreen::canvas_changed() {
    other_opens();
    keep_in_sight();
    show_row();
    show_cursor();
}
void TextsScreen::follow_look() {
    const bool large = access_look().large_boxes;
    if (std::exchange(large_letters_, large) != large) {
        canvas_changed();
    }
}

// ---- what is done ---------------------------------------------------------------------------------------------------

Transition TextsScreen::change_screen(EditorPage page) {
    desk_->work->finish_typing();
    place_->from_check = false;
    place_->page = page;
    place_->focus = 0;
    return Transition::replace(open_editor_page(art_, names_, desk_, language_, host_));
}

Transition TextsScreen::back() {
    if (place_->from_check) {
        return change_screen(EditorPage::check);
    }
    // The page it was opened from may not know this campaign any more.
    const EditorPage from = place_->texts.from;
    const bool rules = from == EditorPage::rules && work().chart().find(place_->rules.station) != nullptr;
    const bool console = from == EditorPage::console && work().has_map();
    return change_screen(rules || console || from == EditorPage::check ? from : EditorPage::chart);
}

Transition TextsScreen::play() {
    editor::Work& desk = *desk_->work;
    desk.finish_typing();
    if (!desk.points().empty() && desk.points().front().kind == Advice::Kind::stop) {
        tell(said(desk.points().front().text));
        return Transition::stay();
    }
    // With two versions the own one is kept beside the other (#2888).
    if (!desk.rescue() && !std::exchange(play_anyway_, true)) {
        tell(say({"Not saved yet. Once more starts the test all the same; the editor goes on trying to save.",
                  "Noch nicht gespeichert. Noch einmal startet den Test trotzdem; der Editor versucht weiter zu "
                  "speichern."}));
        return Transition::stay();
    }
    return host_.play ? host_.play() : Transition::stay();
}

void TextsScreen::begin_language() {
    const std::string fresh = editor::language_to_begin(work().document());
    const auto did = desk_->work->begin_language(say({"a second language", "eine zweite Sprache"}), fresh);
    if (!did.fault.en.empty()) {
        tell(said(did.fault));
        return;
    }
    place_->texts.other = fresh;
    next_missing(true);
}

// The next language of a campaign with several.
void TextsScreen::other_language() {
    desk_->work->finish_typing();
    const std::vector<std::string> all = editor::languages_of(work().document());
    const auto now = std::ranges::find(all, table().other);
    const std::size_t at = now != all.end() ? static_cast<std::size_t>(now - all.begin()) : std::size_t{0};
    if (all.size() > 1) {
        place_->texts.other = all[at + 1 < all.size() ? at + 1 : 1];
    }
}

Transition TextsScreen::write_table() {
    constexpr std::size_t kMostPath = 60;  // letters; the end of a long one says more
    const auto file = desk_->work->write_table(table().other, german());
    if (!file) {
        tell(openmoo2::shortened(said(file.error()), 160), 3);
        return Transition::stay();
    }
    const std::string path = path_to_text(*file);
    tell(std::format("{} {}", say({"The table is here:", "Die Tabelle liegt hier:"}),
                     openmoo2::shortened(path, kMostPath)),
         4);
    if (!art_ || !art_->metal || !art_->metal->help) {
        return Transition::stay();
    }
    // All of the path, which has no room in the line at the bottom: a new line behind a folder where one is full.
    constexpr std::size_t kLine = 44;
    std::string lines;
    std::size_t length = 0;
    for (std::size_t from = 0; from < path.size();) {
        const std::size_t cut = path.find_first_of("/\\", from);
        const std::string part = path.substr(from, cut == std::string::npos ? cut : cut + 1 - from);
        if (length > 0 && length + letters(part) > kLine) {
            lines += '\n';
            length = 0;
        }
        lines += part;
        length += letters(part);
        from += part.size();
    }
    return Transition::push(std::make_unique<HelpBoxScreen>(
        art_->metal->help, say({"The table is written", "Die Tabelle ist geschrieben"}),
        std::format(
            "{}\n{}\n\n{}", say({"It lies here:", "Sie liegt hier:"}), lines,
            say({"Every spreadsheet program opens it. Put the finished one back in the same place, saved as CSV "
                 "UTF-8, and press READ TABLE.",
                 "Jede Tabellenkalkulation öffnet sie. Lege die fertige wieder an denselben Platz, gespeichert "
                 "als CSV UTF-8, und drücke EINLESEN."}))));
}

Transition TextsScreen::take_table() {
    const auto taken = desk_->work->take_table(say({"a table", "eine Tabelle"}), std::exchange(take_anyway_, false));
    if (!taken) {
        tell(openmoo2::shortened(said(taken.error()), 160), 3);
        return Transition::stay();
    }
    std::string words = taken->texts == 1
                            ? say({"1 text taken", "1 Text übernommen"})
                            : std::format("{} {}", taken->texts, say({"texts taken", "Texte übernommen"}));
    if (taken->replaced > 0) {  // perhaps the author has corrected them since the table was written
        words +=
            taken->texts == 1
                ? say({", in the place of another translation", ", anstelle einer anderen Übersetzung"})
                : std::format(
                      ", {} {}", taken->replaced,
                      say({"of them in the place of another translation", "davon anstelle einer anderen Übersetzung"}));
    }
    words += ".";
    if (taken->asked > 0) {  // it may be a table of another campaign, or one of before the original was changed
        words += std::format(" {} {}. {}", say({"Unchanged:", "Unverändert:"}), taken->asked,
                             say({"Reading the table once more replaces that.", "Noch einmal einlesen ersetzt das."}));
    }
    if (taken->left > 0) {
        words += std::format(" {} {}", taken->left, say({"not taken.", "nicht übernommen."}));
    }
    tell(words, 3);
    take_anyway_ = taken->asked > 0;
    keep_in_sight();
    show_row();
    if (taken->left == 0 && taken->replaced == 0 && taken->older == 0 && taken->asked == 0) {
        return Transition::stay();
    }
    // Which lines, and why: more than the line at the bottom can say.
    std::string why = words + "\n";
    if (taken->asked > 0) {
        why +=
            say({"Those have another translation already. The table may belong to another campaign or to older words.",
                 "Diese haben schon eine andere Übersetzung. Die Tabelle gehört vielleicht zu einer anderen Kampagne "
                 "oder zu älteren Worten."}) +
            "\n";
    }
    if (taken->replaced > 0) {
        why +=
            say({"Undo brings back the translations of before.", "Rückgängig holt die vorigen Übersetzungen zurück."}) +
            "\n";
    }
    if (taken->older > 0) {  // the translator had another original in front of them
        why +=
            std::format("{} {}.\n", say({"The original has changed since for", "Seither anders ist das Original bei"}),
                        taken->older);
    }
    constexpr std::size_t kMostTold = 6;
    for (std::size_t i = 0; i < std::min(taken->left_out.size(), kMostTold); ++i) {
        const auto& left = taken->left_out[i];
        why += std::format("{} {}: {}\n", say({"Line", "Zeile"}), left.line, openmoo2::shortened(said(left.why), 90));
    }
    if (taken->left > kMostTold) {
        why += std::format("{} {}", say({"and more:", "und weitere:"}), taken->left - kMostTold);
    }
    if (art_ && art_->metal && art_->metal->help) {
        return Transition::push(std::make_unique<HelpBoxScreen>(
            art_->metal->help, say({"The table is read", "Die Tabelle ist eingelesen"}), std::move(why)));
    }
    return Transition::stay();
}

Transition TextsScreen::press(int id) {
    editor::Work& desk = *desk_->work;
    play_anyway_ = play_anyway_ && id == kPlay;
    const bool answers = take_anyway_ && id == kTake;
    tell({});
    take_anyway_ = answers;  // tell() takes every question back
    const auto step_back = [&](bool done, std::string_view what, const std::string& step) {
        if (done) {
            place_->edit = TextEdit{};
            keep_in_sight();
            show_row();
            show_cursor();
            tell(std::format("{} {}", what, step));
        }
        return Transition::stay();
    };
    switch (id) {
        case kBack:
            return back();
        case kUndo: {
            const std::string step = desk.undo_name();
            return step_back(desk.undo(), say({"Taken back:", "Zurückgenommen:"}), step);
        }
        case kRedo: {
            const std::string step = desk.redo_name();
            return step_back(desk.redo(), say({"Done again:", "Wiederholt:"}), step);
        }
        case kZoom:
        case kZoom + 1:
            if (size_room_[static_cast<std::size_t>(id - kZoom)]) {
                place_->finer += id == kZoom ? -1 : 1;
            }
            return Transition::stay();
        case kBefore:
        case kNextPoint:
            walk(id == kBefore ? -1 : 1);
            keep_in_sight();
            return Transition::stay();
        case kHelp:
            if (const auto help = help_of(kTexts); help && art_ && art_->metal && art_->metal->help) {
                return Transition::push(std::make_unique<HelpBoxScreen>(art_->metal->help, help->first, help->second));
            }
            return Transition::stay();
        case kBegin:
            begin_language();
            return Transition::stay();
        case kOther:
            other_language();
            return Transition::stay();
        case kWrite:
            return write_table();
        case kTake:
            return take_table();
        case kTakeIt:
            if (const editor::Words fault = desk.take_outside(); !fault.empty()) {
                tell(said(fault));
            }
            keep_in_sight();
            show_row();
            return Transition::stay();
        case kChooseVersion:
            return editor_parts::ask_version(*desk_, host_);
        case kKeepMine:
            tell(said(desk.keep_mine()));
            keep_in_sight();
            return Transition::stay();
        case kPlay:
            return play();
        default:
            return Transition::stay();
    }
}

// ---- keys and mouse -------------------------------------------------------------------------------------------------

// A key inside one of the two texts; false = it is none of the text's.
bool TextsScreen::text_key(const InputEvent& e) {
    auto t = typed();
    if (!t) {
        return false;
    }
    if (e.key == Key::tab && place_->focus == kOtherText && !e.shift && chosen() + 1 < table().rows.size()) {
        walk(1);  // on to the next translation, as in any table
        return true;
    }
    const TypedField field = field_of(t->main, places());
    if (e.key == Key::enter && !field.lines) {
        walk(1);
        return true;
    }
    TextRule rule = t->limit.title ? title_rule(text_tools(), t->limit.letters)
                                   : own_text_rule(text_tools(), t->limit.letters, field.lines);
    if (t->limit.star) {                       // counted in letters, and only what a star's name can hold
        constexpr std::int32_t kWidest = 112;  // as in the guide: the game's own box takes no wider name
        rule.room = [most = t->limit.letters,
                     width = editor_places::measure(art_ ? art_->metal.get() : nullptr, TextLook{.font = 3})](
                        const std::string& text, std::size_t, std::string_view sign) {
            constexpr std::string_view kNot = "[]{}$#|";
            return letters(text) + letters(sign) <= most && kNot.find(sign) == std::string_view::npos &&
                   width(text) <= kWidest;
        };
    }
    const TextEdit::Did did = field.key(t->text, place_->edit, e, rule, text_tools());
    if (did == TextEdit::Did::changed) {
        store(*t);
    }
    if (did != TextEdit::Did::nothing) {
        show_cursor();
    }
    return did != TextEdit::Did::nothing;
}

Transition TextsScreen::key(const InputEvent& e) {
    if (held_) {  // the mouse holds a button: Escape lets go, everything else waits
        if (e.key == Key::escape) {
            other_opens();
        }
        return Transition::stay();
    }
    keys_ = true;
    if (e.key == Key::character && e.ctrl && !e.alt) {
        switch (e.character) {
            case 'z':
            case 'y':
                return press(e.character == 'y' || e.shift ? kRedo : kUndo);
            case '+':
            case '-':
                return press(e.character == '+' ? kZoom : kZoom + 1);
            default:
                break;  // copy and paste belong to the text
        }
    }
    if (e.key == Key::function) {
        constexpr int kHelpKey = 1, kPlayKey = 5, kListKey = 7, kNextKey = 8;
        if (e.number == kNextKey) {
            take_anyway_ = false;  // another matter: the question about the table is off
            next_missing();
        } else if (e.number == kListKey) {
            // From the check it is the way back; else the check leads to the page this one was opened from.
            if (!place_->from_check && place_->texts.from != EditorPage::check) {
                open_check(*desk_, place_->texts.from);
            }
            return change_screen(EditorPage::check);
        }
        return e.number == kHelpKey ? press(kHelp) : e.number == kPlayKey ? press(kPlay) : Transition::stay();
    }
    if (e.key == Key::escape) {
        if (takes_text()) {  // out of the text to the list, and only then away
            put_focus(kTexts);
            return Transition::stay();
        }
        return press(kBack);
    }
    if (takes_text()) {
        if (text_key(e)) {
            return Transition::stay();
        }
        if (e.key != Key::up && e.key != Key::down && e.key != Key::tab && e.key != Key::page_up &&
            e.key != Key::page_down) {
            return Transition::stay();
        }
    }
    const bool list = place_->focus == kTexts;
    const auto page = static_cast<std::int64_t>(fit(places()));
    constexpr std::int64_t kAll = 1'000'000;
    switch (e.key) {
        case Key::tab:
            step_focus(e.shift ? -1 : 1);
            return Transition::stay();
        case Key::page_up:
        case Key::page_down:
            walk(e.key == Key::page_down ? page : -page);
            return Transition::stay();
        case Key::home:
        case Key::end:
            walk(e.key == Key::end ? kAll : -kAll);
            return Transition::stay();
        case Key::up:
        case Key::down: {
            const int by = e.key == Key::down ? 1 : -1;
            if (list && (by > 0 ? chosen() + 1 < table().rows.size() : chosen() > 0)) {
                walk(by);
            } else {
                (void)move_focus(0, by);
            }
            return Transition::stay();
        }
        case Key::left:
        case Key::right:
            (void)move_focus(e.key == Key::right ? 1 : -1, 0);
            return Transition::stay();
        case Key::enter:
        case Key::space: {
            if (list) {
                put_focus(table().other.empty() ? kMainText : kOtherText);
                return Transition::stay();
            }
            const std::vector<Spot> all = spots();
            const auto at = std::ranges::find(all, place_->focus, &Spot::id);
            return at != all.end() && at->enabled ? press(at->id) : Transition::stay();
        }
        default:
            return Transition::stay();
    }
}

Transition TextsScreen::handle(const InputEvent& e) {
    follow_look();
    using Type = InputEvent::Type;
    if (e.type == Type::key_down) {
        return key(e);
    }
    if (e.type == Type::mouse_move) {
        keys_ = false;
    }
    // A text that is being marked, then the button that is held.
    const auto in_text = [&](const Typed& t) {
        const TypedField field = field_of(t.main, places());
        return place_->edit.mouse(e, field.rect, t.text, [&](render::Point at) {
            return field.place_at(t.text, place_->edit, place_->texts.first_line, at);
        });
    };
    if (const auto t = held_ ? std::nullopt : typed(); t && in_text(*t)) {
        show_cursor();
        return Transition::stay();
    }
    const std::vector<Spot> all = spots();
    const auto under = std::ranges::find_if(all, [&](const Spot& s) { return s.rect.contains(e.pos); });
    if (held_) {
        if (e.type == Type::mouse_move) {
            inside_ = under != all.end() && under->id == *held_;
        } else if (e.type == Type::mouse_up && e.button == MouseButton::left) {
            const int id = *std::exchange(held_, std::nullopt);
            inside_ = false;
            if (under != all.end() && under->id == id && under->enabled) {
                return press(id);
            }
        }
        return Transition::stay();
    }
    const Places at = places();
    if (e.type == Type::mouse_wheel) {
        if (at.list.contains(e.pos)) {
            const std::size_t rows = fit(at), count = table().rows.size();
            const auto last = static_cast<std::int64_t>(count > rows ? count - rows : std::size_t{0});
            place_->texts.first = static_cast<std::size_t>(
                std::clamp<std::int64_t>(static_cast<std::int64_t>(place_->texts.first) - 3 * e.wheel, 0, last));
        } else if (const auto t = typed()) {
            const TypedField field = field_of(t->main, at);
            const std::size_t count = field.lines ? field.all_lines(t->text).size() : std::size_t{1};
            const auto lowest =
                static_cast<std::int64_t>(count > at.field_rows ? count - at.field_rows : std::size_t{0});
            place_->texts.first_line = static_cast<std::size_t>(
                std::clamp<std::int64_t>(static_cast<std::int64_t>(place_->texts.first_line) - e.wheel, 0, lowest));
        }
        return Transition::stay();
    }
    if (e.type != Type::mouse_down) {
        return Transition::stay();
    }
    keys_ = false;
    if (e.button == MouseButton::right) {  // an explanation, and beside everything one page back
        if (const auto help = under != all.end() ? help_of(under->id) : std::nullopt;
            help && art_ && art_->metal && art_->metal->help) {
            return Transition::push(std::make_unique<HelpBoxScreen>(art_->metal->help, help->first, help->second));
        }
        if (under == all.end() && places().status.contains(e.pos)) {  // the whole sentence at the bottom
            if (auto box = editor_parts::sentence_box(art_.get(), german(), status())) {
                return Transition::push(std::move(box));
            }
        }
        return under == all.end() ? press(kBack) : Transition::stay();
    }
    if (e.button != MouseButton::left || under == all.end() || !under->enabled) {
        return Transition::stay();
    }
    if (under->id == kMainText || under->id == kOtherText) {
        // The line under the pointer stays there. Without the keyboard a text is shown from its beginning.
        const std::size_t first = place_->focus == under->id ? place_->texts.first_line : std::size_t{0};
        put_focus(under->id);
        place_->texts.first_line = first;
        if (const auto t = typed()) {
            (void)in_text(*t);
        }
        return Transition::stay();
    }
    if (under->id != kTexts) {
        held_ = under->id;
        inside_ = true;
        return Transition::stay();
    }
    const auto row = place_->texts.first + static_cast<std::size_t>((e.pos.y - at.list.y) / at.row);
    if (row >= table().rows.size() || !row_rect(row)) {
        return Transition::stay();
    }
    constexpr int kDouble = 2;
    const bool twice = e.clicks == kDouble && row == chosen();
    put_focus(kTexts);
    choose(row);
    if (twice) {
        put_focus(table().other.empty() ? kMainText : kOtherText);
    }
    return Transition::stay();
}

Transition TextsScreen::tick() {
    ++ticks_;
    if (note_ticks_ > 0 && --note_ticks_ == 0) {
        note_.clear();
        take_anyway_ = false;
    }
    desk_->work->tick(1000 / ScreenStack::kTicksPerSecond);
    if (const editor::Words note = desk_->work->take_note(); !note.empty()) {
        tell(said(note));
        // Nobody is taken out of a text he is writing.
        if (auto box = desk_->work->typing()
                           ? std::nullopt
                           : editor_parts::long_words(host_, say(editor_parts::kBoxTitle), said(note))) {
            return std::move(*box);
        }
    }
    if (ticks_ % static_cast<std::uint32_t>(kLookOutsideTicks) == 0) {
        desk_->work->look_outside();
    }
    auto version = editor_parts::on_two_versions(*desk_, host_, [this](int id) { return press(id); });
    return version ? std::move(*version) : Transition::stay();
}

ClickSound TextsScreen::click_sound(render::Point at) const {
    const std::vector<Spot> all = spots();
    const auto under = std::ranges::find_if(all, [&](const Spot& s) { return s.rect.contains(at); });
    if (under == all.end() || !under->enabled) {
        return ClickSound::none;
    }
    return under->kind == Spot::Kind::button || under->kind == Spot::Kind::key ? ClickSound::button : ClickSound::field;
}

bool TextsScreen::drag_from(render::Point press) const {
    const std::vector<Spot> all = spots();
    return std::ranges::any_of(all, [&](const Spot& s) {
        return (s.kind == Spot::Kind::text || s.kind == Spot::Kind::area) && s.rect.contains(press);
    });
}

void TextsScreen::other_opens() {
    place_->edit.end_drag();
    held_.reset();
    inside_ = false;
}

MarkFields TextsScreen::mark_fields() const {
    MarkFields out;
    const std::vector<Spot> all = spots();
    const auto at = std::ranges::find(all, place_->focus, &Spot::id);
    if (at != all.end() && (at->kind == Spot::Kind::button || at->kind == Spot::Kind::key)) {
        out.chosen = at->rect;  // the row of the list is lit itself, and a text has its cursor
        out.light = MarkLight::metal;
    }
    return out;
}

std::int64_t TextsScreen::shown_page() const {
    constexpr std::int64_t kOfPage = 64;  // far from the numbers of the other pages (MapRulesScreen::shown_page)
    return (static_cast<std::int64_t>(EditorPage::texts) + 1) * kOfPage;
}

std::optional<std::size_t> TextsScreen::stepped_line() const {
    const int at = place_->focus;
    const bool steps = at == kUndo || at == kRedo || at == kZoom || at == kZoom + 1 || at == kBefore ||
                       at == kNextPoint || at == kOther;
    return steps ? std::optional{static_cast<std::size_t>(at)} : std::nullopt;
}

// ---- explanations ---------------------------------------------------------------------------------------------------

std::optional<std::pair<std::string, std::string>> TextsScreen::help_of(int id) const {
    struct Help {
        int from, to;
        Bilingual title, text;
    };
    constexpr std::array kTexts_{
        Help{kTexts,
             kTexts,
             {"All texts", "Alle Texte"},
             {"Every text of your campaign, in the order of the story. Choose a line, and it stands below in both "
              "languages. Tab goes on to the next one while you translate. A second language is an offer: where a text "
              "is missing, the player reads the first.",
              "Jeder Text deiner Kampagne, in der Reihenfolge der Geschichte. Wähle eine Zeile, dann steht sie unten "
              "in beiden Sprachen. Beim Übersetzen führt Tab zum nächsten Text. Eine zweite Sprache ist ein Angebot: "
              "Wo ein Text fehlt, liest der Spieler die erste."}},
        Help{kMainText,
             kMainText,
             {"The first language", "Die erste Sprache"},
             {"The words your campaign has always. Every player whose language is missing reads them.",
              "Der Text, den deine Kampagne immer hat. Jeder Spieler liest ihn, dessen Sprache fehlt."}},
        Help{kOtherText,
             kOtherText,
             {"The other language", "Die andere Sprache"},
             {"Write the same here in the other language. Left empty, the text has no version in it.",
              "Schreibe hier dasselbe in der anderen Sprache. Bleibt das Feld leer, hat der Text keine Fassung in "
              "ihr."}},
        Help{
            kBegin,
            kBegin,
            {"A second language", "Eine zweite Sprache"},
            {"Your campaign offers this language, too. Nobody has to translate everything: what is missing is shown in "
             "the first language.",
             "Deine Kampagne bietet auch diese Sprache an. Niemand muss alles übersetzen: Was fehlt, erscheint in der "
             "ersten."}},
        Help{kOther,
             kOther,
             {"Another language", "Andere Sprache"},
             {"This campaign has several languages. Shows the next one beside the first.",
              "Diese Kampagne hat mehrere Sprachen. Zeigt die nächste neben der ersten."}},
        Help{kWrite,
             kWrite,
             {"Write the table", "Tabelle schreiben"},
             {"Writes all texts into a file that every spreadsheet program opens, for somebody who translates outside "
              "of the game. A small box says where it lies.",
              "Schreibt alle Texte in eine Datei, die jede Tabellenkalkulation öffnet, für jemanden, der außerhalb des "
              "Spiels übersetzt. Ein kleines Fenster sagt, wo sie liegt."}},
        Help{kTake,
             kTake,
             {"Read the table", "Tabelle einlesen"},
             {"Takes the translations out of that file. Put the finished one in its old place first, saved as CSV "
              "UTF-8. The first language stays as it is, an empty cell changes nothing, and Undo takes back one "
              "reading.",
              "Holt die Übersetzungen aus dieser Datei. Lege die fertige zuerst wieder an ihren alten Platz, "
              "gespeichert als CSV UTF-8. Die erste Sprache bleibt, wie sie ist, eine leere Zelle ändert nichts, und "
              "Rückgängig nimmt ein Einlesen zurück."}},
        Help{kBefore,
             kNextPoint,
             {"Up and down", "Hinauf und hinab"},
             {"To the text above or below. "
              "F8 goes to the next one without a version.",
              "Zum Text darüber oder darunter. "
              "F8 geht zum nächsten ohne Fassung."}},
        Help{kPlay,
             kPlay,
             {"Play it", "Spielen"},
             {"Starts your campaign from its beginning. A bar over the map leads back here. Nothing of it is saved. "
              "Medals, points and the card at the end come as for a player.",
              "Startet deine Kampagne von vorn. Eine Leiste über der Karte führt hierher zurück. Davon wird nichts "
              "gespeichert. Medaillen, Punkte und die Urkunde am Ende kommen wie beim Spieler."}},
        Help{kUndo,
             kUndo,
             {"Undo", "Rückgängig"},
             {"Takes back what you did last, step by step, up to a thousand times. Ctrl + Z does the same.",
              "Nimmt zurück, was du zuletzt getan hast, Schritt für Schritt, bis zu tausendmal. Strg + Z tut "
              "dasselbe."}},
        Help{kRedo,
             kRedo,
             {"Redo", "Erneut"},
             {"Does again what you have taken back. Ctrl + Y does the same.",
              "Tut wieder, was du zurückgenommen hast. Strg + Y tut dasselbe."}},
        Help{kZoom,
             kZoom + 1,
             {"Zoom", "Zoom"},
             {"Plus makes everything on this page larger, minus shows more of it. Ctrl + Plus and Ctrl + Minus do the "
              "same.",
              "Plus macht alles auf dieser Seite größer, Minus zeigt mehr davon. Strg + Plus und Strg + Minus tun "
              "dasselbe."}},
    };
    const auto found = std::ranges::find_if(kTexts_, [id](const Help& h) { return id >= h.from && id <= h.to; });
    if (found == kTexts_.end()) {
        return std::nullopt;
    }
    return std::pair{say(found->title), say(found->text)};
}

}  // namespace openmoo2::ui
