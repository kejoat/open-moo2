// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The document of the campaign editor: trees, commands and their way back (document.hpp).
#include "openmoo2/editor/document.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <map>
#include <ranges>
#include <set>
#include <utility>

#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/core/json_words.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::editor {
namespace {

using campaign::Fault;
using campaign::PackageFiles;
using campaign::Problem;

constexpr std::string_view kMain = "campaign.json";

// The script of a campaign is no JSON: in the tree it is one text, in the file the letters themselves (#159).
bool is_script(std::string_view name) noexcept {
    return name == campaign::kScriptFile;
}

// The place of a member in its object, its size when there is none.
std::size_t member_at(const JsonValue& object, std::string_view key) noexcept {
    const auto found = std::ranges::find(object.members, key, &JsonMember::key);
    return static_cast<std::size_t>(found - object.members.begin());
}

// The part of a value a step leads to, nullptr when there is none.
const JsonValue* part_of(const JsonValue& v, const Step& step) noexcept {
    if (const auto* key = std::get_if<std::string>(&step)) {
        return v.is_object() ? v.find(*key) : nullptr;
    }
    const std::size_t i = *std::get_if<std::size_t>(&step);
    return v.is_array() && i < v.items.size() ? &v.items[i] : nullptr;
}

// Calls `use(value, path)` for every value of the tree in the order of the file, until it returns false.
template <class F>
bool each_value(const JsonValue& v, Path& path, F&& use) {
    if (!use(v, path)) {
        return false;
    }
    for (std::size_t i = 0; i < v.items.size(); ++i) {
        path.emplace_back(i);
        const bool on = each_value(v.items[i], path, use);
        path.pop_back();
        if (!on) {
            return false;
        }
    }
    for (const JsonMember& m : v.members) {
        path.emplace_back(m.key);
        const bool on = each_value(m.value, path, use);
        path.pop_back();
        if (!on) {
            return false;
        }
    }
    return true;
}

// The first value that begins in the line of a file; empty = none does.
Path value_in_line(const JsonValue& file, std::string_view name, std::uint32_t line) {
    Path path{std::string{name}}, found;
    each_value(file, path, [&](const JsonValue& v, const Path& at) {
        if (v.line == line) {
            found = at;
        }
        return v.line < line;
    });
    return found;
}

// Whether two runs of the reader mean the same mistake; the lines differ on purpose.
bool same_problem(const Problem& a, const Problem& b) {
    return a.warning == b.warning && a.file == b.file && a.station == b.station && a.text == b.text;
}

// Whether this program can tell the parts of the campaign apart: a campaign, and of its major format.
bool is_ours(const JsonValue& main) {
    const JsonValue* format = main.find("format");
    const auto version = campaign::format_version(main);
    return format != nullptr && format->is_string() && format->string == campaign::kFormatName &&
           (!version || version->major == campaign::kFormatMajor);
}

// Everything the game says about the files.
thread_local std::size_t asked = 0;  // times_judged()

std::vector<Problem> judge(PackageFiles files) {
    ++asked;
    auto package = campaign::open_package(std::move(files));
    return package ? (*package)->warnings : package.error();
}

// Why the game would not take these files, whatever they hold: a name, a size, their number.
Words limits_of(const PackageFiles& files) {
    // Whoever reads the folder counts the files of texts; fault_of_files counts all of them, and without a script there
    // would be room for one more that nobody could open again (#2787).
    constexpr std::ptrdiff_t kMostLanguages = 30;
    if (std::ranges::count_if(files.files, [](const auto& f) { return f.first.starts_with("text/"); }) >
        kMostLanguages) {
        return {std::format("more than {} languages", kMostLanguages),
                std::format("mehr als {} Sprachen", kMostLanguages)};
    }
    return {campaign::fault_of_files(files), campaign::fault_of_files(files, true)};
}

// The files that the commands change.
std::set<std::string> touched(const std::vector<Command>& commands) {
    std::set<std::string> out;
    for (const Command& c : commands) {
        if (!c.at.empty()) {
            if (const auto* name = std::get_if<std::string>(&c.at.front())) {
                out.insert(*name);
            }
        }
    }
    return out;
}

}  // namespace

Problem cannot_open(std::string en, std::string de) {
    return {.file = std::string{kMain}, .text = std::move(en), .text_de = std::move(de), .fault = Fault::cannot_open};
}

