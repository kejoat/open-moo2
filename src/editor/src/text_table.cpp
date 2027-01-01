// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/text_table.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <utility>

#include "json_parts.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/named_texts.hpp"
#include "own_text.hpp"

namespace openmoo2::editor {

using namespace parts;

namespace {

constexpr std::size_t kNode = 3;  // campaign.json, nodes, its number

std::string_view member_at(const Path& path, std::size_t i) noexcept {
    const auto* word = i < path.size() ? std::get_if<std::string>(&path[i]) : nullptr;
    return word != nullptr ? std::string_view{*word} : std::string_view{};
}
std::size_t number_at(const Path& path, std::size_t i) noexcept {
    const auto* number = i < path.size() ? std::get_if<std::size_t>(&path[i]) : nullptr;
    return number != nullptr ? *number : std::size_t{0};
}

struct Place {
    std::string_view member, en, de;
    bool counted = false;  // "page 2"
};

}  // namespace

// Where a text stands, in the words of the editor.
Words where_words(const Path& named) {
    constexpr std::array<Place, 18> kPlaces{{{"title", "name", "Name"},
                                             {"result_lines", "page after the map", "Seite nach der Karte", true},
                                             {"card_lines", "card at the end", "Urkunde am Ende", true},
                                             {"summary", "description", "Beschreibung"},
                                             {"ruler", "ruler", "Herrscher"},
                                             {"steps", "page", "Seite", true},
                                             {"epilogue", "page", "Seite", true},
                                             {"options", "answer", "Antwort", true},
                                             {"text", "question", "Frage"},
                                             {"briefing", "before the map", "vor der Karte"},
                                             {"goals", "goal", "Ziel", true},
                                             {"failures", "defeat", "Niederlage", true},
                                             {"triggers", "event", "Ereignis", true},
                                             {"at_start", "at the start", "am Anfang"},
                                             {"places", "name of a star", "Name eines Sterns"},
                                             {"empires", "ruler", "Herrscher"},
                                             {"designs", "ships", "Schiffe"},
                                             {"guide", "guide", "Anleitung"}}};
    const std::string_view part = member_at(named, 1);
    if (part == "scenes") {
        return {std::format("talk {}", number_at(named, 2) + 1), std::format("Gespräch {}", number_at(named, 2) + 1)};
    }
    if (part == "variables") {  // the name of one the player sees (#2927)
        return {"count", "Zahl"};
    }
    if (part == "ranks") {
        return {std::format("rank {}", number_at(named, 2) + 1), std::format("Rang {}", number_at(named, 2) + 1)};
    }
    const std::size_t at = part == kStations ? kNode : 2;
    const auto place = std::ranges::find(kPlaces, member_at(named, at), &Place::member);
    if (place == kPlaces.end()) {
        return {"text", "Text"};
    }
    if (member_at(named, named.size() - 1) == "needs_text") {  // why an answer cannot be given
        const std::size_t number = number_at(named, at + 1) + 1;
        return {std::format("answer {}, why not", number), std::format("Antwort {}, warum nicht", number)};
    }
    if (!place->counted) {
        return {std::string{place->en}, std::string{place->de}};
    }
    const std::size_t number = number_at(named, at + 1) + 1;
    return {std::format("{} {}", place->en, number), std::format("{} {}", place->de, number)};
}

namespace {

// The words of a file, by their names. A campaign may have thousands of them, and find() looks at each member.
using Said = std::map<std::string_view, const std::string*>;
Said words_of(const Document& document, const std::string& file) {
    Said out;
    const JsonValue* tree = file.empty() ? nullptr : document.find({file});
    if (tree != nullptr) {
        for (const JsonMember& m : tree->members) {
            if (m.value.is_string()) {
                out.emplace(m.key, &m.value.string);
            }
        }
    }
    return out;
}

// The texts of the campaign, still without their words: what its parts name, in the order of the file, each with the
// second text a page of a guide may have; at the end what only a script may show.
std::vector<TextRow> rows_of(const Document& document) {
    std::vector<TextRow> out;
    std::vector<NamedText> texts = named_texts(document);
    out.reserve(texts.size());
    const bool script = document.find({std::string{campaign::kScriptFile}}) != nullptr;
    // Which texts are named and which are there: only a guide or a script asks for that, and it is a list of all.
    const bool asked = script || std::ranges::any_of(texts, &NamedText::guide);
    std::set<std::string, std::less<>> named;
    for (const NamedText& text : asked ? std::span{texts} : std::span<NamedText>{}) {
        named.insert(text.key);
    }
    const Said main = asked ? words_of(document, words_file_of(document)) : Said{};
    for (NamedText& text : texts) {
        TextRow row{.key = std::move(text.key), .named = std::move(text.named), .station = std::move(text.station)};
        row.where = where_words(row.named);
        row.star = text.star;
        const bool guide = text.guide;
        out.push_back(std::move(row));
        if (!guide) {
            continue;
        }
        // For a player who has the places marked with light (#2501). No part names it, and each may be missing.
        std::string light = out.back().key + std::string{campaign::kLightText};
        if (main.contains(light) && named.insert(light).second) {
            TextRow second{.key = std::move(light), .station = out.back().station};
            second.where = {"guide, with light", "Anleitung, mit Licht"};
            second.optional = true;
            out.push_back(std::move(second));
        }
    }
    // A script shows texts that no part of the campaign names, and only it knows which: so all the others.
    if (const JsonValue* file = document.find({words_file_of(document)}); file != nullptr && script) {
        for (const JsonMember& m : file->members) {
            if (m.value.is_string() && named.insert(m.key).second) {
                out.push_back({.key = m.key, .where = {"script", "Skript"}});
            }
        }
    }
    return out;
}

std::string id_of(const Document& document) {
    const JsonValue* package = document.find({std::string{kMain}, std::string{"package"}});
    return package != nullptr ? text_in(*package, "id") : std::string{};
}

// What the head of the second column says beside "where": the campaign the table was written for, and its main
// language. Who translates has no reason to touch it, and whatever stands there takes no line of the table.
constexpr std::string_view kWhere = "where";
struct Origin {
    std::string campaign{}, main{};
};
std::string head_of(const Origin& from) {
    return from.campaign.empty() ? std::string{kWhere} : std::format("{} ({}, {})", kWhere, from.campaign, from.main);
}
std::optional<Origin> origin_in(std::string_view head) {
    const std::string begin = std::format("{} (", kWhere);
    const std::size_t comma = head.rfind(", ");
    if (!head.starts_with(begin) || !head.ends_with(')') || comma == std::string_view::npos || comma < begin.size()) {
        return std::nullopt;
    }
    Origin out{.campaign = std::string{head.substr(begin.size(), comma - begin.size())},
               .main = std::string{head.substr(comma + 2, head.size() - comma - 3)}};
    return campaign::text_file_name(out.main).empty() ? std::nullopt : std::optional{std::move(out)};
}

// ---- cells ----

// Whether a spreadsheet program would run it, with any number of apostrophes in front (#2515): a table made from a
// stranger's campaign must be harmless there.
bool like_a_formula(std::string_view text) noexcept {
    const std::size_t at = text.find_first_not_of('\'');
    return at != std::string_view::npos && std::string_view{"=+-@\t\r"}.find(text[at]) != std::string_view::npos;
}
std::string guarded(std::string_view text) {
    return (like_a_formula(text) ? "'" : "") + std::string{text};
}
std::string bare(std::string text) {
    if (text.starts_with('\'') && like_a_formula(text)) {
        text.erase(0, 1);
    }
    return text;
}
void add_cell(std::string& out, std::string_view text) {
    out += '"';
    for (const char c : text) {
        out += c;
        if (c == '"') {
            out += '"';
        }
    }
    out += '"';
}

// A line of a file: its cells, and the number it begins with.
struct Line {
    std::uint32_t number = 1;
    std::vector<std::string> cells{};
};

// Reads line after line; a cell between quotation marks may have line breaks, which become "\n".
class Cells {
public:
    Cells(std::string_view text, char separator) : text_(text), separator_(separator) {}

