// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Writes a configuration file anew (#601, #1060, docs/design/settings-file.md): the sections, explanations and defaults
// of this version, and in between everything of the player's: chosen values, notes, lines nobody knows. Nothing is
// taken on trust: the new text is read again and compared before anybody uses it.
#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "config_table.hpp"
#include "openmoo2/core/access_settings.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/setting_places.hpp"

namespace openmoo2 {

using namespace config_detail;

namespace {

// Sections only older versions had.
constexpr std::array<std::string_view, 8> kOldSections{"window", "saving",   "map",     "comforts",
                                                       "keys",   "original", "monitor", "build_lists"};
constexpr std::string_view kUnknownLines = "Lines of an older file that this version does not know.";

enum class Head { none, ours, old, foreign };

// The kind of a line `[name]`.
Head head_of(const Line& line) {
    const std::string_view body = trim(line.text);
    if (!body.starts_with('[') || !body.ends_with(']')) {
        return Head::none;
    }
    if (!line.section.empty()) {
        return Head::ours;
    }
    const std::string name = lower(trim(body.substr(1, body.size() - 2)));
    return std::ranges::find(kOldSections, name) != kOldSections.end() ? Head::old : Head::foreign;
}

// --- comments of versions before #1060 ------------------------------------------------------------------------------

// Every group of comment lines they ever wrote. Only a whole group counts, so a comment the player changed in one line
// stays as a whole.
std::vector<Lines> older_comments() {
    std::vector<Lines> all = older_rule_list_head();
    const auto add = [&all](std::string_view text) { add_comment(all.emplace_back(), text, kOlderMark); };
    add(kUnknownLines);
    for (const Section& section : sections()) {
        add(section.about);
    }
    std::set<std::string_view> headings;
    for (const Key& key : table()) {
        std::ranges::copy(older_key_comment(key), std::back_inserter(all));
        all.push_back({"# " + key.meaning});  // settings.ini had it in one line, however long
        if (headings.insert(key.heading).second && !key.heading.empty()) {
            all.push_back({heading_line(key.heading, kOlderMark)});
            std::ranges::copy(heading_notes(key.heading, kOlderMark), std::back_inserter(all));
        }
    }
    for (const std::string_view text : old_comments()) {
        Lines& group = all.emplace_back();
        for (std::size_t at = 0; at <= text.size();) {
            const std::size_t end = std::min(text.find('\n', at), text.size());
            group.emplace_back(text.substr(at, end - at));
            at = end + 1;
        }
    }
    std::erase_if(all, [](const Lines& group) { return group.empty(); });
    std::ranges::stable_sort(all, std::ranges::greater{}, [](const Lines& group) { return group.size(); });
    return all;
}

// The same, found by their first line; longer groups first.
const std::multimap<std::string, Lines, std::less<>>& older_comments_by_line() {
    static const auto by_line = [] {
        std::multimap<std::string, Lines, std::less<>> out;
        for (Lines& group : older_comments()) {
            std::string first = group.front();
            out.emplace(std::move(first), std::move(group));
        }
        return out;
    }();
    return by_line;
}

// The id in "#  * fix.ui.panel_place: ..." of the list of rules, whose names change with every version; else empty.
std::string_view rule_in_list(std::string_view text) {
    constexpr std::size_t kSign = 3;
    constexpr std::size_t kId = 5;
    text.remove_prefix(text.starts_with("##") ? 1 : 0);
    if (text.size() <= kId || !text.starts_with("#  ") ||
        std::string_view{" *-"}.find(text[kSign]) == std::string_view::npos || text[kSign + 1] != ' ') {
        return {};
    }
    text.remove_prefix(kId);
    const std::size_t end = text.find(": ");
    const bool rule = end != std::string_view::npos && (text.starts_with("fix.") || text.starts_with("opt."));
    return rule ? text.substr(0, end) : std::string_view{};
}

// `#name = value` below its explanation, of a setting only a newer version knows: that one writes it again.
bool default_of_newer(const std::vector<Line>& lines, std::size_t at) {
    const std::string_view text = trim(lines[at].text);
    const auto parts = parts_of(text);
    if (!text.starts_with('#') || !parts || lines[at].key != nullptr || lines[at].shown != nullptr) {
        return false;
    }
    const NamedDefault named = named_default(lines, at, parts->first);
    return named.today && named.value &&
           text == std::format("#{} ={}{}", parts->first, named.value->empty() ? "" : " ", *named.value);
}

using LineCount = std::multiset<std::string, std::less<>>;

bool marked(std::string_view text) {
    return text.starts_with("##");
}

// The paragraph of words round a line with "##", and what stands round it.
struct Paragraph {
    bool heading = false;     // a `strange` line in it is a heading, as the program writes them
    bool newer = false;       // it explains a setting only a newer version knows, which stands below it
    std::size_t end = 0;      // the line below it
    bool on_its_own = false;  // it belongs to no setting, section or heading and is not the top of the file
};
Paragraph paragraph_round(const std::vector<Line>& lines, std::size_t at, const std::vector<bool>& strange) {
    const auto text_at = [&lines](std::size_t i) { return trim(lines[i].text); };
    const auto words = [&](std::size_t i) {  // `#name = value` of a newer version ends its explanation
        return is_comment(text_at(i)) && lines[i].shown == nullptr && (marked(text_at(i)) || !parts_of(text_at(i)));
    };
    std::size_t from = at;
    while (from > 0 && words(from - 1)) {
        --from;
    }
    std::size_t to = at + 1;
    while (to < lines.size() && words(to)) {
        ++to;
    }
    Paragraph out{.end = to};
    for (std::size_t i = from; i < to; ++i) {
        out.heading = out.heading || (strange[i] && text_at(i).starts_with("## ---"));
    }
    if (to < lines.size() && lines[to].key == nullptr && lines[to].shown == nullptr) {
        const auto parts = parts_of(text_at(to));
        out.newer = parts && named_default(lines, to, parts->first).value;
    }
    out.on_its_own = from > 0 && !text_at(from - 1).starts_with('[') && (to == lines.size() || text_at(to).empty());
    return out;
}

// What this version writes with "##" only in some files.
std::set<std::string, std::less<>> explanations_now_and_then() {
    std::set<std::string, std::less<>> out;
    const auto add = [&out](const std::vector<Lines>& groups, std::string_view before) {
        for (const Lines& group : groups) {
            for (const std::string& line : group) {
                out.insert(std::string{before} + line);
            }
        }
    };
    out.insert(std::string{kMark} + std::string{kUnknownLines});
    add(older_rule_list_head(), "#");
    for (const Key& key : table()) {
        if (key.old) {
            add(key_comment(key), "");
        }
    }
    return out;
}

// The lines with "##" in a file of this form that are words of the player all the same. When the file has every
// explanation this version writes (`ours`), any other is the player's. In a file of another version, whose explanations
// nobody knows, those that stand on their own or in a section of the player. Everywhere those without the blank that
// the program writes behind its marks.
std::vector<bool> own_words(const std::vector<Line>& lines, const Lines& ours) {
    static const std::set<std::string, std::less<>> now_and_then = explanations_now_and_then();
    LineCount missing;
    std::ranges::copy_if(ours, std::inserter(missing, missing.end()), marked);
    std::vector<bool> out(lines.size());
    std::vector<bool> strange(lines.size());
    std::vector<bool> foreign(lines.size());
    bool in_foreign = false;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string_view text = trim(lines[i].text);
        if (const Head head = head_of(lines[i]); head != Head::none) {
            in_foreign = head == Head::foreign;
        }
        foreign[i] = in_foreign;
        if (!marked(text)) {
            continue;
        }
        if (text.size() > 2 && text[2] != ' ') {
            out[i] = true;  // `##music_volume = 40`
        } else if (const auto known = missing.find(text); known != missing.end()) {
            missing.erase(known);
        } else if (rule_in_list(text).empty() && !now_and_then.contains(text)) {
            strange[i] = true;
        }
    }
    Paragraph round;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (strange[i]) {
            round = i < round.end ? round : paragraph_round(lines, i, strange);
            // In a whole file nothing of a section of the player's goes, however it reads.
            out[i] = missing.empty() ? foreign[i] || !round.newer
                                     : !round.newer && !round.heading && (foreign[i] || round.on_its_own);
        }
    }
    return out;
}

