// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sidecar text file: parser, writer, file helpers and the check that it belongs to a save.
#include "openmoo2/save/sidecar.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <string>
#include <system_error>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save.hpp"

namespace openmoo2::save {
namespace {

constexpr std::string_view kMagic = "openmoo2-sidecar";

// Every refusal of this file. The log stops before a quoted text: a line of the file can hold what the player typed.
SidecarError fail(SidecarErrorCode code, std::string_view file, std::uint32_t line, const std::string& text) {
    constexpr std::size_t kMostLetters = 500;  // a line of the file can have any length (#1115)
    const std::string detail = shortened(text, kMostLetters);
    OPENMOO2_LOG_DEBUG("save", "{} line {}: sidecar refused ({}): {}", log::untrusted(file), line, to_string(code),
                       log::untrusted(std::string_view{detail}.substr(0, detail.find(" \""))));
    return {.code = code,
            .file = std::string{file},
            .line = line,
            .message = line == 0 ? std::format("{}: {}", file, detail) : std::format("{}:{}: {}", file, line, detail)};
}

// The checks of keys' values: names, SHA-256 and "major.minor.patch"; lines are trimmed first.
std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
        s.remove_suffix(1);
    }
    return s;
}

bool is_name(std::string_view s, std::size_t longest = 64) {
    return !s.empty() && s.size() <= longest && std::ranges::all_of(s, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
    });
}