    // nullopt = the end, or a mistake (fault()).
    std::optional<Line> next() {
        constexpr std::size_t kMostCells = 64;
        if (at_ >= text_.size() || fault_) {
            return std::nullopt;
        }
        Line line{.number = number_};
        for (;;) {
            if (line.cells.size() == kMostCells) {
                fault_ = Words{std::format("Line {} has more than {} columns.", line.number, kMostCells),
                               std::format("Zeile {} hat mehr als {} Spalten.", line.number, kMostCells)};
                return std::nullopt;
            }
            line.cells.push_back(cell());
            if (fault_) {
                return std::nullopt;
            }
            if (at_ < text_.size() && text_[at_] == separator_) {
                ++at_;
                continue;
            }
            (void)line_end();
            return line;
        }
    }
    [[nodiscard]] const std::optional<Words>& fault() const noexcept { return fault_; }

private:
    // Goes over a line break of any kind; false = there is none.
    bool line_end() {
        if (at_ >= text_.size() || (text_[at_] != '\r' && text_[at_] != '\n')) {
            return false;
        }
        at_ += text_[at_] == '\r' && at_ + 1 < text_.size() && text_[at_ + 1] == '\n' ? std::size_t{2} : std::size_t{1};
        ++number_;
        return true;
    }
    std::string cell() {
        std::string out;
        if (at_ >= text_.size() || text_[at_] != '"') {
            while (at_ < text_.size() && text_[at_] != separator_ && text_[at_] != '\r' && text_[at_] != '\n') {
                out += text_[at_++];
            }
            return out;
        }
        const std::uint32_t began = number_;
        ++at_;
        while (at_ < text_.size()) {
            if (text_[at_] == '"') {
                ++at_;
                if (at_ < text_.size() && text_[at_] == '"') {
                    out += text_[at_++];
                    continue;
                }
                if (at_ < text_.size() && text_[at_] != separator_ && text_[at_] != '\r' && text_[at_] != '\n') {
                    fault_ = Words{std::format("In line {} something stands behind a closing quotation mark.", number_),
                                   std::format("In Zeile {} steht etwas hinter einem schließenden "
                                               "Anführungszeichen.",
                                               number_)};
                }
                return out;
            }
            if (line_end()) {
                out += '\n';
            } else {
                out += text_[at_++];
            }
        }
        fault_ = Words{std::format("The quotation mark in line {} is never closed.", began),
                       std::format("Das Anführungszeichen in Zeile {} wird nie geschlossen.", began)};
        return out;
    }