std::string path_text(const Path& path) {
    std::string out;
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (const auto* key = std::get_if<std::string>(&path[i])) {
            out += i == 0 ? "" : i == 1 ? ": " : ".";
            out += *key;
        } else {
            out += std::format("[{}]", *std::get_if<std::size_t>(&path[i]));
        }
    }
    return out;
}

Command set_value(Path at, JsonValue value) {
    return {.kind = Command::Kind::set, .at = std::move(at), .value = std::move(value)};
}
Command insert_value(Path at, JsonValue value, std::size_t to) {
    return {.kind = Command::Kind::insert, .at = std::move(at), .value = std::move(value), .to = to};
}
Command erase_value(Path at) {
    return {.kind = Command::Kind::erase, .at = std::move(at)};
}
Command move_value(Path at, std::size_t to) {
    return {.kind = Command::Kind::move, .at = std::move(at), .to = to};
}

JsonValue text_value(std::string_view text) {
    JsonValue v;
    v.type = JsonValue::Type::string;
    v.string = text;
    return v;
}
JsonValue number_value(std::int64_t number) {
    JsonValue v;
    v.type = JsonValue::Type::integer;
    v.integer = number;
    return v;
}
JsonValue truth_value(bool truth) {
    JsonValue v;
    v.type = JsonValue::Type::boolean;
    v.boolean = truth;
    return v;
}

// ---- opening ----

Expected<Document, std::vector<Problem>> Document::open(const PackageFiles& files) {
    std::vector<Problem> problems;
    if (const Words fault = limits_of(files); !fault.empty()) {
        problems.push_back(
            cannot_open(fault.en, std::format("Das ist keine Kampagne, die sich öffnen lässt ({}).", fault.de)));
        return Unexpected{std::move(problems)};
    }
    Document out;
    out.root_.type = JsonValue::Type::object;
    out.hand_.passed_over = files.passed_over;
    for (const auto& [name, text] : files.files) {
        if (is_script(name)) {
            out.hand_.of_author.push_back({.as_written = {name, text}, .tidy = text});
            out.tidy_.push_back({name, text});
            out.root_.members.push_back({name, text_value(text)});
            continue;
        }
        JsonParseResult read = parse_json(text);
        if (!read.value) {
            JsonWords words = json_words(read);
            problems.push_back(
                {.file = name, .line = words.line, .text = std::move(words.en), .text_de = std::move(words.de)});
            continue;
        }
        if (text.find("\r\n") != std::string::npos) {
            out.hand_.windows_ends.insert(name);
        }
        std::string tidy = out.written(name, *read.value);
        // Our layout can be longer than the author's: such a file could be opened once and never again.
        if (tidy.size() > campaign::kMaxTextFile) {
            problems.push_back(campaign::numbered(
                Fault::file_too_large, {std::to_string(tidy.size()), std::to_string(campaign::kMaxTextFile)}, name));
            continue;
        }
        out.hand_.of_author.push_back({.as_written = {name, text}, .tidy = tidy});
        out.tidy_.push_back({name, std::move(tidy)});
        out.root_.members.push_back({name, std::move(*read.value)});
    }
    // The same for all files together.
    PackageFiles tidy;
    for (const FileText& f : out.tidy_) {
        tidy.files.emplace_back(f.name, f.text);
    }
    if (const Words fault = problems.empty() ? limits_of(tidy) : Words{}; !fault.empty()) {
        problems.push_back(cannot_open(std::format("written tidily, {}", fault.en),
                                       std::format("Ordentlich geschrieben ist die Kampagne zu groß ({}).", fault.de)));
    }
    if (!problems.empty()) {
        return Unexpected{std::move(problems)};
    }
    // A campaign at all, and one whose parts this program can tell apart? The words are the reader's.
    const JsonValue& main = *out.root_.find(kMain);
    const JsonValue* format = main.find("format");
    if (!is_ours(main)) {
        const std::uint32_t line = format != nullptr ? format->line : 0;
        const bool named = format != nullptr && format->is_string() && format->string == campaign::kFormatName;
        for (Problem& p : judge(files)) {
            if (named ? p.fault == Fault::other_format : p.file == kMain && !p.warning && p.line >= line) {
                problems.push_back(std::move(p));
                break;
            }
        }
        if (problems.empty()) {
            problems.push_back(cannot_open("this is no campaign", "Das ist keine Kampagne."));
        }
        return Unexpected{std::move(problems)};
    }
    return out;
}

// ---- looking ----