// The paragraphs a program of before may have put into a file: every one of an older file, and of today's those round a
// line it has added, a heading or a section of its own. Elsewhere `# Research` is a note of the player's.
std::vector<bool> perhaps_older(const Reading& r) {
    const std::vector<Line>& lines = r.file.lines;
    std::vector<bool> out(lines.size(), r.form != FileForm::today);
    for (std::size_t from = 0; r.form == FileForm::today && from < lines.size();) {
        bool older = false;
        std::size_t to = from;
        for (; to < lines.size() && !trim(lines[to].text).empty(); ++to) {
            const bool gone = lines[to].key != nullptr && lines[to].key->old;  // only such a program writes it
            older = older || gone || r.added[to] || trim(lines[to].text).starts_with("# ---") ||
                    head_of(lines[to]) == Head::old;
        }
        std::fill(out.begin() + static_cast<std::ptrdiff_t>(from), out.begin() + static_cast<std::ptrdiff_t>(to),
                  older);
        from = to + 1;
    }
    return out;
}

// Which lines the program wrote as an explanation; the player loses nothing with them. `ours`: a file of this version.
std::vector<bool> written_by_program(const Reading& r, const Lines& ours) {
    const std::vector<Line>& lines = r.file.lines;
    const auto& older = older_comments_by_line();
    const bool today = r.form == FileForm::today;
    const std::vector<bool> own = today ? own_words(lines, ours) : std::vector<bool>(lines.size());
    const std::vector<bool> older_here = perhaps_older(r);
    std::set<std::string_view> rules;  // the list has each of them once
    std::vector<bool> out(lines.size());
    for (std::size_t i = 0; i < lines.size();) {
        const std::string_view text = trim(lines[i].text);
        if (!is_comment(text) || r.whose[i] == Whose::standard || own[i]) {
            ++i;
            continue;
        }
        const std::string_view rule = older_here[i] ? rule_in_list(text) : std::string_view{};
        if ((today && (marked(text) || default_of_newer(lines, i))) || (!rule.empty() && rules.insert(rule).second)) {
            out[i++] = true;
            continue;
        }
        std::size_t size = 0;
        for (auto [at, end] = older.equal_range(text); older_here[i] && at != end && size == 0; ++at) {
            const Lines& group = at->second;
            if (i + group.size() <= lines.size() &&
                std::ranges::equal(group, std::span{lines}.subspan(i, group.size()), {}, {},
                                   [](const Line& l) { return trim(l.text); })) {
                size = group.size();
            }
        }
        if (size == 0) {
            ++i;
        }
        for (; size > 0; --size) {
            out[i++] = true;
        }
    }
    return out;
}