    std::string_view text_;
    char separator_;
    std::size_t at_ = 0;
    std::uint32_t number_ = 1;
    std::optional<Words> fault_{};
};

// The sign between the cells: the one with which the first line has a cell "key". Its head for the place of a text has
// a comma of its own, and a program that writes semicolons puts no quotation marks round it (#2748). Without such a
// cell it is the first sign outside of quotation marks, '\0' = there is none.
char separator_in(std::string_view text) {
    constexpr std::array<char, 3> kSigns{';', '\t', ','};
    for (const char sign : kSigns) {
        const std::optional<Line> names = Cells{text, sign}.next();
        if (names && names->cells.size() > 1 && std::ranges::find(names->cells, "key") != names->cells.end()) {
            return sign;
        }
    }
    bool quoted = false;
    for (const char c : text) {
        if (c == '"') {
            quoted = !quoted;
        } else if (!quoted && std::ranges::find(kSigns, c) != kSigns.end()) {
            return c;
        } else if (!quoted && (c == '\r' || c == '\n')) {
            break;
        }
    }
    return '\0';
}

// The same text as far as a file can say it: every line break is one sign.
std::string one_break(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            i += i + 1 < text.size() && text[i + 1] == '\n' ? std::size_t{1} : std::size_t{0};
            out += '\n';
        } else {
            out += text[i];
        }
    }
    return out;
}