bool is_hash(std::string_view s) {
    return s.size() == 64 &&
           std::ranges::all_of(s, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

bool is_version(std::string_view s) {
    int parts = 0;
    std::size_t i = 0;
    while (i <= s.size()) {
        const std::size_t dot = std::min(s.find('.', i), s.size());
        unsigned value = 0;
        const auto part = s.substr(i, dot - i);
        const auto [end, ec] = std::from_chars(part.data(), part.data() + part.size(), value);
        if (part.empty() || ec != std::errc{} || end != part.data() + part.size()) {
            return false;
        }
        ++parts;
        i = dot + 1;
    }
    return parts == 3;
}

// Two names without regard to the case of the letters a to z, as the names of files are written on this system.
template <class Name>
bool same_but_case(const Name& a, const Name& b) {
    const auto small = [](auto c) { return c >= 'A' && c <= 'Z' ? static_cast<decltype(c)>(c - 'A' + 'a') : c; };
    return std::ranges::equal(a, b, {}, small, small);
}

// Whether the sidecar at `file` is of the save at `save_path` as it is now.
bool fits(const std::filesystem::path& file, const std::filesystem::path& save_path) {
    const auto save = read_file_text(save_path, kMaxOriginalFile);
    const auto sidecar = read_sidecar_file(file);
    return save && sidecar && match_sidecar(*sidecar, bytes_of(*save)) == SidecarMatch::ok;
}

// The companion of a save whose exact name `wanted` nothing has: the same name in other letters. One that is named
// exactly after another save belongs to that one. Of several the one that fits the save counts, else the first.
// `suffix_at` = where kSidecarSuffix begins in the file name.
std::filesystem::path in_other_case(const std::filesystem::path& save_path, const std::filesystem::path& wanted,
                                    std::size_t suffix_at) {
    namespace fs = std::filesystem;
    const auto name = wanted.filename().native();
    const auto save_name = save_path.filename().native();
    const fs::path dir = wanted.parent_path();
    std::vector<fs::path> found;
    std::error_code ec;
    for (fs::directory_iterator it(dir.empty() ? fs::path{"."} : dir, ec), end; !ec && it != end; it.increment(ec)) {
        auto own = it->path().filename().native();
        std::error_code one;
        if (!same_but_case(own, name) || !it->is_regular_file(one)) {
            continue;
        }
        const fs::path file = dir / own;
        own.erase(suffix_at, kSidecarSuffix.size());
        if (own == save_name || !fs::exists(dir / own, one)) {
            found.push_back(file);
        }
    }
    if (found.empty()) {
        return wanted;
    }
    std::ranges::sort(found);
    const auto right = found.size() > 1
                           ? std::ranges::find_if(found, [&](const fs::path& file) { return fits(file, save_path); })
                           : found.begin();
    return right != found.end() ? *right : found.front();
}

}  // namespace

bool is_backup(const std::filesystem::path& file) {
    const std::string end = path_to_text(file.extension());
    constexpr std::string_view kEnd = ".backup";
    return file.has_stem() && same_but_case(std::string_view{end}.substr(0, kEnd.size()), kEnd) &&
           (end.size() == kEnd.size() || end[kEnd.size()] == '-');
}

bool is_invader_prices(std::string_view value) noexcept {
    std::size_t count = 0;
    std::size_t i = 0;
    while (i <= value.size()) {
        const std::size_t sp = std::min(value.find(' ', i), value.size());
        const std::string_view part = value.substr(i, sp - i);
        std::int32_t n = 0;
        const auto [end, ec] = std::from_chars(part.data(), part.data() + part.size(), n);
        if (part.empty() || ec != std::errc{} || end != part.data() + part.size() || n < 0 ||
            (count == kInvaderPricesNumbers - 1 && n > 1)) {
            return false;
        }
        ++count;
        i = sp + 1;
    }
    return count == kInvaderPricesNumbers;
}

std::optional<RemakeMod> parse_mod_line(std::string_view value) {
    const std::size_t a = value.find(' ');
    const std::size_t b = a == std::string_view::npos ? a : value.find(' ', a + 1);
    if (b == std::string_view::npos) {
        return std::nullopt;
    }
    RemakeMod mod{.id = std::string{value.substr(0, a)},
                  .version = std::string{value.substr(a + 1, b - a - 1)},
                  .sha256 = std::string{value.substr(b + 1)}};
    constexpr std::size_t kLongestId = 80;  // as package::kLongestId
    return is_name(mod.id, kLongestId) && is_name(mod.version) && is_hash(mod.sha256) ? std::optional{std::move(mod)}
                                                                                      : std::nullopt;
}
std::string mod_line(const RemakeMod& mod) {
    return std::format("{} {} {}", mod.id, mod.version, mod.sha256);
}

std::string_view to_string(SidecarErrorCode code) noexcept {
    switch (code) {
        case SidecarErrorCode::io:
            return "io";
        case SidecarErrorCode::bad_header:
            return "bad-header";
        case SidecarErrorCode::bad_line:
            return "bad-line";
        case SidecarErrorCode::unknown_value:
            return "unknown-value";
        case SidecarErrorCode::duplicate_key:
            return "duplicate-key";
        case SidecarErrorCode::missing_key:
            return "missing-key";
        case SidecarErrorCode::inconsistent:
            return "inconsistent";
        case SidecarErrorCode::held:
            return "held";
    }
    return "?";
}

// See the header. A word without a blank in reach is cut where the line is full; no order has one.
std::vector<std::string> journal_lines(std::int64_t stardate, std::string_view text) {
    std::vector<std::string> out;
    std::string line = std::format("{} ", stardate);
    while (line.size() + text.size() > kSidecarCommandMax) {
        const std::size_t room = kSidecarCommandMax - line.size();
        const std::size_t blank = text.rfind(' ', room);
        const bool word = blank == std::string_view::npos || blank == 0;
        out.push_back(line + std::string{text.substr(0, word ? room : blank)});
        text.remove_prefix(word ? room : blank + 1);
        line = std::format("{} + ", stardate);
    }
    out.push_back(line + std::string{text});
    return out;
}

Expected<Sidecar, SidecarError> parse_sidecar(std::string_view text, std::string_view name) {
    Sidecar sc;
    bool have_header = false;
    bool have_remake = false;
    bool have_mode = false;
    bool have_ruleset = false;
    bool have_rules_hash = false;
    bool have_save_hash = false;
    bool have_invaders = false;
    bool have_moved = false;
    std::uint32_t line_no = 0;
    std::size_t pos = 0;
    std::vector<std::string> rules;
    // "key value" lines; the first must be the magic with the format version.
    while (pos <= text.size()) {
        const std::size_t eol = std::min(text.find('\n', pos), text.size());
        const std::string_view line = trim(text.substr(pos, eol - pos));
        pos = eol + 1;
        ++line_no;
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const std::size_t sp = line.find_first_of(" \t");
        const std::string_view key = line.substr(0, sp);
        const std::string_view value = sp == std::string_view::npos ? std::string_view{} : trim(line.substr(sp));
        if (!have_header) {
            unsigned version = 0;
            const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), version);
            if (key != kMagic || ec != std::errc{} || end != value.data() + value.size() || version == 0) {
                return Unexpected{fail(SidecarErrorCode::bad_header, name, line_no,
                                       std::format("expected \"{} <version>\", found \"{}\"", kMagic, line))};
            }
            sc.format_version = version;
            sc.from_newer = version > kSidecarRulesVersion;
            have_header = true;
            continue;
        }
        const auto bad = [&](std::string_view what) {
            return Unexpected{
                fail(SidecarErrorCode::bad_line, name, line_no, std::format("{} \"{}\" for key {}", what, value, key))};
        };
        const auto single = [&](bool& seen) -> std::optional<SidecarError> {
            if (seen) {
                return fail(SidecarErrorCode::duplicate_key, name, line_no, std::format("key {} appears twice", key));
            }
            seen = true;
            return std::nullopt;
        };
        if (key == "remake") {
            if (auto e = single(have_remake)) {
                return Unexpected{*e};
            }
            if (!is_version(value)) {
                return bad("invalid version");
            }
            sc.remake_version = std::string{value};
        } else if (key == "mode") {
            if (auto e = single(have_mode)) {
                return Unexpected{*e};
            }
            if (value == "classic") {
                sc.mode = SidecarMode::classic;
            } else if (value == "modern") {
                sc.mode = SidecarMode::modern;
            } else {
                return Unexpected{fail(SidecarErrorCode::unknown_value, name, line_no,
                                       std::format("mode \"{}\" is neither classic nor modern", value))};
            }
        } else if (key == "ruleset") {
            if (auto e = single(have_ruleset)) {
                return Unexpected{*e};
            }
            if (!is_name(value)) {
                return bad("invalid name");
            }
            sc.ruleset = std::string{value};
        } else if (key == "overlay" || key == "option") {
            if (!is_name(value)) {
                return bad("invalid name");
            }
            auto& names = key == "overlay" ? sc.overlays : sc.options;
            if (names.size() == kMostRuleNames) {
                return Unexpected{fail(SidecarErrorCode::bad_line, name, line_no,
                                       std::format("more than {} lines with the key {}", kMostRuleNames, key))};
            }
            names.emplace_back(value);
        } else if (key == "rules-hash" || key == "save-sha256") {
            bool& seen = key == "rules-hash" ? have_rules_hash : have_save_hash;
            if (auto e = single(seen)) {
                return Unexpected{*e};
            }
            if (!is_hash(value)) {
                return bad("invalid SHA-256 (need 64 lower-case hex digits)");
            }
            (key == "rules-hash" ? sc.rules_hash : sc.save_sha256) = std::string{value};
        } else if (key == "mod") {
            const auto mod = parse_mod_line(value);
            if (!mod || sc.mods.size() == kMostRuleNames) {
                return bad("not \"<id> <version> <sha256>\", or too many of them:");
            }
            sc.mods.push_back(*mod);
        } else if (key == "rule") {
            if (rules.size() == kMostRuleChanges) {
                return bad("too many changed numbers:");
            }
            rules.emplace_back(value);
        } else if (key == "invader-prices") {
            if (auto e = single(have_invaders)) {
                return Unexpected{*e};
            }
            if (!is_invader_prices(value)) {
                return bad("invalid table (19 numbers: 9 costs, 9 maxima, the cut flag 0 or 1)");
            }
            sc.invader_prices = std::string{value};
        } else if (key == "moved-settings") {
            if (auto e = single(have_moved)) {
                return Unexpected{*e};
            }
            const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), sc.moved_settings);
            if (ec != std::errc{} || end != value.data() + value.size() || sc.moved_settings <= 0) {
                return bad("no number of settings");
            }
        } else if (key == "command") {
            if (value.empty() || value.size() > kSidecarCommandMax ||
                !std::ranges::all_of(value, [](char ch) { return ch >= 0x20 && ch <= 0x7E; })) {
                return bad(std::format("invalid command line (printable ASCII, 1..{} characters)", kSidecarCommandMax));
            }
            sc.journal.emplace_back(value);
        } else if (sc.from_newer && is_name(key)) {
            sc.unknown.emplace_back(std::string{key}, std::string{value});
        } else {
            return Unexpected{fail(SidecarErrorCode::bad_line, name, line_no,
                                   std::format("unknown key \"{}\" in format version {}", key, sc.format_version))};
        }
    }
    // All required keys there, and a Classic sidecar holds nothing that changes rules.
    if (!have_header) {
        return Unexpected{
            fail(SidecarErrorCode::bad_header, name, 0, "the file is empty (no \"openmoo2-sidecar\" line)")};
    }
    const std::pair<bool, std::string_view> required[] = {{have_remake, "remake"},
                                                          {have_mode, "mode"},
                                                          {have_ruleset, "ruleset"},
                                                          {have_rules_hash, "rules-hash"},
                                                          {have_save_hash, "save-sha256"}};
    for (const auto& [present, key] : required) {
        if (!present) {
            return Unexpected{
                fail(SidecarErrorCode::missing_key, name, 0, std::format("required key {} is missing", key))};
        }
    }
    if (const std::string fault = rule_changes_fault(rules);
        !fault.empty() || (!rules.empty() && sc.mode == SidecarMode::classic) || (rules.empty() && !sc.mods.empty())) {
        return Unexpected{fail(SidecarErrorCode::inconsistent, name, 0,
                               !fault.empty()  ? fault
                               : rules.empty() ? "mods are named, but none of their numbers"
                                               : "a classic save has no changed numbers of the rules")};
    }
    sc.rule_changes = RuleChangeLines{std::move(rules)};
    // Classic: the base rule set, no overlays, and only bug-fix options (ADR 0006: Classic has the bug-fix menu).
    const bool only_fixes = std::ranges::all_of(sc.options, [](const std::string& o) { return o.starts_with("fix."); });
    if (sc.mode == SidecarMode::classic && (!sc.overlays.empty() || !only_fixes || sc.ruleset != kClassicRulesetId)) {
        return Unexpected{fail(SidecarErrorCode::inconsistent, name, 0,
                               std::format("a classic save has the rule set {}, no overlays and only fix.* options, "
                                           "found rule set {}, {} overlays, {} options (not all fix.*)",
                                           kClassicRulesetId, sc.ruleset, sc.overlays.size(), sc.options.size()))};
    }
    OPENMOO2_LOG_TRACE("save", "{}: sidecar version {}, mode {}, rule set {}, {} options, {} commands, {} unknown keys",
                       log::untrusted(name), sc.format_version, sc.mode == SidecarMode::classic ? "classic" : "modern",
                       log::untrusted(sc.ruleset), sc.options.size(), sc.journal.size(), sc.unknown.size());
    return sc;
}