// --- what is the player's -------------------------------------------------------------------------------------------

// One line that stays with a setting.
struct Item {
    enum class What : std::uint8_t {
        note,     // a comment, or a line behind a '#'
        unknown,  // a line this version does not know
        place,    // here stood the program's own line of the setting
        chosen,   // `key = value` of the player
        wrong,    // the same with a value the setting cannot have
    };
    What what = What::note;
    std::string text{};
};
using Items = std::vector<Item>;

// What the player has in the file, sorted by where it goes.
struct Kept {
    Lines top;                         // comments above everything
    std::map<const Key*, Items> keys;  // the lines of a key and the notes and unknown lines around them
    Lines rest;                        // sections of the player
};

// One line for the collector.
struct Entry {
    std::string text;
    const Line* line;
    Whose whose;
    bool program;
};

// The lines without what a program of before has added to a file of this form: its explanations, its lines and the
// blank line above each of them. So a note stays with the setting it stood at.
std::vector<Entry> entries_of(const Reading& r, const std::vector<bool>& program) {
    const std::vector<Line>& lines = r.file.lines;
    const bool today = r.form == FileForm::today;
    std::vector<Entry> out;
    bool leaving = false;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string_view text = trim(lines[i].text);
        const bool leave = today && (r.added[i] || (program[i] && !text.starts_with("##")));
        if (leave && !leaving && !out.empty() && trim(out.back().text).empty()) {
            out.pop_back();
        }
        leaving = leave;
        if (leave) {
            continue;
        }
        // Two signs are the program's from now on.
        const bool own_mark = !program[i] && marked(text);
        out.push_back({.text = own_mark ? "# " + lines[i].text : lines[i].text,
                       .line = &lines[i],
                       .whose = r.whose[i],
                       .program = program[i]});
    }
    return out;
}

