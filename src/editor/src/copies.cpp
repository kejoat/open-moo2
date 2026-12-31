// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Older states of a campaign as folders (copies.hpp).
#include "openmoo2/editor/copies.hpp"

#include <algorithm>
#include <array>
#include <ctime>
#include <format>
#include <set>
#include <system_error>
#include <utility>

#include "file_words.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/core/local_time.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/editor/document.hpp"

namespace openmoo2::editor {
namespace {

namespace fs = std::filesystem;
using campaign::PackageFiles;

constexpr std::string_view kMain = "campaign.json", kAbout = "copy.json", kUnfinished = "unfinished";
constexpr std::array<std::string_view, 4> kKinds{"day", "pack", "outside", "named"};

const BeforeEachStep* watching = nullptr;  // tests only, one thread

std::string kind_name(CopyKind kind) {
    return std::string{kKinds[static_cast<std::size_t>(kind) % kKinds.size()]};
}

JsonValue object(std::vector<JsonMember> members) {
    JsonValue v;
    v.type = JsonValue::Type::object;
    v.members = std::move(members);
    return v;
}
std::string string_in(const JsonValue& v, std::string_view key) {
    const JsonValue* m = v.find(key);
    return m != nullptr && m->is_string() ? m->string : std::string{};
}

// What a copy says about itself; nullopt = there is none, or it is not complete.
std::optional<JsonValue> about(const fs::path& folder) {
    std::error_code ec;
    if (!fs::is_regular_file(folder / kMain, ec)) {
        return std::nullopt;
    }
    const auto text = read_file_text(folder / kAbout, kSmallFile);
    if (!text) {
        return std::nullopt;
    }
    return parse_json(*text).value;
}

// Takes a copy away: first what makes it complete, then the rest that we have written. Anything else stays, and its
// folder with it.
void drop(const fs::path& folder) {
    std::error_code ec;
    BeforeEachStep::now();
    fs::remove(folder / kMain, ec);
    if (fs::exists(folder / kMain, ec)) {
        return;  // held by another program: it stays complete
    }
    std::vector<fs::path> texts;
    for (auto it = fs::directory_iterator(folder / "text", ec); !ec && it != fs::directory_iterator();
         it.increment(ec)) {
        if (const auto name = listed_name(it->path()); name && name->ends_with(".json")) {
            texts.push_back(it->path());
        }
    }
    for (const fs::path& text : texts) {
        BeforeEachStep::now();
        fs::remove(text, ec);
    }
    BeforeEachStep::now();
    const fs::path script = folder / path_from_text(campaign::kScriptFile);
    fs::remove(script, ec);
    fs::remove(script.parent_path(), ec);
    BeforeEachStep::now();
    fs::remove(folder / "text", ec);
    fs::remove(folder / kAbout, ec);
    fs::remove(folder, ec);
}

// Writes a copy whole; why not, empty = it is there.
Words write_copy(const fs::path& folder, const PackageFiles& files, const JsonValue& what) {
    std::error_code ec;
    BeforeEachStep::now();
    if (fs::exists(folder, ec)) {
        drop(folder);  // an older one, or what a stop has left of one
        if (fs::exists(folder / kMain, ec)) {
            // Never two states in one.
            return {"an older copy cannot be taken away; another program holds it",
                    "Eine ältere Kopie lässt sich nicht wegnehmen; ein anderes Programm hält sie fest"};
        }
    }
    const auto put = [&](std::string_view name, std::string_view text) {
        BeforeEachStep::now();
        const fs::path file = folder / path_from_text(name);
        std::error_code made;  // without the folder the writing itself fails and says so
        fs::create_directories(file.parent_path(), made);
        const auto problem = replace_file(file, bytes_of(text));
        if (!problem) {
            return Words{};
        }
        const Words words = file_words(name, *problem, text.size());
        return Words{std::format("copy of {}", words.en), std::format("Kopie von {}", words.de)};
    };
    Words fault = put(kAbout, write_json(what));
    for (const auto& [name, text] : files.files) {
        if (fault.empty() && name != kMain) {
            fault = put(name, text);
        }
    }
    const std::string* main = files.find(kMain);
    if (fault.empty()) {
        fault = main == nullptr
                    ? Words{std::format("copy: there is no {}", kMain), std::format("Kopie: {} fehlt", kMain)}
                    : put(kMain, *main);
    }
    if (!fault.empty()) {
        drop(folder);
    }
    return fault;
}

}  // namespace

std::string Moment::date() const {
    return std::format("{:04}-{:02}-{:02}", year, month, day);
}
std::string Moment::text() const {
    return std::format("{} {:02}:{:02}:{:02}", date(), hour, minute, second);
}

Moment now() {
    const std::time_t when = std::time(nullptr);
    const std::optional<std::tm> read = local_time(when);
    const bool ok = read.has_value();
    const std::tm local = read.value_or(std::tm{});
    return ok ? Moment{.year = local.tm_year + 1900,
                       .month = local.tm_mon + 1,
                       .day = local.tm_mday,
                       .hour = local.tm_hour,
                       .minute = local.tm_min,
                       .second = local.tm_sec}
              : Moment{};
}

Expected<fs::path, Words> Copies::keep(const PackageFiles& files, CopyKind kind, const Moment& when,
                                       std::string_view name) {
    const std::string program{version_string()};
    const std::vector<Copy> there = list();
    if (kind == CopyKind::day) {
        const auto same = std::ranges::find_if(there, [&](const Copy& c) {
            return c.kind == CopyKind::day && c.program == program && c.time.starts_with(when.date());
        });
        if (same != there.end()) {
            return same->folder;
        }
    }
    // A name of its own, also for two in one second.
    const std::string base =
        std::format("{}-{:02}{:02}{:02}-{}", when.date(), when.hour, when.minute, when.second, kind_name(kind));
    fs::path folder = folder_ / base;
    const auto taken = [&](const fs::path& f) {
        return std::ranges::any_of(there, [&](const Copy& c) { return c.folder == f; });
    };
    for (std::size_t n = 2; taken(folder); ++n) {
        folder = folder_ / std::format("{}-{}", base, n);
    }
    Words fault = write_copy(folder, files,
                             object({{"kind", text_value(kind_name(kind))},
                                     {"name", text_value(name)},
                                     {"time", text_value(when.text())},
                                     {"program", text_value(program)}}));
    if (!fault.empty()) {
        OPENMOO2_LOG_WARN("editor", "no copy in '{}': {}", log::path_str(folder), fault.en);
        return Unexpected{std::move(fault)};
    }
    OPENMOO2_LOG_INFO("editor", "copy kept: '{}'", log::path_str(folder));
    // The oldest go, never the new one and never a named one.
    std::size_t kept = 1;
    for (const Copy& c : there) {
        if (c.kind != CopyKind::named && ++kept > kMostCopies) {
            drop(c.folder);
        }
    }
    return folder;
}

std::vector<Copy> Copies::list() const {
    constexpr std::size_t kMostEntries = 2000;  // looked at; a folder with more is not ours alone
    std::vector<Copy> out;
    std::error_code ec;
    std::size_t seen = 0;
    for (auto it = fs::directory_iterator(folder_, ec); !ec && it != fs::directory_iterator() && ++seen <= kMostEntries;
         it.increment(ec)) {
        const auto name = listed_name(it->path());
        const auto what = name && *name != kUnfinished ? about(it->path()) : std::nullopt;
        if (!what) {
            continue;
        }
        const auto kind = std::ranges::find(kKinds, std::string_view{string_in(*what, "kind")});
        if (kind == kKinds.end()) {
            continue;
        }
        out.push_back({.folder = it->path(),
                       .kind = static_cast<CopyKind>(kind - kKinds.begin()),
                       .name = string_in(*what, "name"),
                       .time = string_in(*what, "time"),
                       .program = string_in(*what, "program")});
    }
    std::ranges::sort(out, [](const Copy& a, const Copy& b) {
        return a.time != b.time ? a.time > b.time : a.folder.native() > b.folder.native();
    });
    return out;
}

Expected<PackageFiles, Words> Copies::read(const Copy& copy) {
    auto files = campaign::read_folder(copy.folder);
    if (!files) {
        const auto again = campaign::read_folder(copy.folder, true);
        return Unexpected<Words>{{files.error(), again ? files.error() : again.error()}};
    }
    return std::move(*files);
}

// ---- a writing of several files ----

Words Copies::begin(const Unfinished& writing, const Moment& when) {
    std::vector<JsonMember> before;
    for (const auto& [name, hash] : writing.before) {
        before.push_back({name, text_value(hash)});
    }
    std::vector<JsonMember> after;
    for (const auto& [name, text] : writing.after.files) {
        after.push_back({name, text_value(sha256_hex(text))});
    }
    return write_copy(folder_ / kUnfinished, writing.after,
                      object({{"time", text_value(when.text())},
                              {"mark", text_value(writing.mark)},
                              {"before", object(std::move(before))},
                              {"after", object(std::move(after))}}));
}

void Copies::finished() {
    std::error_code ec;
    if (fs::exists(folder_ / kUnfinished, ec)) {
        drop(folder_ / kUnfinished);
        if (fs::exists(folder_ / kUnfinished / kMain, ec)) {
            fs::remove(folder_ / kUnfinished / kAbout, ec);  // held: without this it is no note any more
        }
    }
}

std::optional<Copies::Unfinished> Copies::unfinished() const {
    const fs::path folder = folder_ / kUnfinished;
    const auto what = about(folder);
    const JsonValue* before = what ? what->find("before") : nullptr;
    if (before == nullptr) {
        return std::nullopt;
    }
    auto after = campaign::read_folder(folder);
    if (!after) {
        return std::nullopt;
    }
    Unfinished out{.after = std::move(*after), .mark = string_in(*what, "mark")};
    for (const JsonMember& m : before->members) {
        out.before[m.key] = m.value.string;
    }
    if (const JsonValue* files = what->find("after"); files != nullptr) {
        out.whole = files->members.size() == out.after.files.size() &&
                    std::ranges::all_of(files->members, [&](const JsonMember& m) {
                        const std::string* text = out.after.find(m.key);
                        return text != nullptr && sha256_hex(*text) == m.value.string;
                    });
    } else {  // of an older program, which did not say: a file less may be meant or missing
        out.whole =
            std::ranges::all_of(out.before, [&](const auto& file) { return out.after.find(file.first) != nullptr; });
    }
    return out;
}

// ---- small things ----

Difference difference(const PackageFiles& a, const PackageFiles& b) {
    Difference out;
    // The members or stations of two states that are not the same.
    using Parts = std::map<std::string, const JsonValue*, std::less<>>;
    const auto count = [](const Parts& x, const Parts& y) {
        std::size_t n = 0;
        for (const auto& [name, value] : x) {
            const auto other = y.find(name);
            n += other == y.end() || !same_json(*value, *other->second) ? std::size_t{1} : std::size_t{0};
        }
        return n + static_cast<std::size_t>(
                       std::ranges::count_if(y, [&](const auto& part) { return !x.contains(part.first); }));
    };
    std::set<std::string> names;
    for (const PackageFiles* files : {&a, &b}) {
        for (const auto& [name, text] : files->files) {
            names.insert(name);
        }
    }
    for (const std::string& name : names) {
        const std::string *in_a = a.find(name), *in_b = b.find(name);
        if (name == campaign::kScriptFile) {  // no JSON: every letter counts
            out.other = out.other || in_a == nullptr || in_b == nullptr || *in_a != *in_b;
            continue;
        }
        const JsonValue tree_a = parse_json(in_a != nullptr ? *in_a : "{}").value.value_or(JsonValue{});
        const JsonValue tree_b = parse_json(in_b != nullptr ? *in_b : "{}").value.value_or(JsonValue{});
        const auto parts = [&](const JsonValue& tree) {
            Parts found;
            for (const JsonMember& m : tree.members) {
                if (name != kMain) {
                    found[m.key] = &m.value;
                } else if (m.key == "nodes") {
                    for (const JsonValue& station : m.value.items) {
                        found[string_in(station, "id")] = &station;
                    }
                }
            }
            return found;
        };
        (name == kMain ? out.stations : out.texts) += count(parts(tree_a), parts(tree_b));
        if (name == kMain) {
            const auto rest = [](JsonValue tree) {
                std::erase_if(tree.members, [](const JsonMember& m) { return m.key == "nodes"; });
                return tree;
            };
            out.other = out.other || !same_json(rest(tree_a), rest(tree_b));
        }
    }
    return out;
}

bool is_inside(const fs::path& folder, const fs::path& of) {
    std::error_code ec;
    const fs::path inner = fs::weakly_canonical(fs::absolute(folder, ec), ec);
    const fs::path outer = ec ? fs::path{} : fs::weakly_canonical(fs::absolute(of, ec), ec);
    if (ec) {
        return false;
    }
    for (fs::path p = inner;; p = p.parent_path()) {
        if (p == outer) {
            return true;
        }
        if (p == p.parent_path()) {
            return false;
        }
    }
}

BeforeEachStep::BeforeEachStep(std::function<void()> step) : step_(std::move(step)) {
    watching = this;
}
BeforeEachStep::~BeforeEachStep() {
    watching = nullptr;
}
void BeforeEachStep::now() {
    if (watching != nullptr) {
        watching->step_();
    }
}

}  // namespace openmoo2::editor
