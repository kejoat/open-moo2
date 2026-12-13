#include "openmoo2/cli/save_commands.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"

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
            if (!f.text.empty()) {
                out += std::format(" {}=\"{}\"", f.name, utf8(f.text));
            }
        } else if (f.number != 0) {
            out += std::format(" {}={}", f.name, f.number);
        }
    }
    return out + "\n";
}

constexpr std::array<std::string_view, 6> kRegions = {"header", "colony", "planet", "star", "player", "ship"};

CommandResult run_dump(const CommandContext& ctx) {
    Args args;
    if (const std::string err = parse_args(ctx.args, true, args); !err.empty()) {
        return usage_error(err + " (usage: openmoo2-tool save dump FILE [--region NAME] [--all])");
    }
    if (!args.region.empty() && std::ranges::find(kRegions, args.region) == kRegions.end()) {
        return usage_error(
            std::format("unknown region '{}' (header, colony, planet, star, player, ship)", args.region));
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
    if (wanted("header")) {
        const auto fields = save::describe(s.header);
        json += ", \"header\": " + element_json(0, 0, fields);
        r.text += element_text("header", 0, 0, fields);
    }
    // One table: all slots with --all, else only the used ones.
    const auto table = [&](std::string_view region, const auto& recs, std::size_t base, std::size_t stride, auto used) {
        if (!wanted(region)) {
            return;
        }
        std::string items;
        for (std::size_t i = 0; i < recs.size(); ++i) {
            if (!args.all && !used(i)) {
                continue;
            }
            const auto fields = save::describe(recs[i]);
            items += (items.empty() ? "" : ", ") + element_json(i, base + i * stride, fields);
            r.text += element_text(region, i, base + i * stride, fields);
        }
        json += std::format(", {}: [{}]", json_quote(region), items);
    };
    table("colony", s.colonies, save::kColonyOffset, save::kColonySize,
          [&](std::size_t i) { return s.colonies[i].used(); });
    table("planet", s.planets, save::kPlanetOffset, save::kPlanetSize,
          [&](std::size_t i) { return i < s.planet_count; });
    table("star", s.stars, save::kStarOffset, save::kStarSize, [&](std::size_t i) { return i < s.star_count; });
    table("player", s.players, save::kPlayerOffset, save::kPlayerSize,
          [&](std::size_t i) { return i < s.player_count; });
    table("ship", s.ships, save::kShipOffset, save::kShipSize, [&](std::size_t i) { return s.ships[i].used(); });
    r.json_data = json + "}";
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
              .examples =
                  "  openmoo2-tool save dump SAVE1.GAM --region player\n"
                  "  openmoo2-tool --json save dump SAVE1.GAM --all\n"
                  "Regions: header, colony, planet, star, player, ship. Without --all only used slots are shown.\n"
                  "A save is game data: do not commit or publish it or its dump.\n",
              .run = run_dump});
}

}  // namespace openmoo2::cli
