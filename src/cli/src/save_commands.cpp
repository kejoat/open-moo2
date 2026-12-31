// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/cli/save_commands.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"  // raw rules: the original has no mods, and its file is what is written
#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/fields.hpp"
#include "openmoo2/save/names.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/colony_orders.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn_calculation.hpp"

namespace openmoo2::cli {
namespace {

namespace fs = std::filesystem;
using save::FieldValue;
using save::SaveFile;

// The two error results.
CommandResult usage_error(std::string message) {
    return {.code = ExitCode::usage, .error_code = "usage", .message = std::move(message)};
}

CommandResult failure(std::string code, std::string message) {
    return {.code = ExitCode::failure, .error_code = std::move(code), .message = std::move(message)};
}

// Positional arguments and options of a save command.
struct Args {
    std::string_view file;
    std::string_view region;  // empty = all
    bool all = false;
};

// Returns an error text or an empty string.
std::string parse_args(std::span<const std::string_view> in, bool dump, Args& out) {
    std::size_t files = 0;
    for (std::size_t i = 0; i < in.size(); ++i) {
        const std::string_view a = in[i];
        if (dump && (a == "--region" || a.starts_with("--region="))) {
            if (a == "--region") {
                if (i + 1 >= in.size()) {
                    return "--region needs a name";
                }
                out.region = in[++i];
            } else {
                out.region = a.substr(9);
            }
            if (out.region.empty()) {
                return "--region needs a non-empty name";
            }
        } else if (dump && a == "--all") {
            out.all = true;
        } else if (a.starts_with("--")) {
            return std::format("unknown option '{}'", a);
        } else {
            out.file = a;
            ++files;
        }
    }
    if (files != 1) {
        return std::format("expected exactly one FILE, got {}", files);
    }
    return {};
}

// A save of either format (by content): the original's file, or a Remake save (#157) with its state in the original's
// layout when it fits (`fit_error` otherwise).
struct AnySave {
    std::optional<SaveFile> save{};
    std::optional<save::RemakeSave> remake{};
    std::string fit_error{};
};

// The bytes of a file.
Expected<save::Bytes, CommandResult> read_bytes(std::string_view path) {
    auto bytes = save::read_save_bytes(fs::path(std::string{path}));
    if (!bytes) {
        std::error_code ec;
        const bool there = fs::is_regular_file(fs::path(std::string{path}), ec);
        return Unexpected{there ? failure("io", bytes.error().message)
                                : failure("file-not-found", std::format("{}: no such file", path))};
    }
    return std::move(*bytes);
}

// An original or Remake save.
Expected<AnySave, CommandResult> load_any(std::string_view path) {
    auto bytes = read_bytes(path);
    if (!bytes) {
        return Unexpected{bytes.error()};
    }
    AnySave out;
    if (save::is_remake_save(*bytes)) {
        auto remake = save::parse_remake_save(*bytes, path);
        if (!remake) {
            return Unexpected{
                failure("remake-" + std::string{save::to_string(remake.error().code)}, remake.error().message)};
        }
        auto state = save::to_original_save(*remake, path);
        if (state) {
            out.save = std::move(*state);
        } else {
            out.fit_error = state.error().message;
        }
        out.remake = std::move(*remake);
        return out;
    }
    auto s = save::parse_save(*bytes, path);
    if (!s) {
        const std::string code{save::to_string(s.error().code)};
        const bool not_a_save = code == "too-short" || code == "count-out-of-range";
        return Unexpected{failure(code, not_a_save
                                            ? s.error().message + " (not a 1.31 save game SAVEn.GAM, or a damaged one)"
                                            : s.error().message)};
    }
    out.save = std::move(*s);
    return out;
}

// An original save.
Expected<SaveFile, CommandResult> load(std::string_view path) {
    auto any = load_any(path);
    if (!any) {
        return Unexpected{any.error()};
    }
    if (!any->save) {
        return Unexpected{failure("remake-does-not-fit", any->fit_error)};
    }
    return std::move(*any->save);
}

// The file's name without its folder.
std::string file_name(std::string_view path) {
    return fs::path(std::string{path}).filename().generic_string();
}

// The save's text fields are Latin-1; the output is UTF-8.
std::string utf8(std::string_view latin1) {
    std::string out;
    for (const char ch : latin1) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x80) {
            out += ch;
        } else {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

// The stardate as printed.
std::string stardate(std::uint32_t x10) {
    return std::format("{}.{}", x10 / 10, x10 % 10);
}

std::string json_list(const std::vector<std::string>& items);
std::string join(const std::vector<std::string>& items);

// The Remake save's own fields (format, program, rules, origin, tables, journal) for `save info`.
void remake_info(const save::RemakeSave& rs, const std::string& fit_error, CommandResult& r, std::string& json) {
    const save::RemakeMeta& m = rs.meta;
    std::vector<std::string> mods;
    for (const save::RemakeMod& mod : m.mods) {
        mods.push_back(std::format("{} {}", mod.id, mod.version));
    }
    const std::string format = std::format("{}.{}", rs.format_major, rs.format_minor);
    r.data.emplace_back("format_version", format);
    r.data.emplace_back("remake_version", m.remake_version);
    r.data.emplace_back("ruleset", m.ruleset);
    r.data.emplace_back("overlays", join(m.overlays));
    r.data.emplace_back("options", join(m.options));
    r.data.emplace_back("mods", join(mods));
    r.data.emplace_back("changed_numbers", std::to_string(rs.rule_changes.lines().size()));
    r.data.emplace_back("rules_hash", m.rules_hash.empty() ? "-" : m.rules_hash);
    r.data.emplace_back("origin", m.origin);
    if (!m.origin_sha256.empty()) {
        r.data.emplace_back("origin_sha256", m.origin_sha256);
    }
    r.data.emplace_back("journal_entries", std::to_string(rs.journal.size()));
    r.data.emplace_back("fits_original", fit_error.empty() ? "true" : "false");
    std::string tables_json;
    for (const save::RemakeTable& t : rs.tables) {
        r.text += std::format("  table {}: {} slots of {} bytes, count {}, layout {}\n", t.name, t.slots(),
                              t.record_size, t.count, t.layout);
        tables_json += std::format(
            "{}{{\"name\": {}, \"layout\": {}, \"record_size\": {}, \"slots\": {}, \"count\": {}}}",
            tables_json.empty() ? "" : ", ", json_quote(t.name), t.layout, t.record_size, t.slots(), t.count);
    }
    if (!fit_error.empty()) {
        // a larger galaxy (#163) or more empires (#434) load in the program; anything else that does not fit cannot be
        // played yet
        const bool playable = save::to_game_save(rs).has_value();
        r.text += std::format("Does not fit the original's save (no export{}): {}\n",
                              !playable         ? ", the program cannot load it"
                              : rs.turn.empty() ? "; a larger game of the Remake, the program plays it"
                                                : "; the program plays it",
                              fit_error);
    }
    if (rs.from_newer) {
        r.text += "Written by a newer program (newer minor format version): unknown parts are kept.\n";
    }
    std::vector<std::string> mod_json;
    for (const save::RemakeMod& mod : m.mods) {
        mod_json.push_back(std::format("{} {} {}", mod.id, mod.version, mod.sha256));
    }
    json += std::format(
        ", \"format_version\": {}, \"from_newer\": {}, \"remake_version\": {}, \"ruleset\": {}, \"overlays\": {}, "
        "\"options\": {}, \"mods\": {}, \"changed_numbers\": {}, \"rules_hash\": {}, \"origin\": {}, "
        "\"origin_sha256\": {}, "
        "\"journal_entries\": {}, \"tables\": [{}], \"fits_original\": {}, \"fit_error\": {}",
        json_quote(format), rs.from_newer ? "true" : "false", json_quote(m.remake_version), json_quote(m.ruleset),
        json_list(m.overlays), json_list(m.options), json_list(mod_json),
        json_list({rs.rule_changes.lines().begin(), rs.rule_changes.lines().end()}), json_quote(m.rules_hash),
        json_quote(m.origin), json_quote(m.origin_sha256), rs.journal.size(), tables_json,
        fit_error.empty() ? "true" : "false", json_quote(fit_error));
}

// The `save info` command.
CommandResult run_info(const CommandContext& ctx) {
    Args args;
    if (const std::string err = parse_args(ctx.args, false, args); !err.empty()) {
        return usage_error(err + " (usage: openmoo2-tool save info FILE)");
    }
    const auto loaded = load_any(args.file);
    if (!loaded.has_value()) {
        return loaded.error();
    }
    const AnySave& any = loaded.value();
    const char* format = any.remake ? "remake" : "original";
    CommandResult r;
    std::string json;
    if (!any.save) {
        // A Remake game larger than the original's tables: its own named values only.
        const save::RemakeSave& rs = *any.remake;
        const std::string rng = std::format("0x{:08x}", rs.rng_state);
        const std::string date = std::format("{}.{}", rs.stardate_x10 / 10, rs.stardate_x10 % 10);
        r.data = {{"file", file_name(args.file)},
                  {"format", format},
                  {"description", rs.description},
                  {"stardate", date},
                  {"save_slot", std::to_string(rs.save_slot)},
                  {"rng_seed", rng}};
        json = std::format(
            "{{\"file\": {}, \"format\": \"{}\", \"description\": {}, \"stardate\": {}, \"stardate_x10\": {}, "
            "\"save_slot\": {}, \"rng_seed\": {}",
            json_quote(file_name(args.file)), format, json_quote(rs.description), json_quote(date), rs.stardate_x10,
            rs.save_slot, rs.rng_state);
        remake_info(rs, any.fit_error, r, json);
        r.json_data = json + "}";
        return r;
    }
    const SaveFile& s = *any.save;
    const auto used_colonies = std::ranges::count_if(s.colonies, [](const save::Colony& c) { return c.used(); });
    const auto used_ships = std::ranges::count_if(s.ships, [](const save::Ship& c) { return c.used(); });
    const std::string rng = std::format("0x{:08x}", s.header.rng_seed);
    r.data = {{"file", file_name(args.file)},
              {"format", format},
              {"size_bytes", std::to_string(s.file_size())},
              {"standard_size", s.file_size() == save::kStandardSize ? "true" : "false"},
              {"description", utf8(s.header.description)},
              {"stardate", stardate(save::full_stardate(s))},
              {"save_slot", std::to_string(s.header.save_counter)},
              {"rng_seed", rng},
              {"stars", std::to_string(s.star_count)},
              {"planets", std::to_string(s.planet_count)},
              {"colonies", std::to_string(used_colonies)},
              {"players", std::to_string(s.player_count)},
              {"ships", std::to_string(used_ships)},
              {"tail_bytes", std::to_string(s.tail.size())}};
    std::string players_json;
    for (std::size_t i = 0; i < s.player_count; ++i) {
        const save::Player& p = s.players[i];
        r.text += std::format("  player {}: {} ({}), treasury {} BC\n", i, utf8(p.leader), utf8(p.race), p.treasury_bc);
        players_json +=
            std::format("{}{{\"index\": {}, \"leader\": {}, \"race\": {}, \"treasury_bc\": {}}}", i == 0 ? "" : ", ", i,
                        json_quote(utf8(p.leader)), json_quote(utf8(p.race)), p.treasury_bc);
    }
    json = std::format(
        "{{\"file\": {}, \"format\": \"{}\", \"size_bytes\": {}, \"standard_size\": {}, \"description\": {}, "
        "\"stardate\": {}, \"stardate_x10\": {}, \"save_slot\": {}, \"rng_seed\": {}, \"stars\": {}, \"planets\": {}, "
        "\"colonies\": {}, \"players\": [{}], \"ships\": {}, \"tail_bytes\": {}",
        json_quote(file_name(args.file)), format, s.file_size(),
        s.file_size() == save::kStandardSize ? "true" : "false", json_quote(utf8(s.header.description)),
        json_quote(stardate(save::full_stardate(s))), save::full_stardate(s), s.header.save_counter, s.header.rng_seed,
        s.star_count, s.planet_count, used_colonies, players_json, used_ships, s.tail.size());
    if (any.remake) {
        remake_info(*any.remake, any.fit_error, r, json);
    }
    r.json_data = json + "}";
    return r;
}

// JSON object members of one record: {"index": i, "offset": o, <fields>}.
std::string element_json(std::size_t index, std::size_t offset, const std::vector<FieldValue>& fields) {
    std::string out = std::format("{{\"index\": {}, \"offset\": {}", index, offset);
    for (const FieldValue& f : fields) {
        out += std::format(", {}: {}", json_quote(f.name),
                           f.is_text ? json_quote(utf8(f.text)) : std::to_string(f.number));
    }
    return out + "}";
}

// "name=value" for the non-zero fields (text mode keeps the output readable).
std::string element_text(std::string_view region, std::size_t index, std::size_t offset,
                         const std::vector<FieldValue>& fields) {
    std::string out = std::format("{}[{}] @0x{:X}:", region, index, offset);
    for (const FieldValue& f : fields) {
        if (f.is_text) {
            if (f.is_hex ? f.text.find_first_not_of('0') != std::string::npos : !f.text.empty()) {
                out += std::format(" {}=\"{}\"", f.name, utf8(f.text));
            }
        } else if (f.number != 0) {
            out += std::format(" {}={}", f.name, f.number);
        }
    }
    return out + "\n";
}

// Regions with their own tables in the output (the count words come first as plain numbers).
bool is_count_region(std::string_view name) {
    return name.ends_with("_count");
}

// Region names for the help and the error message: every table of the layout except the count words.
std::string region_names() {
    std::string out;
    for (const save::RegionDef& r : save::regions()) {
        if (!is_count_region(r.name)) {
            out += (out.empty() ? "" : ", ") + std::string{r.name};
        }
    }
    return out;
}

// The `save dump` command.
CommandResult run_dump(const CommandContext& ctx) {
    Args args;
    if (const std::string err = parse_args(ctx.args, true, args); !err.empty()) {
        return usage_error(err + " (usage: openmoo2-tool save dump FILE [--region NAME] [--all])");
    }
    if (!args.region.empty()) {
        const save::RegionDef* known = save::find_region(args.region);
        if (known == nullptr || is_count_region(args.region)) {
            return usage_error(std::format("unknown region '{}' ({})", args.region, region_names()));
        }
    }
    const auto loaded = load(args.file);
    if (!loaded.has_value()) {
        return loaded.error();
    }
    const SaveFile& s = loaded.value();
    const auto wanted = [&](std::string_view name) { return args.region.empty() || args.region == name; };
    CommandResult r;
    std::string json = std::format(
        "{{\"file\": {}, \"size_bytes\": {}, \"planet_count\": {}, \"star_count\": {}, "
        "\"player_count\": {}, \"ship_count\": {}",
        json_quote(file_name(args.file)), s.file_size(), s.planet_count, s.star_count, s.player_count, s.ship_count);
    if (const auto reports = save::get_field(s, "report_count", 0, "report_count")) {
        json += std::format(", \"report_count\": {}", reports->number);
    }
    // Which slots of a table are "in use" (shown without --all).
    const auto used = [&](std::string_view region, std::size_t i, const std::vector<FieldValue>& fields) {
        const auto field = [&](std::string_view name) {
            const auto it = std::ranges::find(fields, name, &FieldValue::name);
            return it == fields.end() ? std::int64_t{0} : it->number;
        };
        if (region == "colony") {
            return s.colonies[i].used();
        }
        if (region == "planet") {
            return i < s.planet_count;
        }
        if (region == "star") {
            return i < s.star_count;
        }
        if (region == "player") {
            return i < s.player_count;
        }
        if (region == "ship") {
            return s.ships[i].used();
        }
        if (region == "leader") {
            return field("status") != 0xFF;
        }
        if (region == "event") {
            return field("state") != 0;
        }
        // The message queue is listed with --all only; the other blocks have one record.
        return region != "msg";
    };
    for (const save::RegionDef& def : save::regions()) {
        const std::string_view name = def.name;
        if (is_count_region(name) || !wanted(name)) {
            continue;
        }
        std::string items;
        bool any_record = false;
        for (std::size_t i = 0; i < def.count; ++i) {
            const auto fields = save::describe_region(s, name, i, file_name(args.file));
            if (!fields) {
                break;  // a file that ends inside the region (the tail tables of a short file)
            }
            any_record = true;
            if (!args.all && !used(name, i, *fields)) {
                continue;
            }
            const std::size_t offset = def.start + i * def.element_size;
            if (name == "header") {
                json += ", \"header\": " + element_json(0, 0, *fields);
            } else {
                items += (items.empty() ? "" : ", ") + element_json(i, offset, *fields);
            }
            r.text += element_text(name, i, offset, *fields);
        }
        if (name != "header" && (any_record || wanted(name))) {
            json += std::format(", {}: [{}]", json_quote(name), items);
        }
    }
    r.json_data = json + "}";
    return r;
}

// The mode's name in a sidecar.
std::string_view mode_name(save::SidecarMode mode) {
    return mode == save::SidecarMode::modern ? "modern" : "classic";
}

// Lists as JSON and as text.
std::string json_list(const std::vector<std::string>& items) {
    std::string out = "[";
    for (std::size_t i = 0; i < items.size(); ++i) {
        out += (i == 0 ? "" : ", ") + json_quote(items[i]);
    }
    return out + "]";
}

std::string join(const std::vector<std::string>& items) {
    std::string out;
    for (const std::string& item : items) {
        out += (out.empty() ? "" : ", ") + item;
    }
    return out.empty() ? "-" : out;
}

// The `save sidecar` command.
CommandResult run_sidecar(const CommandContext& ctx) {
    Args args;
    if (const std::string err = parse_args(ctx.args, false, args); !err.empty()) {
        return usage_error(err + " (usage: openmoo2-tool save sidecar FILE)");
    }
    const fs::path save_path{std::string{args.file}};
    const auto content = read_bytes(args.file);
    if (!content) {
        return content.error();
    }
    const save::Bytes& bytes = *content;
    const fs::path sc_path = save::sidecar_path(save_path);
    const auto sidecar = save::read_sidecar_file(sc_path);
    if (!sidecar) {
        return failure("sidecar-" + std::string{save::to_string(sidecar.error().code)}, sidecar.error().message);
    }
    const save::SidecarMatch match = save::match_sidecar(*sidecar, bytes);
    const char* status =
        match == save::SidecarMatch::ok ? "ok" : (match == save::SidecarMatch::stale ? "stale" : "none");
    const std::string actual = save::save_digest(bytes);
    const std::string sc_name = sc_path.filename().generic_string();
    CommandResult r;
    r.data = {{"file", file_name(args.file)}, {"sidecar_file", sc_name}, {"status", status}};
    if (!*sidecar) {
        r.data.emplace_back("mode", "classic");
        r.json_data = std::format(
            "{{\"file\": {}, \"sidecar_file\": {}, \"present\": false, \"status\": \"none\", \"mode\": \"classic\", "
            "\"actual_save_sha256\": {}}}",
            json_quote(file_name(args.file)), json_quote(sc_name), json_quote(actual));
        return r;
    }
    const save::Sidecar& sc = **sidecar;
    r.data.emplace_back("mode", std::string{mode_name(sc.mode)});
    r.data.emplace_back("format_version", std::to_string(sc.format_version));
    r.data.emplace_back("remake_version", sc.remake_version);
    r.data.emplace_back("ruleset", sc.ruleset);
    r.data.emplace_back("overlays", join(sc.overlays));
    r.data.emplace_back("options", join(sc.options));
    r.data.emplace_back("rules_hash", sc.rules_hash);
    r.data.emplace_back("save_sha256", sc.save_sha256);
    if (match == save::SidecarMatch::stale) {
        r.data.emplace_back("actual_save_sha256", actual);
        r.text +=
            "The save changed after the sidecar was written: the program ignores the sidecar and loads it as "
            "Classic.\n";
    }
    if (sc.from_newer) {
        r.text +=
            "The sidecar is from a newer program version: unknown keys are kept, newer settings may be ignored.\n";
    }
    r.json_data = std::format(
        "{{\"file\": {}, \"sidecar_file\": {}, \"present\": true, \"status\": \"{}\", \"mode\": \"{}\", "
        "\"format_version\": {}, \"from_newer\": {}, \"remake_version\": {}, \"ruleset\": {}, \"overlays\": {}, "
        "\"options\": {}, \"rules_hash\": {}, \"save_sha256\": {}, \"actual_save_sha256\": {}}}",
        json_quote(file_name(args.file)), json_quote(sc_name), status, mode_name(sc.mode), sc.format_version,
        sc.from_newer ? "true" : "false", json_quote(sc.remake_version), json_quote(sc.ruleset), json_list(sc.overlays),
        json_list(sc.options), json_quote(sc.rules_hash), json_quote(sc.save_sha256), json_quote(actual));
    return r;
}

// What a Remake save holds and the original's file and its sidecar have no place for, as one sentence; empty = nothing.
std::string left_behind(const save::RemakeSave& s) {
    std::string what;
    const auto name = [&what](bool there, std::string_view part) {
        if (there) {
            what += (what.empty() ? "" : ", ") + std::string{part};
        }
    };
    name(!s.message_log.empty(), "the message log");
    name(!s.map_notes.empty(), "the notes on the map");
    name(!s.build_waits.empty(), "the build items that wait for a place");
    name(!s.scouts.empty(), "the orders to explore");
    name(!s.statistics.empty(), "the curves and counters of the information screen");
    name(!s.windows.empty(), "the news nobody has read yet");
    name(!s.before_orders.empty(), "what the other people at this computer shall not see yet of this turn's orders");
    name(!s.replay.empty(), "the recording");
    name(!s.unknown_sections.empty() || !s.meta.unknown.empty() || !s.game_unknown.empty() || !s.rand_unknown.empty(),
         "the parts of a newer OpenMOO2");
    return what.empty() ? what : std::format("Not in OUT, because the original's save has no place for it: {}.", what);
}

// A game of several people saved between their seats holds a sale back until the turn (#2099). The original knows
// nothing of that, so the exported game gets it now. Returns what went wrong, or "".
std::string release_held_sales(save::SaveFile& game, const save::RemakeSave& s) {
    save::read_before_orders(game, s.before_orders);
    // Only a held sale of the building that slows ships (45) needs the rule tables.
    constexpr unsigned kZoneBuilding = 45;
    const bool any = std::ranges::any_of(game.before_orders.colonies, [&game](const save::ColonyBefore& c) {
        return ((c.buildings >> kZoneBuilding) & 1U) != 0 && c.slot < game.colonies.size() &&
               game.colonies[c.slot].raw[save::kColonyBuildingFlagsOffset + kZoneBuilding] == 0;
    });
    if (!any) {
        return {};
    }
    const auto root = content::find_rule_root(content::executable_dir(), {});
    if (!root) {
        return root.error();
    }
    const auto rules = content::load_game_rules(*root);  // raw rules: for a file of the original
    if (!rules) {
        return rules.error();
    }
    auto state = save::to_turn_state(game, "export");
    if (!state) {
        return state.error().message;
    }
    sim::TurnRules turn{};  // the count takes these two tables
    turn.movement = rules->movement;
    turn.leaders = rules->leaders;
    // Without the nebulae of the player's data: a trip through one is counted as if it were not there.
    state->movement_shell.nebulae_asked = true;
    for (const save::ColonyBefore& c : game.before_orders.colonies) {
        sim::release_held_interdiction(*state, turn, c.slot);
    }
    const auto failed = save::apply_turn_state(game, *state, "export");
    return failed ? failed->message : std::string{};
}

// `save convert IN OUT`: an original save (and its trusted sidecar) into a Remake save, or a Remake save back into the
// original's file plus a sidecar with its settings (docs/design/remake-save.md "Import" and "Export").
CommandResult run_convert(const CommandContext& ctx) {
    std::vector<std::string_view> files;
    bool overwrite = false;
    for (const std::string_view a : ctx.args) {
        if (a == "--overwrite") {
            overwrite = true;
        } else if (a.starts_with("--")) {
            return usage_error(
                std::format("unknown option '{}' (usage: openmoo2-tool save convert IN OUT "
                            "[--overwrite])",
                            a));
        } else {
            files.push_back(a);
        }
    }
    if (files.size() != 2) {
        return usage_error(
            std::format("expected IN and OUT, got {} file name(s) (usage: openmoo2-tool save convert IN "
                        "OUT [--overwrite])",
                        files.size()));
    }
    const fs::path in_path{std::string{files[0]}};
    const fs::path out_path{std::string{files[1]}};
    std::error_code ec;
    if (fs::exists(out_path, ec) && !overwrite) {
        return failure("exists", std::format("{}: the file exists (give --overwrite to replace it)", files[1]));
    }
    if (fs::exists(out_path, ec) && fs::equivalent(in_path, out_path, ec)) {
        return failure("same-file", std::format("{}: IN and OUT are the same file", files[1]));
    }
    auto bytes = read_bytes(files[0]);
    if (!bytes) {
        return bytes.error();
    }
    CommandResult r;
    if (!save::is_remake_save(*bytes)) {
        // Import: the original's file and its sidecar, read as the program does.
        auto loaded = save::load_save_with_sidecar(in_path);
        if (!loaded) {
            return failure(std::string{save::to_string(loaded.error().code)}, loaded.error().message);
        }
        // Another size means another layout: the program refuses such a save as well (#993).
        if (const std::uint64_t size = loaded->save.file_size(); !save::give_standard_size(loaded->save)) {
            return failure(std::string{save::to_string(save::SaveErrorCode::not_original_layout)},
                           std::format("{}: the file has {} bytes, every save of the original 1.31 and 1.40 has {}; "
                                       "perhaps it comes from the community 1.50 patch, whose newer saves OpenMOO2 "
                                       "cannot read yet",
                                       files[0], size, save::kStandardSize));
        }
        save::drop_false_wide_marks(loaded->save);
        // A Classic game or a bare save is taken over as the program does it (#1819): what the Remake always did is
        // on, which the tool can only say, and the game goes on the original's way (#1818, #1820).
        std::optional<save::Sidecar> carried = loaded->sidecar;
        std::string added;
        if (!carried || carried->mode != save::SidecarMode::modern) {
            save::Sidecar taken = carried.value_or(save::Sidecar{});
            std::vector<std::string> switches = sim::imported_options(sim::rule_option_registry(), taken.options);
            for (const std::string& id : switches) {
                if (std::ranges::find(taken.options, id) == taken.options.end()) {
                    added += (added.empty() ? "" : ", ") + id;
                }
            }
            switches.emplace_back(sim::kOriginalWays);
            taken.options = std::move(switches);
            taken.mode = save::SidecarMode::modern;
            // Taken over now, as by the program: a game of the original owes no recount of its invaders (#1766).
            taken.turn_calculation = sim::kTurnCalculation;
            carried = std::move(taken);
        }
        auto remake =
            save::from_original_save(loaded->save, carried, save::kOriginOriginal131, loaded->file_sha256, files[0]);
        if (!remake) {
            return failure("remake-" + std::string{save::to_string(remake.error().code)}, remake.error().message);
        }
        const auto written = save::write_remake_save_file(out_path, *remake);
        if (!written) {
            return failure("remake-" + std::string{save::to_string(written.error().code)}, written.error().message);
        }
        r.data = {{"in", file_name(files[0])},
                  {"out", file_name(files[1])},
                  {"direction", "import"},
                  {"bytes", std::to_string(*written)},
                  {"sidecar", loaded->sidecar ? "used" : "none"},
                  {"origin", remake->meta.origin}};
        std::string warnings;
        for (const std::string& w : loaded->warnings) {
            warnings += (warnings.empty() ? "" : " | ") + w;
        }
        if (!added.empty()) {
            warnings += (warnings.empty() ? "" : " | ") +
                        std::format(
                            "Repairs the Remake always had are on now (the Rules window can switch them off): "
                            "{}.",
                            added);
        }
        if (!warnings.empty()) {
            r.data.emplace_back("warnings", warnings);
        }
        return r;
    }
    // Export.
    auto remake = save::parse_remake_save(*bytes, files[0]);
    if (!remake) {
        return failure("remake-" + std::string{save::to_string(remake.error().code)}, remake.error().message);
    }
    auto state = save::to_original_save(*remake, files[0]);
    if (!state) {
        return failure("remake-" + std::string{save::to_string(state.error().code)}, state.error().message);
    }
    if (const std::string fault = release_held_sales(*state, *remake); !fault.empty()) {
        return failure("rules", fault);
    }
    // The original's fonts have nothing above 0x7E: a letter of a game that went on with other data (#2149). A game
    // taken over from the original without a language was never turned over: its own bytes go back.
    if (remake->names_language || remake->meta.origin == save::kOriginNewGame) {
        const DataLanguage letters = remake->names_language.value_or(DataLanguage::english);
        save::change_names(*state, [&](std::string_view name) { return render::name_for_original(name, letters); });
    }
    const bool with_sidecar = !remake->meta.rules_hash.empty();
    std::string warnings;
    if (const int back = save::recount_invaders_for_export(*remake, *state); back != 0) {
        warnings = std::format(
            "The invaders' counts of this game from an older version were put right in OUT ({} of their ships).", back);
    }
    if (!remake->mod_scripts.empty()) {
        warnings += std::format(
            "{}The game was begun with scripts of mods. The original does not know them: OUT goes on "
            "without them.",
            warnings.empty() ? "" : " | ");
    }
    if (with_sidecar && !overwrite && fs::exists(save::sidecar_path(out_path), ec)) {
        return failure("exists", std::format("{}: the file exists (give --overwrite to replace it)",
                                             save::sidecar_path(out_path).generic_string()));
    }
    if (with_sidecar) {
        if (std::string err = save::write_save_with_sidecar(out_path, *state, save::remake_settings_sidecar(*remake));
            !err.empty()) {
            return failure("io", err);
        }
    } else {
        const auto written = save::write_original_save_file(out_path, *state);
        if (!written) {
            return failure(std::string{save::to_string(written.error().code)}, written.error().message);
        }
        warnings += (warnings.empty() ? "" : " | ") +
                    std::string{
                        "No rules hash recorded (an import that the program has not saved yet): no sidecar written, "
                        "the remake loads the export as a Classic game."};
    }
    if (const std::string left = left_behind(*remake); !left.empty()) {
        warnings += (warnings.empty() ? "" : " | ") + left;
    }
    r.data = {{"in", file_name(files[0])},
              {"out", file_name(files[1])},
              {"direction", "export"},
              {"bytes", std::to_string(state->file_size())},
              {"sidecar", with_sidecar ? save::sidecar_path(out_path).filename().generic_string() : "none"}};
    if (!warnings.empty()) {
        r.data.emplace_back("warnings", warnings);
    }
    return r;
}

}  // namespace

// Adds the save commands.
void register_save_commands(Tool& tool) {
    tool.add({.area = "save",
              .action = "info",
              .summary = "summary of a save game: a 1.31 save or a Remake save (date, empires, counts, rules)",
              .usage = "FILE",
              .examples = "  openmoo2-tool save info SAVE1.GAM\n  openmoo2-tool --json save info GAME.omsave\n"
                          "The format is recognised by the content. A Remake save also shows its format version,\n"
                          "program version, rule set, options, mods, origin, tables and journal size.\n"
                          "The file is only read, never modified.\n",
              .run = run_info});
    tool.add({.area = "save",
              .action = "dump",
              .summary = "all named fields of the records of a 1.31 save game",
              .usage = "FILE [--region NAME] [--all]",
              .examples = "  openmoo2-tool save dump SAVE1.GAM --region player\n"
                          "  openmoo2-tool --json save dump SAVE1.GAM --all\n"
                          "Regions: header, colony, planet, star, leader, player, ship and the tables after the ships "
                          "(see --region\n"
                          "with a wrong name). Without --all only used slots are shown.\n"
                          "A save is game data: do not commit or publish it or its dump.\n",
              .run = run_dump});
    tool.add({.area = "save",
              .action = "sidecar",
              .summary = "the remake's sidecar next to a save (mode, rule set, options) and whether it fits the save",
              .usage = "FILE",
              .examples =
                  "  openmoo2-tool save sidecar SAVE1.GAM\n  openmoo2-tool --json save sidecar SAVE1.GAM\n"
                  "FILE is the save; the sidecar is FILE.openmoo2 next to it. No sidecar means a Classic save.\n"
                  "status: none (no sidecar), ok, stale (the save changed since: the game ignores the sidecar).\n"
                  "The files are only read, never modified.\n",
              .run = run_sidecar});
    tool.add({.area = "save",
              .action = "convert",
              .summary = "a 1.31 save into a Remake save (import), or a Remake save back into a 1.31 save (export)",
              .usage = "IN OUT [--overwrite]",
              .examples =
                  "  openmoo2-tool save convert SAVE1.GAM GAME.omsave\n"
                  "  openmoo2-tool save convert GAME.omsave SAVE2.GAM\n"
                  "The direction follows IN's format. Import takes the settings of IN's sidecar (IN.openmoo2)\n"
                  "when it belongs to IN. Export works when the game fits the original's tables; the settings\n"
                  "go into OUT.openmoo2. IN is only read; OUT and OUT.openmoo2 must not exist unless --overwrite is\n"
                  "given.\n",
              .run = run_convert});
}

}  // namespace openmoo2::cli