Expected<std::string, SidecarError> serialize_sidecar(const Sidecar& sidecar, std::string_view name) {
    std::string out = std::format(
        "{} {}\n", kMagic,
        sidecar.rule_changes.empty() ? sidecar.format_version : std::max(sidecar.format_version, kSidecarRulesVersion));
    const auto line = [&](std::string_view key, std::string_view value) { out += std::format("{} {}\n", key, value); };
    line("remake", sidecar.remake_version);
    line("mode", sidecar.mode == SidecarMode::classic ? "classic" : "modern");
    line("ruleset", sidecar.ruleset);
    for (const auto& o : sidecar.overlays) {
        line("overlay", o);
    }
    for (const auto& o : sidecar.options) {
        line("option", o);
    }
    if (sidecar.moved_settings != 0) {
        line("moved-settings", std::to_string(sidecar.moved_settings));
    }
    for (const RemakeMod& mod : sidecar.mods) {
        line("mod", mod_line(mod));
    }
    for (const std::string& r : sidecar.rule_changes.lines()) {
        line("rule", r);
    }
    line("rules-hash", sidecar.rules_hash);
    line("save-sha256", sidecar.save_sha256);
    if (!sidecar.invader_prices.empty()) {
        line("invader-prices", sidecar.invader_prices);
    }
    for (const auto& entry : sidecar.journal) {
        line("command", entry);
    }
    for (const auto& [k, v] : sidecar.unknown) {
        // A '\r' inside a line is a letter like any other for the reader, so it may stay (#1335).
        if (v.find('\n') != std::string::npos) {
            return Unexpected{
                fail(SidecarErrorCode::bad_line, name, 0, std::format("value of key {} contains a line break", k))};
        }
        line(k, v);
    }
    // Whatever would not parse back is an error here, not in the player's next session.
    if (auto back = parse_sidecar(out, name); !back) {
        return Unexpected{back.error()};
    }
    return out;
}