std::size_t letters_in(std::string_view text) {
    return static_cast<std::size_t>(
        std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));
}

// Why these words cannot be those of a text; empty = they can (the same rules as Texts::read of the game).
Words fault_of_words(std::string_view words, const TextRow* row) {
    if (letters_in(words) > campaign::kMaxTextLength) {
        return {std::format("the text is too long, at most {} letters are possible", campaign::kMaxTextLength),
                std::format("der Text ist zu lang, möglich sind höchstens {} Zeichen", campaign::kMaxTextLength)};
    }
    if (std::ranges::any_of(words,
                            [](char c) { return (static_cast<unsigned char>(c) < 0x20U && c != '\n') || c == 0x7F; })) {
        return {"the text has a sign that cannot be shown", "der Text hat ein Zeichen, das sich nicht zeigen lässt"};
    }
    if (row != nullptr && limit_of(*row).star && !campaign::star_name_fault(words, false).empty()) {
        return {std::format("a star needs a name of 1 to {} letters", campaign::kStarNameLetters),
                std::format("ein Stern braucht einen Namen mit 1 bis {} Buchstaben", campaign::kStarNameLetters)};
    }
    return {};
}

// A file of texts with new ones put in, each behind the one before it in the main language. What is there keeps its
// place.
JsonValue with_texts(const Document& document, const std::string& file,
                     const std::map<std::string, std::string>& fresh) {
    const JsonValue* old = document.find({file});
    const JsonValue* main = document.find({words_file_of(document)});
    JsonValue out;
    out.type = JsonValue::Type::object;
    std::map<std::string_view, std::size_t> there;  // the number of each that is there
    const std::vector<JsonMember> kNone;
    const std::vector<JsonMember>& members = old != nullptr ? old->members : kNone;
    for (std::size_t i = 0; i < members.size(); ++i) {
        there.emplace(members[i].key, i);
    }
    // By the place of the one before it: 0 = in front of all.
    std::vector<std::vector<std::string_view>> behind(members.size() + 1);
    std::size_t last = 0;
    std::set<std::string_view> placed;
    if (main != nullptr) {
        for (const JsonMember& m : main->members) {
            if (const auto at = there.find(m.key); at != there.end()) {
                last = at->second + 1;
            } else if (fresh.contains(m.key) && placed.insert(m.key).second) {
                behind[last].push_back(m.key);
            }
        }
    }
    for (const auto& [key, words] : fresh) {  // a text the main language lacks
        if (!there.contains(key) && placed.insert(key).second) {
            behind.back().push_back(key);
        }
    }
    const auto put_in = [&](std::size_t place) {
        for (const std::string_view key : behind[place]) {
            out.members.push_back({std::string{key}, text_value(fresh.find(std::string{key})->second)});
        }
    };
    put_in(0);
    for (std::size_t i = 0; i < members.size(); ++i) {
        out.members.push_back(members[i]);
        if (const auto now = fresh.find(members[i].key); now != fresh.end()) {
            out.members.back().value = text_value(now->second);
        }
        put_in(i + 1);
    }
    return out;
}

}  // namespace

// ---- the texts ------------------------------------------------------------------------------------------------------

std::size_t TextTable::missing() const noexcept {
    return other.empty() ? 0 : static_cast<std::size_t>(std::ranges::count_if(rows, [](const TextRow& r) {
        return !r.there && !r.optional;
    }));
}