// Walks through the file and collects.
class Collector {
public:
    explicit Collector(const std::vector<Entry>& entries) : entries_(entries) {}

    Kept collect() {
        for (const Entry& entry : entries_) {
            const Line& line = *entry.line;
            const std::string_view body = trim(entry.text);
            const Head head = head_of(line);
            const bool gone = line.key != nullptr && line.key->old && entry.whose == Whose::untouched;
            if (entry.program || gone) {
                continue;
            }
            if (head != Head::none) {
                section(entry.text, head);
            } else if (line.key != nullptr || entry.whose == Whose::standard) {
                if (foreign_) {
                    move_touching(kept_.rest, pending_);
                    give_switched_off(pending_);
                }
                const Key& key = line.key != nullptr ? *line.key : *line.shown;
                take(key);
                const Item::What what = entry.whose == Whose::player  ? Item::What::chosen
                                        : entry.whose == Whose::wrong ? Item::What::wrong
                                                                      : Item::What::place;
                kept_.keys[&key].push_back({.what = what, .text = what == Item::What::place ? "" : entry.text});
            } else if (foreign_) {
                kept_.rest.push_back(entry.text);
            } else if (line.shown != nullptr) {  // switched off, with a value of the player
                take(*line.shown);
                kept_.keys[line.shown].push_back({.text = entry.text});
            } else if (body.empty() && last_ != nullptr && !pending_.empty() && !trim(pending_.front()).empty()) {
                add_notes(*last_, pending_);  // words right below a setting and a blank line after them: its own
                pending_.clear();
            } else if (body.empty() || is_comment(body) || last_ == nullptr) {
                pending_.push_back(entry.text);
            } else {  // not known: it stays with the setting above it
                take(*last_);
                kept_.keys[last_].push_back({.what = Item::What::unknown, .text = entry.text});
            }
        }
        give_back(pending_);
        return std::move(kept_);
    }

private:
    // The comments above a key go with it; at the very top only those that touch it.
    void take(const Key& key) {
        if (!begun_) {
            Lines touching;
            move_touching(pending_, touching);
            add(kept_.top, pending_);
            pending_ = std::move(touching);
        }
        add_notes(key, pending_);
        pending_.clear();
        begun_ = true;
        last_ = &key;
        any_ = &key;
    }

    // A new section: what touches its head goes with its first key, what stands above that belongs to the key before.
    void section(const std::string& text, Head head) {
        Lines touching;
        if (foreign_) {
            foreign_ = false;
            move_touching(kept_.rest, touching);
            if (head != Head::foreign) {
                give_switched_off(touching);
            }
        } else if (begun_) {
            move_touching(pending_, touching);
        }
        give_back(pending_);
        begun_ = true;
        last_ = nullptr;
        if (head == Head::foreign) {
            foreign_ = true;
            if (!kept_.rest.empty() && !trim(kept_.rest.back()).empty()) {
                kept_.rest.emplace_back();
            }
            kept_.rest.insert(kept_.rest.end(), touching.begin(), touching.end());
            kept_.rest.push_back(text);
            touching.clear();
        }
        pending_ = std::move(touching);
    }

