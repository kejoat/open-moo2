// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Puts a configuration file of an older version into the sections and the order of this one (#601). What the player
// wrote moves with its setting; the comments the program wrote are exchanged for today's.
#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <set>
#include <utility>

#include "config_table.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/setting_places.hpp"

namespace openmoo2 {

using namespace config_detail;

namespace {

// Sections only older versions had. One of them in a file says that it is not in today's order.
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

bool is_comment(std::string_view text) {
    return text.starts_with('#') || text.starts_with(';');
}

// Every group of comment lines the program ever wrote, longest first. Only a whole group counts, so a comment the
// player changed in one line stays as a whole.
std::vector<Lines> program_comments(RuleNames rules) {
    std::vector<Lines> all = file_head();
    const auto add = [&all](std::string_view text) { add_comment(all.emplace_back(), text); };
    add(kUnknownLines);
    for (const Section& section : sections()) {
        add(section.about);
    }
    std::set<std::string_view> headings;
    for (const Key& key : table()) {
        std::ranges::copy(key_comment(key), std::back_inserter(all));
        all.push_back({"# " + key.meaning});  // settings.ini had it in one line, however long
        if (headings.insert(key.heading).second && !key.heading.empty()) {
            all.push_back({heading_line(key.heading)});
            std::ranges::copy(heading_notes(key.heading, rules), std::back_inserter(all));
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

// Which lines the program wrote as an explanation; the player loses nothing with them.
std::vector<bool> written_by_program(const std::vector<Line>& lines, RuleNames rules) {
    const std::vector<Lines> groups = program_comments(rules);
    std::vector<bool> out(lines.size());
    for (std::size_t i = 0; i < lines.size();) {
        const std::string_view text = trim(lines[i].text);
        if (lines[i].shown != nullptr && text == key_lines(*lines[i].shown, {}).front()) {
            out[i++] = true;  // `#key = example`
            continue;
        }
        const Key* key = lines[i].key;
        if (key != nullptr && key->replaced && text == assignment(*key, key->write({}).front())) {
            out[i++] = true;  // a setting that is gone, untouched
            continue;
        }
        const auto group = std::ranges::find_if(groups, [&](const Lines& g) {
            return g.front() == text && i + g.size() <= lines.size() &&
                   std::ranges::equal(g, std::span{lines}.subspan(i, g.size()), {}, {},
                                      [](const Line& l) { return trim(l.text); });
        });
        if (!is_comment(text) || group == groups.end()) {
            ++i;
            continue;
        }
        for (std::size_t n = group->size(); n > 0; --n) {
            out[i++] = true;
        }
    }
    return out;
}

// What the player has in the file, sorted by where it goes.
struct Kept {
    Lines top;                         // comments above everything
    std::map<const Key*, Lines> keys;  // the lines of a key and the comments and unknown lines around them
    std::set<const Key*> set;          // the keys that have a line of their own
    Lines rest;                        // sections of the player
};

// Walks through the old file and collects.
class Collector {
public:
    Collector(const std::vector<Line>& lines, const std::vector<bool>& program) : lines_(lines), program_(program) {}

    Kept collect() {
        for (std::size_t i = 0; i < lines_.size(); ++i) {
            const Line& line = lines_[i];
            const std::string_view body = trim(line.text);
            const Head head = head_of(line);
            if (program_[i]) {
                if (line.shown != nullptr && !foreign_) {
                    take(*line.shown);
                }
            } else if (head != Head::none) {
                section(line, head);
            } else if (line.key != nullptr) {
                if (foreign_) {
                    move_touching(kept_.rest, pending_);
                }
                take(*line.key);
                kept_.keys[line.key].push_back(line.text);
                kept_.set.insert(line.key);
            } else if (foreign_) {
                kept_.rest.push_back(line.text);
            } else if (line.shown != nullptr) {  // a switched-off line with a value of the player
                take(*line.shown);
                kept_.keys[line.shown].push_back(line.text);
            } else if (body.empty() && last_ != nullptr && !pending_.empty() && !trim(pending_.front()).empty()) {
                add(kept_.keys[last_], pending_);  // words right below a setting and a blank line after them: its own
                pending_.clear();
            } else if (body.empty() || is_comment(body) || last_ == nullptr) {
                pending_.push_back(line.text);
            } else {  // not known: it stays with the setting above it
                take(*last_);
                kept_.keys[last_].push_back(line.text);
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
        add(kept_.keys[&key], pending_);
        pending_.clear();
        begun_ = true;
        last_ = &key;
        any_ = &key;
    }

    // A new section: what touches its head goes with its first key, what stands above that belongs to the key before.
    void section(const Line& line, Head head) {
        Lines touching;
        if (foreign_) {
            foreign_ = false;
            if (head != Head::foreign) {
                move_touching(kept_.rest, touching);
            }
        } else if (begun_) {
            move_touching(pending_, touching);
        }
        give_back(pending_);
        begun_ = true;
        last_ = nullptr;
        if (head == Head::foreign) {
            foreign_ = true;
            if (!kept_.rest.empty()) {
                kept_.rest.emplace_back();
            }
            kept_.rest.insert(kept_.rest.end(), touching.begin(), touching.end());
            kept_.rest.push_back(line.text);
            touching.clear();
        }
        pending_ = std::move(touching);
    }

    // Lines without a key below them: to the last key, else to the top.
    void give_back(Lines& lines) {
        add(any_ != nullptr ? kept_.keys[any_] : kept_.top, lines);
        lines.clear();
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

    const std::vector<Line>& lines_;
    const std::vector<bool>& program_;
    Kept kept_;
    Lines pending_;              // comments and blank lines not yet given to a key
    const Key* last_ = nullptr;  // the last key in this section
    const Key* any_ = nullptr;   // the last key at all
    bool begun_ = false;         // a key or a section has come
    bool foreign_ = false;       // inside a section of the player: its lines stay together
};

void append(Lines& out, const Lines& lines) {
    out.insert(out.end(), lines.begin(), lines.end());
}

void append(Lines& out, const std::vector<Lines>& groups) {
    for (const Lines& group : groups) {
        append(out, group);
    }
}

// The new file: today's sections, headings and comments with what the player had.
Lines written_anew(const Kept& kept, RuleNames rules) {
    Lines out;
    append(out, file_head());
    if (!kept.top.empty()) {
        out.emplace_back();
        append(out, kept.top);
    }
    const PlayerConfig standard = silent_file_config();  // a missing line keeps what it meant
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
                append(out, heading_notes(heading, rules));
            }
            out.emplace_back();
            append(out, key_comment(key));
            if (!kept.set.contains(&key) && !key.old) {
                append(out, key_lines(key, key.write(standard)));
            }
            if (own != kept.keys.end()) {
                append(out, own->second);
            }
        }
    }
    if (!kept.rest.empty()) {
        out.emplace_back();
        add_comment(out, kUnknownLines);
        append(out, kept.rest);
    }
    return out;
}

// The first line of the player that is not in the new text as often as in the old one; empty when all are there.
std::string lost_line(const std::vector<Line>& before, const std::vector<bool>& program, const std::vector<Line>& now) {
    std::multiset<std::string, std::less<>> there;
    for (const Line& line : now) {
        there.emplace(line.text);
    }
    for (std::size_t i = 0; i < before.size(); ++i) {
        const Head head = head_of(before[i]);
        if (program[i] || trim(before[i].text).empty() || head == Head::ours || head == Head::old) {
            continue;
        }
        const auto at = there.find(before[i].text);
        if (at == there.end()) {
            return before[i].text;
        }
        there.erase(at);
    }
    return {};
}

}  // namespace

RearrangedConfig rearrange_config(std::string_view text, RuleNames rules) {
    using State = RearrangedConfig::State;
    const TextLines old = split_lines(text);
    const auto any_head = [&old](Head kind) {
        return std::ranges::any_of(old.lines, [kind](const Line& line) { return head_of(line) == kind; });
    };
    const bool older = any_head(Head::old);
    if (!older && any_head(Head::ours)) {
        return {.state = State::in_order};
    }
    if (!older && std::ranges::none_of(old.lines, [](const Line& line) { return line.key != nullptr; })) {
        return {};
    }
    if (text.find('\0') != std::string_view::npos) {
        return {.state = State::refused, .problem = "it is no plain text file"};
    }
    const std::vector<bool> program = written_by_program(old.lines, rules);
    const Kept kept = Collector(old.lines, program).collect();
    TextLines fresh{.lines = {}, .end = old.end, .byte_order_mark = old.byte_order_mark};
    for (std::string& line : written_anew(kept, rules)) {
        fresh.lines.push_back({.text = std::move(line)});
    }
    RearrangedConfig out{.state = State::done, .text = join_lines(fresh)};
    // Nothing is taken on trust: the new text has to say the same and to hold every line of the player.
    if (!(parse_config(out.text).config == parse_config(text).config)) {
        return {.state = State::refused, .problem = "a setting would get another value"};
    }
    if (const std::string lost = lost_line(old.lines, program, split_lines(out.text).lines); !lost.empty()) {
        return {.state = State::refused, .problem = "a line of it would be lost"};
    }
    OPENMOO2_LOG_DEBUG("core", "configuration put in order: {} lines before, {} now", old.lines.size(),
                       fresh.lines.size());
    return out;
}

}  // namespace openmoo2