TextTable read_text_table(const Document& document, const Chart& chart, std::string_view other) {
    TextTable out;
    const std::vector<std::string> languages = languages_of(document);
    if (languages.empty()) {
        return out;
    }
    out.campaign = id_of(document);
    out.main = languages.front();
    const auto wanted = std::ranges::find(languages.begin() + 1, languages.end(), other);
    out.other = wanted != languages.end() ? *wanted : languages.size() > 1 ? languages[1] : std::string{};
    const Said main = words_of(document, campaign::text_file_name(out.main));
    const Said second = words_of(document, out.other.empty() ? std::string{} : campaign::text_file_name(out.other));
    // By the way through the story, as somebody reads it who translates it; what belongs to no station comes first when
    // it is the campaign's own, else last.
    std::map<std::string_view, std::size_t> order;
    for (const std::size_t station : in_order(chart)) {
        order.emplace(chart.stations[station].id, order.size() + 1);
    }
    std::vector<std::pair<std::size_t, TextRow>> rows;
    for (TextRow& row : rows_of(document)) {
        if (const ChartStation* station = chart.find(row.station); station != nullptr) {
            // One by hand may be as long as a book, and it stands in every line of its station.
            row.title = shortened(station->title.empty() ? station->id : station->title, campaign::kTitleSigns);
        }
        if (const auto words = main.find(row.key); words != main.end()) {
            row.words = *words->second;
        }
        if (const auto words = second.find(row.key); words != second.end()) {
            row.other = *words->second;
            row.there = true;
        }
        const auto place = order.find(row.station);
        const std::size_t rank = place != order.end()                  ? place->second
                                 : row.named.empty()                   ? order.size() + 2  // of a script
                                 : member_at(row.named, 1) == "scenes" ? order.size() + 1
                                                                       : std::size_t{0};
        rows.emplace_back(rank, std::move(row));
    }
    std::ranges::stable_sort(rows, {}, [](const auto& r) { return r.first; });
    out.rows.reserve(rows.size());
    for (auto& [rank, row] : rows) {
        out.rows.push_back(std::move(row));
    }
    return out;
}

std::set<std::string> keys_of_table(const Document& document) {
    std::set<std::string> out;
    for (TextRow& row : rows_of(document)) {
        out.insert(std::move(row.key));
    }
    return out;
}

Words language_name(std::string_view language) {
    struct Name {
        std::string_view code, en, de;
    };
    constexpr std::array<Name, 5> kNames{{{"en", "English", "Englisch"},
                                          {"de", "German", "Deutsch"},
                                          {"fr", "French", "Französisch"},
                                          {"es", "Spanish", "Spanisch"},
                                          {"it", "Italian", "Italienisch"}}};
    const auto name = std::ranges::find(kNames, language, &Name::code);
    return name != kNames.end() ? Words{std::string{name->en}, std::string{name->de}}
                                : Words{std::string{language}, std::string{language}};
}

std::string language_to_begin(const Document& document) {
    const std::vector<std::string> languages = languages_of(document);
    if (languages.empty()) {
        return {};
    }
    const std::string other = languages.front() == "de" ? "en" : "de";
    return std::ranges::find(languages, other) == languages.end() ? other : std::string{};
}

std::vector<Command> begin_language(const Document& document, std::string_view language) {
    const std::string file = campaign::text_file_name(language);
    const std::vector<std::string> languages = languages_of(document);
    if (file.empty() || languages.empty() || std::ranges::find(languages, language) != languages.end()) {
        return {};
    }
    std::vector<Command> out;
    const Path list{std::string{kMain}, std::string{"package"}, std::string{"languages"}};
    if (const JsonValue* now = document.find(list); now != nullptr && now->is_array()) {
        Path at = list;
        at.emplace_back(now->items.size());
        out.push_back(insert_value(std::move(at), text_value(language)));
    } else {
        out.push_back(set_value(list, list_of({text_value(languages.front()), text_value(language)})));
    }
    if (document.find({file}) == nullptr) {
        out.push_back(set_value({file}, object_of({})));
    }
    return out;
}

TextLimit limit_of(const TextRow& row, bool main) noexcept {
    const std::string_view member = member_at(row.named, row.named.size() - 1);
    const std::string_view list = member_at(row.named, kNode);
    // A translation stands for every part that shares the text, so it has to fit a star's name if one of them is that.
    if ((member == "name" && list == "places") || (row.star && !main)) {
        return {.letters = campaign::kStarNameLetters, .star = true};
    }
    if (member == "title") {
        return {.letters = campaign::kTitleSigns, .title = true};
    }
    if (member == "name" || member == "ruler" || member == "needs_text" || list == "options") {
        constexpr std::size_t kLine = 90;
        return {.letters = kLine};
    }
    return {.letters = campaign::kMaxTextLength, .lines = true};
}