    // Lines without a key below them: to the last key, else to the top.
    void give_back(Lines& lines) {
        if (any_ != nullptr) {
            add_notes(*any_, lines);
        } else {
            add(kept_.top, lines);
        }
        lines.clear();
    }

    // Lines that leave a section of the player: `#name = value` goes to its own setting.
    void give_switched_off(Lines& lines) {
        std::erase_if(lines, [this](const std::string& line) {
            const TextLines read = split_lines(line);
            const Key* const own = read.lines.empty() ? nullptr : read.lines.front().shown;
            if (own != nullptr) {
                kept_.keys[own].push_back({.text = line});
            }
            return own != nullptr;
        });
    }

    // Moves the comment lines at the end of `from`, up to a blank line, to `to`.
    static void move_touching(Lines& from, Lines& to) {
        auto at = from.end();
        while (at != from.begin() && is_comment(trim(*(at - 1)))) {
            --at;
        }
        to.assign(at, from.end());
        from.erase(at, from.end());
    }

    // Adds lines without the blank ones at their ends; several in a row become one.
    static void add(Lines& to, const Lines& lines) {
        bool gap = false;
        const std::size_t before = to.size();
        for (const std::string& line : lines) {
            if (trim(line).empty()) {
                gap = to.size() > before;
                continue;
            }
            if (std::exchange(gap, false)) {
                to.emplace_back();
            }
            to.push_back(line);
        }
    }

    // The same for a setting, without blank lines: they would part its notes from it the next time.
    void add_notes(const Key& key, const Lines& lines) {
        for (const std::string& line : lines) {
            const std::string_view text = trim(line);
            if (!text.empty()) {
                kept_.keys[&key].push_back(
                    {.what = is_comment(text) ? Item::What::note : Item::What::unknown, .text = line});
            }
        }
    }

    const std::vector<Entry>& entries_;
    Kept kept_;
    Lines pending_;              // comments and blank lines not yet given to a key
    const Key* last_ = nullptr;  // the last key in this section
    const Key* any_ = nullptr;   // the last key at all
    bool begun_ = false;         // a key or a section has come
    bool foreign_ = false;       // inside a section of the player: its lines stay together
};

// --- the new text ---------------------------------------------------------------------------------------------------

// The new value of a key.
struct Change {
    Lines value{};
    // The setting had it already, only without a line of its own: a wrong line of the player beside it stays.
    bool as_before = false;
};
using Changes = std::map<const Key*, Change>;

void append(Lines& out, const Lines& lines) {
    out.insert(out.end(), lines.begin(), lines.end());
}

void append(Lines& out, const std::vector<Lines>& groups) {
    for (const Lines& group : groups) {
        append(out, group);
    }
}

// Replaces the value in a line and keeps what stands before it (indent, spelling and blanks round '=').
std::string with_value(const std::string& line, std::string_view value) {
    const std::size_t eq = line.find('=');
    const std::size_t from = line.find_first_not_of(" \t\r", eq + 1);
    std::string out = from == std::string::npos ? line.substr(0, eq + 1) + " " : line.substr(0, from);
    out += value;
    out.erase(out.find_last_not_of(" \t") + 1);  // an empty value leaves no blank behind
    return out;
}

