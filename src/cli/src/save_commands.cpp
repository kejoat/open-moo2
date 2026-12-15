// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/cli/save_commands.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/fields.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/sidecar.hpp"

namespace openmoo2::cli {
namespace {

namespace fs = std::filesystem;
using save::FieldValue;
using save::SaveFile;

CommandResult usage_error(std::string message) {
    return {.code = ExitCode::usage, .error_code = "usage", .message = std::move(message)};
}

CommandResult failure(std::string code, std::string message) {
    return {.code = ExitCode::failure, .error_code = std::move(code), .message = std::move(message)};
}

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

Expected<SaveFile, CommandResult> load(std::string_view path) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::path(std::string{path}), ec)) {
        return Unexpected{failure("file-not-found", std::format("{}: no such file", path))};
    }
    auto s = save::read_save_file(fs::path(std::string{path}));
    if (!s) {
        return Unexpected{failure(std::string{save::to_string(s.error().code)}, s.error().message)};
    }
    return std::move(s).value();
}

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

std::string stardate(std::uint16_t x10) {
    return std::format("{}.{}", x10 / 10, x10 % 10);
}

CommandResult run_info(const CommandContext& ctx) {
    Args args;
    if (const std::string err = parse_args(ctx.args, false, args); !err.empty()) {
        return usage_error(err + " (usage: openmoo2-tool save info FILE)");
    }
    const auto loaded = load(args.file);
    if (!loaded.has_value()) {
        return loaded.error();
    }
    const SaveFile& s = loaded.value();
    const auto used_colonies = std::ranges::count_if(s.colonies, [](const save::Colony& c) { return c.used(); });
    const auto used_ships = std::ranges::count_if(s.ships, [](const save::Ship& c) { return c.used(); });
    const std::string rng = std::format("0x{:08x}", s.header.rng_seed);
    CommandResult r;
    r.data = {{"file", file_name(args.file)},
              {"size_bytes", std::to_string(s.file_size())},
              {"standard_size", s.file_size() == save::kStandardSize ? "true" : "false"},
              {"description", utf8(s.header.description)},
              {"stardate", stardate(s.header.stardate_x10)},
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
    r.json_data = std::format(
        "{{\"file\": {}, \"size_bytes\": {}, \"standard_size\": {}, \"description\": {}, \"stardate\": {}, "
        "\"stardate_x10\": {}, \"save_slot\": {}, \"rng_seed\": {}, \"stars\": {}, \"planets\": {}, "
        "\"colonies\": {}, \"players\": [{}], \"ships\": {}, \"tail_bytes\": {}}}",
        json_quote(file_name(args.file)), s.file_size(), s.file_size() == save::kStandardSize ? "true" : "false",
        json_quote(utf8(s.header.description)), json_quote(stardate(s.header.stardate_x10)), s.header.stardate_x10,
        s.header.save_counter, s.header.rng_seed, s.star_count, s.planet_count, used_colonies, players_json, used_ships,
        s.tail.size());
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

std::string_view mode_name(save::SidecarMode mode) {
    return mode == save::SidecarMode::modern ? "modern" : "classic";
}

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

CommandResult run_sidecar(const CommandContext& ctx) {
    Args args;
    if (const std::string err = parse_args(ctx.args, false, args); !err.empty()) {
        return usage_error(err + " (usage: openmoo2-tool save sidecar FILE)");
    }
    const fs::path save_path{std::string{args.file}};
    std::error_code ec;
    if (!fs::is_regular_file(save_path, ec)) {
        return failure("file-not-found", std::format("{}: no such file", args.file));
    }
    std::ifstream in(save_path, std::ios::binary);
    const save::Bytes bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) {
        return failure("io", std::format("{}: cannot read the file", args.file));
    }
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

}  // namespace

void register_save_commands(Tool& tool) {
    tool.add({.area = "save",
              .action = "info",
              .summary = "summary of a 1.31 save game (date, empires, counts, size)",
              .usage = "FILE",
              .examples = "  openmoo2-tool save info SAVE1.GAM\n  openmoo2-tool --json save info SAVE1.GAM\n"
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
}

}  // namespace openmoo2::cli