bool names_a_star(const Document& document, std::string_view key) {
    const std::vector<NamedText> texts = named_texts(document);
    const auto text = std::ranges::find(texts, key, &NamedText::key);
    return text != texts.end() && text->star;
}

std::vector<Command> translate(const Document& document, std::string_view key, std::string_view language,
                               const std::string& words) {
    const std::string file = campaign::text_file_name(language);
    const JsonValue* texts = file.empty() ? nullptr : document.find({file});
    const JsonValue* main = document.find({words_file_of(document)});
    if (file.empty() || main == nullptr || key.empty()) {
        return {};
    }
    if (texts == nullptr) {  // the campaign offers the language, but the file is not there
        return words.empty() ? std::vector<Command>{}
                             : std::vector<Command>{set_value({file}, object_of({{key, text_value(words)}}))};
    }
    const Path at{file, std::string{key}};
    if (texts->find(key) != nullptr) {
        return {words.empty() ? erase_value(at) : set_value(at, text_value(words))};
    }
    if (words.empty()) {
        return {};
    }
    // Behind the last one before it that is there.
    std::map<std::string_view, std::size_t> there;  // the number of each: both files may have thousands
    for (std::size_t i = 0; i < texts->members.size(); ++i) {
        there.emplace(texts->members[i].key, i);
    }
    std::size_t place = 0;
    for (const JsonMember& m : main->members) {
        if (m.key == key) {
            break;
        }
        const auto before = there.find(m.key);
        place = before != there.end() ? before->second + 1 : place;
    }
    return {insert_value(at, text_value(words), place)};
}

// ---- the file -------------------------------------------------------------------------------------------------------

std::string table_file(const TextTable& table, char separator, bool german) {
    constexpr std::string_view kMark = "\xEF\xBB\xBF", kEnd = "\r\n";  // spreadsheet programs know UTF-8 by the mark
    std::string out{kMark};
    const auto line = [&](std::initializer_list<std::string_view> cells) {
        bool first = true;
        for (const std::string_view cell : cells) {
            if (!std::exchange(first, false)) {
                out += separator;
            }
            add_cell(out, cell);
        }
        out += kEnd;
    };
    const std::string head = head_of({table.campaign, table.main});
    if (table.other.empty()) {
        line({"key", head, table.main});
    } else {
        line({"key", head, table.main, table.other});
    }
    for (const TextRow& row : table.rows) {
        // As the page says it: "A letter: page 2".
        const std::string_view whole = german ? "Kampagne" : "Campaign";
        const std::string place = guarded(std::format("{}: {}", row.title.empty() ? whole : std::string_view{row.title},
                                                      german ? row.where.de : row.where.en));
        if (table.other.empty()) {
            line({row.key, place, guarded(row.words)});
        } else {
            line({row.key, place, guarded(row.words), guarded(row.other)});
        }
    }
    return out;
}