// The lines below the explanation of a key: its line or lines, the notes round them, then what nobody knows.
Lines own_lines(const Key& key, Items items, const Change* change) {
    using What = Item::What;
    const Lines* value = change != nullptr ? &change->value : nullptr;
    if (change != nullptr && !change->as_before && !key.several) {
        std::erase_if(items, [](const Item& item) { return item.what == What::wrong; });  // now it has a right one
    }
    const auto is_line = [](const Item& item) { return item.what == What::place || item.what == What::chosen; };
    const auto chosen = [](const Item& item) { return item.what == What::chosen; };
    const bool standard = value != nullptr ? *value == key.fresh : std::ranges::none_of(items, chosen);
    if (value != nullptr && !standard && !key.several && std::ranges::any_of(items, chosen)) {
        // Of several lines the last one counts.
        const auto last = std::ranges::find_if(items.rbegin(), items.rend(), chosen);
        last->text = with_value(last->text, value->front());
    } else if (value != nullptr || standard) {
        Items fresh;
        if (standard) {
            fresh.push_back({.what = What::place, .text = untouched_line(key)});
        } else {
            for (const std::string& v : *value) {
                fresh.push_back({.what = What::chosen, .text = assignment(key, v)});
            }
        }
        const auto first = std::ranges::find_if(items, is_line);
        const auto at = first == items.end() ? 0 : first - items.begin();
        std::erase_if(items, is_line);
        items.insert(items.begin() + at, fresh.begin(), fresh.end());
    }
    // The program's own line only where nothing is chosen, and no second one like it.
    std::erase_if(items, [&](const Item& item) {
        return (!standard && item.what == What::place) ||
               (standard && item.what == What::note && trim(item.text) == untouched_line(key));
    });
    // An unknown line above the setting would belong to the one before it the next time.
    const auto line = std::ranges::find_if(items, is_line);
    const auto unknown = std::find_if(std::make_reverse_iterator(line), items.rend(),
                                      [](const Item& item) { return item.what == What::unknown; });
    std::rotate(items.begin(), unknown.base(), items.end());
    Lines out;
    std::ranges::transform(items, std::back_inserter(out), &Item::text);
    return out;
}

// The new file: today's sections, headings, explanations and defaults with what the player has.
Lines written_anew(const Kept& kept, const Changes& changes, RuleNames rules) {
    Lines out;
    append(out, file_head());
    if (!kept.top.empty()) {
        out.emplace_back();
        append(out, kept.top);
    }
    for (const Section& section : sections()) {
        out.emplace_back();
        out.push_back(std::format("[{}]", section.name));
        add_comment(out, section.about);
        std::string_view heading;
        for (const Key& key : table()) {
            const auto own = kept.keys.find(&key);
            if (key.section != section.name || (key.old && own == kept.keys.end())) {
                continue;
            }
            if (key.heading != heading) {
                heading = key.heading;
                out.emplace_back();
                out.push_back(heading_line(heading));
                append(out, heading_notes(heading));
                if (heading == "Rules") {
                    append(out, rule_list(rules));
                }
            }
            out.emplace_back();
            append(out, key_comment(key));
            const auto change = changes.find(&key);
            append(out, own_lines(key, own != kept.keys.end() ? own->second : Items{},
                                  change != changes.end() ? &change->second : nullptr));
        }
    }
    Lines rest = kept.rest;
    while (!rest.empty() && trim(rest.back()).empty()) {
        rest.pop_back();
    }
    if (!rest.empty()) {
        out.emplace_back();
        add_comment(out, kUnknownLines);
        append(out, rest);
    }
    return out;
}

std::string text_of(Lines lines, const TextLines& like) {
    TextLines out{.lines = {}, .end = like.end, .byte_order_mark = like.byte_order_mark};
    for (std::string& line : lines) {
        out.lines.push_back({.text = std::move(line)});
    }
    return join_lines(out);
}

LineCount count_lines(const std::vector<Line>& lines) {
    LineCount out;
    for (const Line& line : lines) {
        out.emplace(line.text);
    }
    return out;
}