JsonValue* Document::place(const Path& path, std::size_t steps) noexcept {
    const JsonValue* v = &root_;
    for (std::size_t i = 0; i < steps && v != nullptr; ++i) {
        v = part_of(*v, path[i]);
    }
    return const_cast<JsonValue*>(v);  // NOLINT(cppcoreguidelines-pro-type-const-cast): root_ is ours
}

const JsonValue* Document::find(const Path& path) const noexcept {
    const JsonValue* v = &root_;
    for (std::size_t i = 0; i < path.size() && v != nullptr; ++i) {
        v = part_of(*v, path[i]);
    }
    return v;
}

const Document::FileText* Document::text_of(const std::vector<FileText>& list, std::string_view name) const noexcept {
    const auto found = std::ranges::find(list, name, &FileText::name);
    return found == list.end() ? nullptr : &*found;
}

std::vector<std::string> Document::file_names() const {
    std::vector<std::string> out;
    for (const JsonMember& m : root_.members) {
        out.push_back(m.key);
    }
    return out;
}

std::string Document::written(std::string_view name, const JsonValue& tree) const {
    if (is_script(name)) {
        return tree.string;
    }
    const std::string text = write_json(tree);
    if (!hand_.windows_ends.contains(name)) {
        return text;
    }
    std::string out;  // inside of a string a line end is written as \n, so every one here is the layout's
    out.reserve(text.size() + text.size() / 16);
    for (const char c : text) {
        out += c == '\n' ? "\r\n" : std::string_view{&c, 1};
    }
    return out;
}

std::string Document::file_text(std::string_view name) const {
    const FileText* now = text_of(tidy_, name);
    if (now == nullptr) {
        return {};
    }
    const auto author =
        std::ranges::find_if(hand_.of_author, [&](const OfAuthor& a) { return a.as_written.name == name; });
    return author != hand_.of_author.end() && author->tidy == now->text ? author->as_written.text : now->text;
}

PackageFiles Document::files() const {
    PackageFiles out;
    for (const JsonMember& m : root_.members) {
        out.files.emplace_back(m.key, file_text(m.key));
    }
    std::ranges::sort(out.files);
    out.passed_over = hand_.passed_over;
    return out;
}

std::vector<Problem> Document::problems() const {
    const campaign::EveryProblem every;
    return judge(files());
}

Document Document::without_steps() const {
    Document out;
    out.root_ = root_;
    out.tidy_ = tidy_;
    out.hand_ = hand_;
    return out;
}

std::size_t times_judged() noexcept {
    return asked;
}

std::vector<Finding> Document::check(std::size_t* untold) const {
    const PackageFiles now = files();
    // Everything is asked for: a language that has just been begun must not push the other warnings out of the list.
    const campaign::EveryProblem every;
    std::vector<Problem> problems = judge(now);
    std::vector<Finding> out;
    // Mistakes, warnings; and two that the editor counts itself: texts without a translation, stations nobody comes to.
    std::array<std::size_t, 4> told{};
    std::size_t left_out = 0;
    if (untold != nullptr) {
        *untold = 0;
    }
    if (problems.empty()) {
        return out;
    }
    // The reader names a line, and a line can hold many values. So it reads the same campaign once more with a line for
    // each: the same mistakes come in the same order, now with the place of their value. That takes as long as the
    // first time, so only when one of them has a line. A text without a translation has none, and a campaign that is
    // being translated has hundreds of those after every letter.
    const bool placed = std::ranges::any_of(problems, [](const Problem& p) { return p.line != 0; });
    PackageFiles apart{.passed_over = now.passed_over};
    std::map<std::string, JsonValue, std::less<>> lined, shown;  // the trees with the lines of both writings
    for (const auto& [name, text] : now.files) {
        if (!placed) {
            break;
        }
        if (is_script(name)) {
            apart.files.emplace_back(name, text);  // its lines are its own
            continue;
        }
        const JsonValue* tree = root_.find(name);
        apart.files.emplace_back(name, write_json_lines(*tree));
        lined[name] = parse_json(apart.files.back().second).value.value_or(JsonValue{});
        shown[name] = parse_json(text).value.value_or(JsonValue{});
    }
    const std::vector<Problem> again = placed ? judge(std::move(apart)) : std::vector<Problem>{};
    const bool match = std::ranges::equal(problems, again, same_problem);
    for (std::size_t i = 0; i < problems.size(); ++i) {
        const std::size_t kind = problems[i].fault == Fault::translation_missing ? 2
                                 : problems[i].fault == Fault::never_reached     ? 3
                                 : problems[i].warning                           ? 1
                                                                                 : 0;
        // Texts without a translation are only counted, so each of them has to be there.
        if (++told[kind] > campaign::kMaxProblems && kind != 2) {
            left_out += kind < 2 ? std::size_t{1} : std::size_t{0};
            continue;
        }
        Finding found{.problem = std::move(problems[i])};  // there can be thousands after every letter
        const std::string& name = found.problem.file;
        if (found.problem.line != 0 && shown.contains(name)) {
            found.at = match ? value_in_line(lined[name], name, again[i].line)
                             : value_in_line(shown[name], name, found.problem.line);
        } else if (now.find(name) != nullptr) {
            found.at = {name};
        }
        out.push_back(std::move(found));
    }
    if (untold != nullptr) {
        *untold = left_out;
    }
    return out;
}