std::filesystem::path own_sidecar_path(const std::filesystem::path& save_path) {
    // A backup has the end of its name behind both: SAVE3.GAM.openmoo2.backup, SAVE3.GAM.openmoo2.backup-2.
    const bool backup = is_backup(save_path);
    const std::filesystem::path save = backup ? save_path.parent_path() / save_path.stem() : save_path;
    std::filesystem::path p = save;
    p += kSidecarSuffix;
    if (backup) {
        p += save_path.extension();
    }
    return p;
}

std::filesystem::path sidecar_path(const std::filesystem::path& save_path) {
    const std::filesystem::path p = own_sidecar_path(save_path);
    const std::filesystem::path save = is_backup(save_path) ? save_path.parent_path() / save_path.stem() : save_path;
    // Windows finds a file in any letter case by itself, and a Remake save needs no companion.
    std::error_code ec;
    const bool look = !kNamesAreText && save_path.has_filename() && !std::filesystem::exists(p, ec) &&
                      !same_but_case(std::string_view{path_to_text(save.extension())}, std::string_view{kRemakeSuffix});
    return look ? in_other_case(save_path, p, save.filename().native().size()) : p;
}

std::filesystem::path twin_with_sidecar(const std::filesystem::path& path) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path companion = sidecar_path(path);
    if (fs::exists(path, ec) || !fs::exists(companion, ec)) {
        return {};
    }
    const auto name = path.filename().native();
    const fs::path dir = path.parent_path();
    std::vector<fs::path> found;
    for (fs::directory_iterator it(dir.empty() ? fs::path{"."} : dir, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path file = dir / it->path().filename();
        std::error_code one;
        if (same_but_case(file.filename().native(), name) && it->is_regular_file(one) &&
            sidecar_path(file) == companion) {
            found.push_back(file);
        }
    }
    std::ranges::sort(found);
    const auto right = std::ranges::find_if(found, [&](const fs::path& file) { return fits(companion, file); });
    return right != found.end() ? *right : found.empty() ? fs::path{} : found.front();
}

