// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The kept versions of a campaign (copies.hpp).
#include "openmoo2/editor/copies.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <system_error>
#include <utility>

#include "file_words.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/core/local_time.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/core/version.hpp"

namespace openmoo2::editor {
namespace {

namespace fs = std::filesystem;
using campaign::PackageFiles;

constexpr std::string_view kMain = "campaign.json";

std::string string_in(const JsonValue& v, std::string_view key) {
    const JsonValue* m = v.find(key);
    return m != nullptr && m->is_string() ? m->string : std::string{};
}

Moment moment_of(std::time_t when) {
    std::tm local{};
    local.tm_year = 100;
    local.tm_mday = 1;
    local = local_time(when).value_or(local);
    return {.year = local.tm_year + 1900,
            .month = local.tm_mon + 1,
            .day = local.tm_mday,
            .hour = local.tm_hour,
            .minute = local.tm_min,
            .second = local.tm_sec};
}

}  // namespace

std::string Moment::date() const {
    return std::format("{:04}-{:02}-{:02}", year, month, day);
}
std::string Moment::text() const {
    return std::format("{} {:02}:{:02}:{:02}", date(), hour, minute, second);
}

Moment now() {
    return moment_of(std::time(nullptr));
}

std::string newest_time(const fs::path& folder, const PackageFiles& files) {
    std::optional<fs::file_time_type> newest;
    for (const auto& [name, text] : files.files) {
        std::error_code ec;
        const auto time = fs::last_write_time(folder / path_from_text(name), ec);
        if (!ec && (!newest || time > *newest)) {
            newest = time;
        }
    }
    if (!newest) {
        return {};
    }
    // Not every library can turn the clock of the files into that of the computer: so by how long ago it was.
    const auto ago = std::chrono::duration_cast<std::chrono::seconds>(fs::file_time_type::clock::now() - *newest);
    return moment_of(std::chrono::system_clock::to_time_t(std::chrono::system_clock::now() - ago)).text();
}

namespace {
// What a copy of that time is called: "2026-12-27-143005-day". A second one gets "-2" behind it.
std::string own_name(std::string_view time, VersionKind kind) {
    std::string out{time};
    std::erase(out, ':');
    std::ranges::replace(out, ' ', '-');
    return out + (kind == VersionKind::day ? "-day" : "-other");
}
}  // namespace

Expected<fs::path, Words> Copies::keep(const PackageFiles& files, VersionKind kind, const Moment& when) {
    const std::string program{version_string()};
    const Hashes sums = hashes_of(files);
    std::vector<fs::path> days;
    for (const fs::path& file : this->files()) {  // one after the other: there may be many, and each may be large
        const auto there = read_version(file);
        if (!there || there->kind != kind) {
            continue;
        }
        if (kind == VersionKind::day ? there->program == program && there->time.starts_with(when.date())
                                     : hashes_of(there->files) == sums) {
            return file;
        }
        // Only what has exactly a name of ours is ours to take away: that name, or with "-2" behind it.
        const std::string stem = path_to_text(file.stem()), ours = own_name(there->time, kind);
        const bool numbered = stem.size() > ours.size() + 1 && stem.starts_with(ours + "-") &&
                              stem.find_first_not_of("0123456789", ours.size() + 1) == std::string::npos;
        if (kind == VersionKind::day && (stem == ours || numbered)) {
            days.push_back(file);
        }
    }
    constexpr int kMostNames = 1000;
    const std::string name = own_name(when.text(), kind);
    fs::path file;
    std::optional<FileProblem> problem = FileProblem::held;
    for (int n = 1; problem == FileProblem::held && n < kMostNames; ++n) {
        file = folder_ / (n == 1 ? name + ".omcampaign" : std::format("{}-{}.omcampaign", name, n));
        problem = write_version(file, {.files = files, .kind = kind, .time = when.text(), .program = program});
    }
    const auto back = problem ? Expected<KeptVersion, Unread>{Unexpected{Unread::missing}} : read_version(file);
    if (!back || hashes_of(back->files) != sums) {
        std::size_t bytes = 0;
        for (const auto& [part, text] : files.files) {
            bytes += text.size();
        }
        Words fault = file_words(path_to_text(file.filename()), problem.value_or(FileProblem::write), bytes);
        OPENMOO2_LOG_WARN("editor", "no copy in '{}': {}", log::path_str(folder_), fault.en);
        return Unexpected{std::move(fault)};
    }
    OPENMOO2_LOG_INFO("editor", "copy kept: '{}'", log::path_str(file));
    for (std::size_t n = kMostCopies - 1; n < days.size(); ++n) {
        std::error_code ec;
        BeforeEachStep::now();
        fs::remove(days[n], ec);
    }
    return file;
}

std::vector<fs::path> Copies::files() const {
    std::vector<fs::path> out;
    std::error_code ec;
    for (auto it = fs::directory_iterator(folder_, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code one;
        if (it->path().extension() == ".omcampaign" && it->path() != state() && !campaign::is_link(it->path()) &&
            it->is_regular_file(one)) {
            out.push_back(it->path());
        }
    }
    std::ranges::sort(out, std::ranges::greater{});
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

}  // namespace openmoo2::editor