// ---- changing ----

Expected<Command, Words> Document::apply(Command c) {
    const auto refuse = [&](std::string_view en, std::string_view de) {
        const std::string at = path_text(c.at);
        return Unexpected<Words>{{std::format("{}: {}", at, en), std::format("{}: {}", at, de)}};
    };
    if (c.at.empty()) {
        return refuse("no place is named", "es ist keine Stelle genannt");
    }
    JsonValue* parent = place(c.at, c.at.size() - 1);
    if (parent == nullptr) {
        return refuse("there is no such place", "diese Stelle gibt es nicht");
    }
    const auto* key = std::get_if<std::string>(&c.at.back());
    if (key != nullptr ? !parent->is_object() : !parent->is_array()) {
        return key != nullptr ? refuse("there is no object here", "hier steht kein Objekt")
                              : refuse("there is no list here", "hier steht keine Liste");
    }
    const std::size_t size = key != nullptr ? parent->members.size() : parent->items.size();
    const std::size_t at = key != nullptr ? member_at(*parent, *key) : *std::get_if<std::size_t>(&c.at.back());
    const auto offset = [](std::size_t i) { return static_cast<std::ptrdiff_t>(i); };
    const bool there = at < size;
    switch (c.kind) {
        case Command::Kind::set: {
            if (there) {
                JsonValue& old = key != nullptr ? parent->members[at].value : parent->items[at];
                std::swap(old, c.value);
                return c;
            }
            if (key == nullptr) {
                return refuse(std::format("the list has {} entries", size),
                              std::format("die Liste hat {} Einträge", size));
            }
            parent->members.push_back({*key, std::move(c.value)});
            return erase_value(std::move(c.at));
        }
        case Command::Kind::insert:
            if (key != nullptr) {
                if (there) {
                    return refuse("there is one already", "das gibt es schon");
                }
                parent->members.insert(parent->members.begin() + offset(std::min(c.to, size)),
                                       {*key, std::move(c.value)});
            } else {
                if (at > size) {
                    return refuse(std::format("the list has {} entries", size),
                                  std::format("die Liste hat {} Einträge", size));
                }
                parent->items.insert(parent->items.begin() + offset(at), std::move(c.value));
            }
            return erase_value(std::move(c.at));
        case Command::Kind::erase: {
            if (!there) {
                return refuse("there is nothing", "hier ist nichts");
            }
            JsonValue old;
            if (key != nullptr) {
                old = std::move(parent->members[at].value);
                parent->members.erase(parent->members.begin() + offset(at));
            } else {
                old = std::move(parent->items[at]);
                parent->items.erase(parent->items.begin() + offset(at));
            }
            return insert_value(std::move(c.at), std::move(old), at);
        }
        case Command::Kind::move: {
            if (!there) {
                return refuse("there is nothing", "hier ist nichts");
            }
            const std::size_t to = std::min(c.to, size - 1);
            const auto turn = [&](auto& list) {
                const auto from = list.begin() + offset(at), goal = list.begin() + offset(to);
                if (at < to) {
                    std::rotate(from, from + 1, goal + 1);
                } else {
                    std::rotate(goal, from, from + 1);
                }
            };
            if (key != nullptr) {
                turn(parent->members);
            } else {
                turn(parent->items);
                c.at.back() = to;
            }
            c.to = at;
            return c;
        }
    }
    return refuse("no such command", "diesen Befehl gibt es nicht");
}