Expected<std::optional<std::string>, SidecarError> read_sidecar_text(const std::filesystem::path& path) {
    auto text = read_file_text(path, kMaxSidecarFile);
    if (!text) {
        if (text.error().why == ReadError::Why::missing) {
            OPENMOO2_LOG_TRACE("save", "no sidecar '{}'", log::path_str(path));
            return std::optional<std::string>{};
        }
        const bool held = text.error().why == ReadError::Why::unreadable;
        return Unexpected{
            fail(held ? SidecarErrorCode::held : SidecarErrorCode::io, path_to_text(path), 0, text.error().text())};
    }
    OPENMOO2_LOG_DEBUG("save", "sidecar '{}': {} bytes read", log::path_str(path), text->size());
    return std::optional<std::string>{std::move(*text)};
}

Expected<std::optional<Sidecar>, SidecarError> parse_sidecar_text(
    const Expected<std::optional<std::string>, SidecarError>& text, const std::filesystem::path& path) {
    if (!text) {
        return Unexpected{text.error()};
    }
    if (!*text) {
        return std::optional<Sidecar>{};
    }
    auto sc = parse_sidecar(**text, path_to_text(path));
    if (!sc) {
        return Unexpected{sc.error()};
    }
    return std::optional<Sidecar>{std::move(*sc)};
}

Expected<std::optional<Sidecar>, SidecarError> read_sidecar_file(const std::filesystem::path& path) {
    return parse_sidecar_text(read_sidecar_text(path), path);
}

std::optional<SidecarError> write_sidecar_file(const std::filesystem::path& path, const Sidecar& sidecar,
                                               std::string* written) {
    const std::string name = path_to_text(path);
    const auto text = serialize_sidecar(sidecar, name);
    if (!text) {
        return text.error();
    }
    if (const auto problem = replace_file(path, bytes_of(*text))) {
        return fail(SidecarErrorCode::io, name, 0, file_problem_text(*problem, text->size()));
    }
    OPENMOO2_LOG_DEBUG("save", "sidecar '{}' written: {} bytes, {} commands", log::path_str(path), text->size(),
                       sidecar.journal.size());
    if (written != nullptr) {
        *written = *text;
    }
    return std::nullopt;
}

std::string save_digest(std::span<const std::uint8_t> save_bytes) {
    return sha256_hex(save_bytes);
}

SidecarMatch match_sidecar(const std::optional<Sidecar>& sidecar, std::span<const std::uint8_t> save_bytes) {
    if (!sidecar) {
        return SidecarMatch::none;
    }
    return sidecar->save_sha256 == save_digest(save_bytes) ? SidecarMatch::ok : SidecarMatch::stale;
}

}  // namespace openmoo2::save