// Whether the new text lacks a line of the player's: one of a setting that changes is not meant.
bool loses_a_line(const std::vector<Entry>& entries, const Changes& changes, LineCount now) {
    return std::ranges::any_of(entries, [&](const Entry& entry) {
        const Head head = head_of(*entry.line);
        const Key* key = entry.line->key;
        if (entry.program || trim(entry.text).empty() || head == Head::ours || head == Head::old ||
            entry.whose == Whose::standard || entry.whose == Whose::untouched ||
            (key != nullptr && changes.contains(key) &&
             (entry.whose == Whose::player || (!changes.at(key).as_before && !key->several))) ||
            (entry.line->shown != nullptr && trim(entry.text) == untouched_line(*entry.line->shown))) {
            return false;
        }
        const auto at = now.find(entry.text);
        if (at != now.end()) {
            now.erase(at);
            return false;
        }
        return true;
    });
}

// Writes the file anew with `changes`. The result has a `problem` when a setting would get another value or a line of
// the player would be lost; its text is then not to be used.
WrittenConfig write_anew(const Reading& before, Changes changes, RuleNames rules) {
    // A setting without a line that does not have today's default: an old default for new players only (S122), or what
    // a setting of an older version stands for. From now on its line says so.
    std::set<const Key*> chosen;
    for (std::size_t i = 0; i < before.whose.size(); ++i) {
        if (before.whose[i] == Whose::player) {
            chosen.insert(before.file.lines[i].key);
        }
    }
    for (const Key& key : table()) {
        if (Lines value = key.write(before.config); !key.old && value != key.fresh && !chosen.contains(&key)) {
            changes.try_emplace(&key, Change{.value = std::move(value), .as_before = true});
        }
    }
    for (const Key* key : before.by_windows) {  // also where the player has a line
        changes.try_emplace(key, Change{.value = key->write(before.config), .as_before = true});
    }
    // The player has chosen something in a program of before: the line goes to its place.
    for (std::size_t i = 0; i < before.whose.size(); ++i) {
        if (const Key* key = before.file.lines[i].key;
            before.added[i] && before.whose[i] == Whose::player && !key->old) {
            changes.try_emplace(key, Change{.value = key->write(before.config), .as_before = true});
        }
    }
    const std::vector<Entry> entries = entries_of(before, written_by_program(before, written_anew({}, {}, rules)));
    WrittenConfig out;
    out.text = text_of(written_anew(Collector(entries).collect(), changes, rules), before.file);

    const Reading after = read_lines(out.text);
    LineCount now = count_lines(after.file.lines);
    for (const Key& key : table()) {
        const auto change = changes.find(&key);
        const Lines wanted = change != changes.end() ? change->second.value : key.write(before.config);
        if (key.write(after.config) == wanted) {
            continue;
        }
        if (change == changes.end()) {
            out.problem = std::format("the setting {} would get another value", key.name);
            return out;
        }
        OPENMOO2_LOG_WARN("core", "configuration: the new value of {} does not read back as it is", key.name);
    }
    if (loses_a_line(entries, changes, now)) {
        out.problem = "a line of it would be lost";
        return out;
    }
    if (before.form != FileForm::today) {
        out.copy = std::ranges::any_of(before.file.lines, [&now, &changes](const Line& line) {
            if (line.key != nullptr && changes.contains(line.key)) {
                return false;  // it gets its new value
            }
            const auto at = now.find(line.text);
            if (at != now.end()) {
                now.erase(at);
                return false;
            }
            return !trim(line.text).empty();
        });
    }
    return out;
}

// What the log says about lines of an older program that go although they are not today's default. Without their value:
// it can be the name of a folder.
std::vector<std::string> taken_out(const Reading& r) {
    std::vector<std::string> out;
    std::ranges::transform(r.passed_over, std::back_inserter(out), [&r](std::size_t i) {
        return std::format(
            "line {}: '{}' is taken out: an older version of the game has added it, nobody has chosen its value", i + 1,
            r.file.lines[i].key->name);
    });
    return out;
}

// Neither a setting, not even one behind a '#', nor a section of ours.
bool nothing_in(const Reading& r) {
    return r.form != FileForm::today && std::ranges::none_of(r.file.lines, [](const Line& line) {
               const Head head = head_of(line);
               return line.key != nullptr || line.shown != nullptr || head == Head::ours || head == Head::old;
           });
}