Words Document::renew(const std::set<std::string>& names) {
    Words fault;
    for (const std::string& name : names) {
        const auto old = std::ranges::find(tidy_, name, &FileText::name);
        const JsonValue* tree = root_.find(name);
        if (tree == nullptr) {
            if (old != tidy_.end()) {
                tidy_.erase(old);
            }
            continue;
        }
        std::string text = written(name, *tree);
        // The reader of the files decides what a value may be: whatever it would not give back does not go in.
        if (is_script(name)) {
            fault = tree->is_string() ? fault
                                      : Words{std::format("{}: a script is one text", name),
                                              std::format("{}: Ein Skript ist ein einziger Text", name)};
        } else if (const JsonParseResult read = parse_json(text); !read.value) {
            const JsonWords words = json_words(read);
            fault = {std::format("{}: {}", name, words.en), std::format("{}: {}", name, words.de)};
        } else if (!same_json(*read.value, *tree)) {
            fault = {std::format("{}: a value that a file cannot hold", name),
                     std::format("{}: ein Wert, den eine Datei nicht fassen kann", name)};
        }
        if (old != tidy_.end()) {
            old->text = std::move(text);
        } else {
            tidy_.push_back({name, std::move(text)});
        }
    }
    if (const JsonValue* main = root_.find(kMain); fault.empty() && main != nullptr && !is_ours(*main)) {
        fault = {std::format("{}: with another \"format\" the campaign could not be opened again", kMain),
                 std::format("{}: Mit einem anderen \"format\" ließe sich die Kampagne nicht mehr öffnen", kMain)};
    }
    if (!fault.empty()) {
        return fault;
    }
    // Both writings must stay below the limits: a file can go back to its author's bytes.
    PackageFiles tidy;
    for (const FileText& f : tidy_) {
        tidy.files.emplace_back(f.name, f.text);
    }
    fault = limits_of(tidy);
    return fault.empty() ? limits_of(files()) : fault;
}

void Document::take_back(std::vector<Command>& back) {
    for (Command& c : back | std::views::reverse) {
        if (auto forth = apply(std::move(c))) {
            c = std::move(*forth);
        } else {
            OPENMOO2_LOG_ERROR("editor", "a step does not lead back: {}", forth.error().en);  // a fault of apply()
        }
    }
    std::ranges::reverse(back);
}

ChangeResult Document::apply_all(std::vector<Command> commands, std::vector<Command>& back, bool whole) {
    Words fault;
    // The game reads no file with more texts than this. One that has too many already may get fewer.
    const auto texts_in = [this](const std::string& file) {
        const JsonValue* texts = file.starts_with("text/") ? root_.find(file) : nullptr;
        return texts != nullptr ? texts->members.size() : std::size_t{0};
    };
    std::map<std::string, std::size_t> before;
    for (const JsonMember& m : root_.members) {
        before.emplace(m.key, texts_in(m.key));
    }
    for (Command& c : commands) {
        auto done = apply(std::move(c));
        if (!done) {
            fault = done.error();
            break;
        }
        back.push_back(std::move(*done));
    }
    for (const std::string& file : whole ? std::set<std::string>{} : touched(back)) {
        if (const std::size_t now = texts_in(file); fault.empty() && now > campaign::kMaxTexts && now > before[file]) {
            fault = {std::format("{} would have {} texts, at most {} are possible.", file, now, campaign::kMaxTexts),
                     std::format("{} hätte {} Texte, möglich sind höchstens {}.", file, now, campaign::kMaxTexts)};
        }
    }
    if (fault.empty()) {
        fault = renew(touched(back));
    }
    if (!fault.empty()) {
        take_back(back);
        (void)renew(touched(back));
        back.clear();
        OPENMOO2_LOG_DEBUG("editor", "refused: {}", log::untrusted(fault.en));
        return Unexpected{std::move(fault)};
    }
    return std::monostate{};
}

ChangeResult Document::change(std::string name, std::vector<Command> commands) {
    std::vector<Command> back;
    if (auto done = apply_all(std::move(commands), back); !done) {
        return done;
    }
    finish_typing();
    if (back.empty()) {
        return std::monostate{};
    }
    remember({.name = std::move(name), .back = std::move(back)});
    return std::monostate{};
}

bool Document::join(std::vector<Command> commands) {
    std::vector<Command> back;
    if (done_.empty() || !apply_all(std::move(commands), back)) {
        return false;
    }
    finish_typing();
    std::ranges::move(back, std::back_inserter(done_.back().back));
    return true;
}