Expected<TableTaken, Words> read_table_file(const Document& document, std::string_view bytes, bool over) {
    const auto refuse = [](std::string en, std::string de) { return Unexpected{Words{std::move(en), std::move(de)}}; };
    if (bytes.size() > kMostTableBytes) {
        return refuse(
            std::format("The table has {} bytes, at most {} are possible.", bytes.size(), kMostTableBytes),
            std::format("Die Tabelle hat {} Bytes, möglich sind höchstens {}.", bytes.size(), kMostTableBytes));
    }
    if (bytes.starts_with("\xEF\xBB\xBF")) {
        bytes.remove_prefix(3);
    }
    if (!is_utf8(bytes) || bytes.find('\0') != std::string_view::npos) {
        return refuse("The table is no CSV file in UTF-8. Save it as \"CSV UTF-8\" in your program.",
                      "Die Tabelle ist keine CSV-Datei in UTF-8. Speichere sie in deinem Programm als \"CSV UTF-8\".");
    }
    // The first line says which sign stands between the cells: programs of different countries write different ones.
    const char sign = separator_in(bytes);
    if (sign == '\0') {
        return refuse("The first line of the table must name its columns: key, where, and the languages.",
                      "Die erste Zeile der Tabelle muss ihre Spalten nennen: key, where und die Sprachen.");
    }
    Cells cells{bytes, sign};
    const std::optional<Line> names = cells.next();
    if (!names) {
        return Unexpected{cells.fault().value_or(Words{"The table is empty.", "Die Tabelle ist leer."})};
    }
    const std::vector<std::string> languages = languages_of(document);
    const auto key_at = std::ranges::find(names->cells, "key");
    if (key_at == names->cells.end() || languages.empty()) {
        return refuse("The table has no column \"key\" with the names of the texts.",
                      "Der Tabelle fehlt die Spalte \"key\" mit den Namen der Texte.");
    }
    const auto key_column = static_cast<std::size_t>(key_at - names->cells.begin());
    // Which campaign it was written for. Every campaign made here has a "title" and an "end.text": a table of another
    // one would put its words into this one.
    bool ours = false;
    for (const std::string& name : names->cells) {
        const std::optional<Origin> from = origin_in(name);
        if (from && from->main != languages.front()) {
            const Words was = language_name(from->main), is = language_name(languages.front());
            return refuse(std::format("This table belongs to a campaign whose first language is {}. Here it is {}.",
                                      shortened(was.en, 20), is.en),
                          std::format("Diese Tabelle gehört zu einer Kampagne, deren erste Sprache {} ist. Hier ist es "
                                      "{}.",
                                      shortened(was.de, 20), is.de));
        }
        ours = ours || (from && from->campaign == id_of(document));
    }
    struct Column {
        std::size_t at = 0;
        std::string language{};
        Said now{};
        std::map<std::string, std::string> fresh{};
    };
    std::vector<Column> columns;
    std::optional<std::size_t> main_column;
    TableTaken out;
    const auto leave = [&](std::uint32_t line, std::string en, std::string de) {
        if (out.left++ < kMostLeftOut) {
            out.left_out.push_back({line, {std::move(en), std::move(de)}});
        }
    };
    for (std::size_t i = 0; i < names->cells.size(); ++i) {
        const std::string& name = names->cells[i];
        if (std::ranges::count(names->cells, name) > 1 && !name.empty()) {
            return refuse(std::format("Two columns of the table are called \"{}\".", shortened(name, 20)),
                          std::format("Zwei Spalten der Tabelle heißen \"{}\".", shortened(name, 20)));
        }
        if (i == key_column) {
            continue;
        }
        if (name == languages.front()) {
            main_column = i;
        } else if (std::ranges::find(languages, name) != languages.end()) {
            const std::string file = campaign::text_file_name(name);
            if (const JsonValue* now = document.find({file}); now != nullptr && !now->is_object()) {
                // Something else stands there, by a slip perhaps: a new list in its place would take it away.
                return refuse(std::format("{} is no list of texts. Repair that file first; nothing was changed.", file),
                              std::format("{} ist keine Liste von Texten. Bringe zuerst diese Datei in Ordnung; es "
                                          "wurde nichts geändert.",
                                          file));
            } else if (now != nullptr) {
                const auto other =
                    std::ranges::find_if(now->members, [](const JsonMember& m) { return !m.value.is_string(); });
                if (other != now->members.end()) {
                    const std::string key = shortened(other->key, 40);
                    return refuse(
                        std::format("{}: \"{}\" is no text. Repair that file first; nothing was changed.", file, key),
                        std::format("{}: \"{}\" ist kein Text. Bringe zuerst diese Datei in Ordnung; es wurde nichts "
                                    "geändert.",
                                    file, key));
                }
            }
            columns.push_back({.at = i, .language = name, .now = words_of(document, campaign::text_file_name(name))});
        } else if (!campaign::text_file_name(name).empty()) {
            leave(names->number, std::format("the campaign does not have the language {}", name),
                  std::format("die Kampagne hat die Sprache {} nicht", name));
        }
    }
    if (columns.empty()) {
        return refuse("The table has no column with another language of this campaign.",
                      "Die Tabelle hat keine Spalte mit einer anderen Sprache dieser Kampagne.");
    }
    // Every text the campaign has: those it names, and those of its main language, which a script may show.
    const Said main = words_of(document, words_file_of(document));
    std::map<std::string, TextRow, std::less<>> known;
    for (TextRow& row : rows_of(document)) {
        std::string key = row.key;
        known.emplace(std::move(key), std::move(row));
    }
    std::set<std::string> seen;
    std::size_t lines = 0;
    while (const std::optional<Line> line = cells.next()) {
        if (std::ranges::all_of(line->cells, &std::string::empty)) {
            continue;
        }
        if (++lines > campaign::kMaxTexts) {
            return refuse(std::format("The table has more than {} lines.", campaign::kMaxTexts),
                          std::format("Die Tabelle hat mehr als {} Zeilen.", campaign::kMaxTexts));
        }
        const std::string key = key_column < line->cells.size() ? line->cells[key_column] : std::string{};
        const auto row = known.find(key);
        if (row == known.end() && !main.contains(key)) {
            leave(line->number, std::format("there is no text \"{}\"", shortened(one_break(key), 40)),
                  std::format("es gibt keinen Text \"{}\"", shortened(one_break(key), 40)));
            continue;
        }
        // A separator in a text without quotation marks: what stands behind it would be lost, or taken for the next
        // language. A program for tables gives every line the same number of cells.
        if (line->cells.size() > names->cells.size()) {
            leave(line->number, std::format("{}: the line has more columns than the first one", key),
                  std::format("{}: die Zeile hat mehr Spalten als die erste", key));
            continue;
        }
        if (!seen.insert(key).second) {
            leave(line->number, std::format("\"{}\" stands there a second time", key),
                  std::format("\"{}\" steht ein zweites Mal da", key));
            continue;
        }
        bool older = false;
        const bool compared = main_column && *main_column < line->cells.size();
        if (compared) {
            const auto now = main.find(key);
            older = one_break(bare(line->cells[*main_column])) != (now != main.end() ? one_break(*now->second) : "");
        }
        for (Column& column : columns) {
            std::string words = column.at < line->cells.size() ? bare(line->cells[column.at]) : std::string{};
            if (row != known.end() && limit_of(row->second).star) {
                words = trimmed(words);
            }
            if (words.empty()) {
                continue;  // nobody has translated it yet
            }
            // First of all: what has not changed is all right, however it is written there.
            if (const auto now = column.now.find(key); now != column.now.end() && one_break(*now->second) == words) {
                ++out.same;
                continue;
            }
            if (Words fault = fault_of_words(words, row != known.end() ? &row->second : nullptr); !fault.en.empty()) {
                leave(line->number, std::format("{}: {}", key, fault.en), std::format("{}: {}", key, fault.de));
                continue;
            }
            // Somebody has written another translation. It gives way to a table of this campaign with the same
            // original; to any other one only when the author says so.
            const auto now = column.now.find(key);
            const bool other = now != column.now.end() && !trimmed(*now->second).empty();
            if (other && !over && (!ours || older || !compared)) {
                ++out.asked;
                continue;
            }
            column.fresh.emplace(key, words);
            ++out.texts;
            out.replaced += other ? std::size_t{1} : std::size_t{0};
            out.older += older ? std::size_t{1} : std::size_t{0};
        }
    }
    if (cells.fault()) {  // nothing of a file that ends in the middle of something
        return Unexpected{*cells.fault()};
    }
    for (const Column& column : columns) {
        if (!column.fresh.empty()) {
            const std::string file = campaign::text_file_name(column.language);
            out.commands.push_back(set_value({file}, with_texts(document, file, column.fresh)));
            for (const auto& [key, words] : column.fresh) {
                out.written.emplace(file, key);
            }
        }
    }
    return out;
}

}  // namespace openmoo2::editor