// A whole new file with these values alone.
std::string fresh_file(const PlayerConfig& config, RuleNames rules) {
    Changes changes;
    for (const Key& key : table()) {
        if (Lines value = key.write(config); !key.old && value != key.fresh) {
            changes.emplace(&key, Change{.value = std::move(value)});
        }
    }
    return text_of(written_anew({}, changes, rules), {});
}

}  // namespace

std::string format_config(const PlayerConfig& config, RuleNames rules) {
    return fresh_file(config, rules);
}

WrittenConfig write_config(std::string_view text, const PlayerConfig& known, const PlayerConfig& config,
                           RuleNames rules, std::span<const std::string> released) {
    Reading before = read_lines(text);
    const bool emptied = nothing_in(before);
    if (emptied) {
        before.config = {};  // by somebody: no file of an older version, but one to be written anew
    }
    PlayerConfig means = before.config;
    apply_colour_sight(means.comfort.access);
    Changes changes;
    PlayerConfig values = before.config;  // for a file without the player's lines
    for (const Key& key : table()) {
        if (key.old) {
            continue;
        }
        Lines wanted = key.write(config);
        const Lines last = key.write(known);
        // Only what this run of the program has changed; a line that is gone was deleted for its default. An emptied
        // file gets everything back that the program knows.
        const bool changed = wanted != key.write(means) && (wanted != last || (emptied && last != key.fresh));
        if (changed) {
            OPENMOO2_LOG_DEBUG("core", "configuration: key {} changed", key.name);
            key.reset(values);
            for (const std::string& value : wanted) {
                key.read(values, value);
            }
        }
        if (changed || (wanted == key.fresh && std::ranges::find(released, key.name) != released.end())) {
            changes.emplace(&key, Change{.value = std::move(wanted)});
        }
    }
    WrittenConfig out = write_anew(before, std::move(changes), rules);
    out.taken_out = taken_out(before);
    if (!out.problem.empty()) {
        // Rather without the notes than without the player's change: the file as it was has to be kept.
        out.text = fresh_file(values, rules);
        out.copy = true;
    }
    return out;
}

std::string update_config(std::string_view text, const PlayerConfig& known, const PlayerConfig& config,
                          RuleNames rules) {
    return write_config(text, known, config, rules).text;
}

std::string update_config(std::string_view text, const PlayerConfig& config, RuleNames rules) {
    return update_config(text, parse_config(text).config, config, rules);
}

std::vector<std::string> typed_defaults(std::string_view text) {
    const Reading r = read_lines(text);
    std::vector<std::string> out;
    for (std::size_t i = 0; i < r.whose.size(); ++i) {
        const Key* const key = r.file.lines[i].key;
        if (r.whose[i] == Whose::player && !key->old && !key->several && key->write(r.config) == key->fresh) {
            out.push_back(key->name);
        }
    }
    return out;
}

RefreshedConfig refresh_config(std::string_view text, RuleNames rules) {
    using State = RefreshedConfig::State;
    const Reading before = read_lines(text);
    if (nothing_in(before)) {
        return {};
    }
    if (text.find('\0') != std::string_view::npos) {
        return {.state = State::refused, .problem = "it is no plain text file"};
    }
    WrittenConfig written = write_anew(before, {}, rules);
    if (!written.problem.empty()) {
        return {.state = State::refused, .problem = std::move(written.problem)};
    }
    if (written.text == text) {
        return {.state = State::up_to_date};
    }
    OPENMOO2_LOG_DEBUG("core", "configuration written anew: {} lines before, an older file: {}",
                       before.file.lines.size(), before.form != FileForm::today);
    return {
        .state = State::done, .text = std::move(written.text), .copy = written.copy, .taken_out = taken_out(before)};
}

}  // namespace openmoo2