void Document::remember(Done step) {
    OPENMOO2_LOG_DEBUG("editor", "step {}: {} ({} changes)", done_.size() + 1, log::untrusted(step.name),
                       step.back.size());
    forgotten_ = Forgotten{.undone = std::exchange(undone_, {})};
    done_.push_back(std::move(step));
    if (done_.size() > kMaxSteps) {
        forgotten_->oldest = std::move(done_.front());
        done_.erase(done_.begin());
    }
}

void Document::tidy() noexcept {
    forgotten_.reset();
    hand_.of_author.clear();
    for (std::vector<Done>* steps : {&done_, &undone_}) {
        for (Done& step : *steps) {
            if (step.hand) {
                step.hand->of_author.clear();
            }
        }
    }
}

ChangeResult Document::type(std::string name, Path at, JsonValue value, std::vector<Command> before) {
    if (typing_ == at && !done_.empty()) {
        // The step knows already what stood here before the first letter.
        std::vector<Command> back, one;
        one.push_back(set_value(std::move(at), std::move(value)));
        return apply_all(std::move(one), back);
    }
    // A slip by hand, a list in the place of a text perhaps: the first letter would take all of it away.
    if (const JsonValue* now = find(at); now != nullptr && value.is_string() && !now->is_string()) {
        const std::string place = path_text(at);
        return Unexpected<Words>{
            {std::format("{}: something else than a text stands here. Repair it in the file first.", place),
             std::format("{}: Hier steht etwas anderes als ein Text. Bringe das zuerst in der Datei in Ordnung.",
                         place)}};
    }
    before.push_back(set_value(at, std::move(value)));
    if (auto done = change(std::move(name), std::move(before)); !done) {
        return done;
    }
    typing_ = std::move(at);
    return std::monostate{};
}

ChangeResult Document::take(std::string name, const PackageFiles& files) {
    auto other = open(files);
    if (!other) {
        return Unexpected<Words>{{campaign::sentences_of(other.error()), campaign::sentences_of(other.error(), true)}};
    }
    std::vector<Command> commands;
    for (const JsonMember& m : root_.members) {
        if (other->root_.find(m.key) == nullptr) {
            commands.push_back(erase_value({m.key}));
        }
    }
    for (JsonMember& m : other->root_.members) {
        const JsonValue* mine = root_.find(m.key);
        if (mine == nullptr || !same_json(*mine, m.value)) {
            commands.push_back(set_value({m.key}, std::move(m.value)));
        }
    }
    // The author's bytes and line ends are those of the other files now, so nothing is written again for its layout
    // only.
    const bool same_bytes = this->files().files == other->files().files;
    std::swap(hand_, other->hand_);
    std::vector<Command> back;
    if (auto done = apply_all(std::move(commands), back, true); !done) {
        std::swap(hand_, other->hand_);
        return done;
    }
    finish_typing();
    tidy_ = std::move(other->tidy_);
    if (!same_bytes) {
        remember({.name = std::move(name), .back = std::move(back), .hand = std::move(other->hand_)});
    }
    return std::monostate{};
}

// ---- undo and redo ----

bool Document::step(std::vector<Done>& from, std::vector<Done>& to) {
    finish_typing();
    if (from.empty()) {
        return false;
    }
    forgotten_.reset();
    Done step = std::move(from.back());
    from.pop_back();
    take_back(step.back);
    std::set<std::string> names = touched(step.back);
    if (step.hand) {
        std::swap(hand_, *step.hand);
        for (const JsonMember& m : root_.members) {
            names.insert(m.key);  // the ends of the lines can be others
        }
    }
    if (const Words fault = renew(names); !fault.empty()) {
        OPENMOO2_LOG_ERROR("editor", "a step leads to files that cannot be read: {}", fault.en);  // cannot happen
    }
    to.push_back(std::move(step));
    return true;
}

bool Document::undo() {
    return step(done_, undone_);
}
void Document::drop_last() {
    std::optional<Forgotten> before = std::move(forgotten_);
    if (!undo()) {
        return;
    }
    undone_.pop_back();
    if (before) {
        undone_ = std::move(before->undone);
        if (before->oldest) {
            done_.insert(done_.begin(), std::move(*before->oldest));
        }
    }
}
bool Document::redo() {
    return step(undone_, done_);
}

}  // namespace openmoo2::editor
