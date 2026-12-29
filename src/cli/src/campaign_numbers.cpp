// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// `openmoo2-tool campaign numbers` and `campaign stars` (#1750): which number is which race, technology, building ...
// The file of a campaign names them by number only; the names come from the player's own data and stay on the player's
// screen.
#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "cli_common.hpp"
#include "openmoo2/cli/campaign_commands.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/data_language.hpp"
#include "openmoo2/content/galaxy_inputs.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"

namespace openmoo2::cli {
namespace {

using namespace common;

// Where the names of a kind stand: in the list of names (TECHNAME) from `first` on, or in a file of their own.
struct Kind {
    std::string_view name;
    int lowest, highest;  // the numbers a campaign can write
    int first;            // in the list; -1 = elsewhere
    std::string_view used;
};
constexpr std::array kKinds{
    Kind{"race", 0, 12, -1, "\"race\", \"instead\", {race:5}"},
    Kind{"technology", 0, 211, 83, "give_technology, the condition technology, {technology:40}"},
    Kind{"building", 1, 48, 295, "give_building, the condition building, {building:7}"},
    Kind{"leader", 0, 66, -1, "the condition leader, {leader:12}"},
    Kind{"hull", 0, 5, 542, "\"hull\" of a design and of ships_at"},
    Kind{"weapon", 1, 39, 397, "\"weapons\" of a design"},
    Kind{"special", 1, 38, 344, "\"specials\" of a design"},
    Kind{"armour", 1, 6, 384, "\"armour\" of a design"},
    Kind{"shield", 0, 5, 391, "\"shield\" of a design"},
    Kind{"computer", 0, 5, 443, "\"computer\" of a design"},
    Kind{"drive", 0, 6, 449, "\"drive\" of a design"},
    Kind{"star-name", 0, 828, -1, "{star:12}, a name of the game's own list; a star on a map: campaign stars"},
};

// The names of the player's data, read once each.
class Names {
public:
    Names(const fs::path& folder, DataLanguage chosen) : files_(folder) {
        if (files_.error().empty()) {
            files_.choose_language(chosen);
            language_ = static_cast<unsigned>(files_.language());
            strings_ = content::language_files(files_.language()).e_strings;
        }
    }
    [[nodiscard]] const std::string& error() const noexcept { return files_.error(); }

    // All names of a kind, the first one of number 0.
    Expected<std::vector<std::string>, std::string> of(const Kind& kind) {
        std::vector<std::string> out;
        if (kind.name == "race") {
            constexpr std::size_t kFirstRace = 645;
            auto bytes = files_.entry(strings_, 0);
            if (!bytes) {
                return Unexpected{bytes.error()};
            }
            const auto table = parse_string_table(*bytes, strings_);
            if (!table) {
                return Unexpected{table.error().message};
            }
            for (int n = 0; n <= kind.highest; ++n) {
                const auto name = table->at(kFirstRace + static_cast<std::size_t>(n));
                out.emplace_back(name ? *name : std::string_view{});
            }
        } else if (kind.name == "leader") {
            constexpr std::size_t kNameBytes = 15;
            const auto pool = content::load_leader_pool(files_, language_);
            if (!pool) {
                return Unexpected{pool.error()};
            }
            for (const auto& record : *pool) {
                std::string name;
                for (std::size_t i = 0; i < kNameBytes && record[i] != 0; ++i) {
                    name += static_cast<char>(record[i]);
                }
                out.push_back(std::move(name));
            }
        } else if (kind.name == "star-name") {
            auto stars = content::load_star_names(files_);
            if (!stars) {
                return Unexpected{stars.error()};
            }
            out = std::move(*stars);
        } else {
            auto bytes = files_.entry("TECHNAME.LBX", language_);
            if (!bytes) {
                return Unexpected{bytes.error()};
            }
            const std::vector<std::string> all = packed_strings(*bytes);
            for (std::size_t n = static_cast<std::size_t>(kind.first);
                 n < all.size() && n <= static_cast<std::size_t>(kind.first + kind.highest); ++n) {
                out.push_back(all[n]);
            }
        }
        for (std::string& name : out) {
            std::erase_if(name, [](char c) { return static_cast<unsigned char>(c) < 0x20U; });  // hyphenation points
            name = render::font_text_to_utf8(name, static_cast<DataLanguage>(language_));
        }
        return out;
    }

private:
    content::DataFiles files_;
    unsigned language_ = 0;
    std::string_view strings_{};
};

std::string small(std::string text) {
    std::ranges::transform(text, text.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return text;
}

// The `campaign numbers` command.
CommandResult run_campaign_numbers(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {{"--find", true}, {"--data-dir", true}, {"--language", true}};
    Args args;
    if (std::string error = parse_args(ctx.args, kOptions, args); !error.empty()) {
        return usage_error(std::move(error));
    }
    const std::string_view wanted = args.positional.empty() ? std::string_view{} : args.positional[0];
    if (args.positional.size() > 1 ||
        (!wanted.empty() && std::ranges::find(kKinds, wanted, &Kind::name) == kKinds.end())) {
        std::string all;
        for (const Kind& kind : kKinds) {
            all += (all.empty() ? "" : ", ") + std::string{kind.name};
        }
        return usage_error(std::format("expected one of: {}", all));
    }
    CommandResult out;
    const std::string search = small(std::string{args.value("--find")});
    if (wanted.empty() && search.empty()) {  // what there is to ask for; needs no data
        std::string json;
        for (const Kind& kind : kKinds) {
            out.text += std::format("{:<12}{:>4} to {:<5}{}\n", kind.name, kind.lowest, kind.highest, kind.used);
            json += std::format("{}{{\"kind\": {}, \"lowest\": {}, \"highest\": {}}}", json.empty() ? "" : ", ",
                                json_quote(kind.name), kind.lowest, kind.highest);
        }
        out.data = {{"kinds", std::to_string(kKinds.size())}};
        out.json_data = std::format("{{\"kinds\": [{}]}}", json);
        return out;
    }
    const fs::path folder =
        args.has("--data-dir") ? content::from_utf8(args.value("--data-dir")) : content::default_data_dir();
    const auto language = args.has("--language") ? data_language_of(args.value("--language")) : DataLanguage::automatic;
    if (!language) {
        return usage_error("--language is one of en, de, fr, es, it");
    }
    Names names(folder, *language);
    if (!names.error().empty()) {
        return {.code = ExitCode::unavailable,
                .error_code = "no-game-data",
                .message = std::format("{} (openmoo2-tool import run copies the data of your game, or name its folder "
                                       "with --data-dir)",
                                       names.error())};
    }
    std::string json;
    std::size_t shown = 0;
    for (const Kind& kind : kKinds) {
        if (!wanted.empty() && kind.name != wanted) {
            continue;
        }
        const auto list = names.of(kind);
        if (!list) {
            return failure("bad-game-data", list.error());
        }
        for (std::size_t n = static_cast<std::size_t>(kind.lowest);
             n < list->size() && n <= static_cast<std::size_t>(kind.highest); ++n) {
            const std::string& name = (*list)[n];
            if (small(name).find(search) == std::string::npos) {
                continue;
            }
            ++shown;
            out.text += std::format("{:<12}{:>4}  {}\n", kind.name, n, name);
            json += std::format("{}{{\"kind\": {}, \"number\": {}, \"name\": {}}}", json.empty() ? "" : ", ",
                                json_quote(kind.name), n, json_quote(name));
        }
    }
    out.data = {{"names", std::to_string(shown)}};
    out.json_data = std::format("{{\"names\": [{}]}}", json);
    return out;
}

// The `campaign stars` command: a goal names a star by its number, and only a game that runs has names for them.
CommandResult run_campaign_stars(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {{"--find", true}, {"--language", true}};
    Args args;
    if (std::string error = parse_args(ctx.args, kOptions, args); !error.empty()) {
        return usage_error(std::move(error));
    }
    auto language = args.has("--language") ? data_language_of(args.value("--language")) : DataLanguage::english;
    if (args.positional.size() != 1 || !language) {
        return usage_error("expected one saved game: campaign stars SAVE [--find NAME] [--language en|de|fr|es|it]");
    }
    const auto loaded = save::load_save_with_sidecar(content::from_utf8(args.positional[0]));
    if (!loaded) {
        return failure("bad-save", loaded.error().message);
    }
    if (!args.has("--language") && loaded->sidecar && loaded->sidecar->names_language) {
        language = loaded->sidecar->names_language;  // the save says it itself (#2149)
    }
    const std::string search = small(std::string{args.value("--find")});
    CommandResult out;
    std::string json;
    std::size_t shown = 0;
    const save::SaveFile& game = loaded->save;
    for (std::size_t n = 0; n < game.stars.size() && n < game.star_count; ++n) {
        const save::Star& star = game.stars[n];
        const std::string name = render::font_text_to_utf8(star.name, *language);
        if (small(name).find(search) == std::string::npos) {
            continue;
        }
        ++shown;
        out.text += std::format("{:>4}  {:<16}at {}, {}\n", n, name, star.x, star.y);
        json += std::format("{}{{\"number\": {}, \"name\": {}, \"x\": {}, \"y\": {}}}", json.empty() ? "" : ", ", n,
                            json_quote(name), star.x, star.y);
    }
    out.data = {{"stars", std::to_string(shown)}};
    out.json_data = std::format("{{\"stars\": [{}]}}", json);
    return out;
}

}  // namespace

void register_campaign_numbers(Tool& tool) {
    tool.add({.area = "campaign",
              .action = "stars",
              .summary = "which number is which star on a map, from a saved game",
              .usage = "SAVE [--find NAME] [--language LANGUAGE]",
              .examples =
                  "  openmoo2-tool campaign stars SAVE10.omsave\n"
                  "  openmoo2-tool campaign stars SAVE10.omsave --find sol\n"
                  "Give the map a number as its \"seed\", start the campaign and save: the numbers are the same\n"
                  "every time. A place in the campaign names its star by this number. The save is only read.\n",
              .run = run_campaign_stars});
    tool.add({.area = "campaign",
              .action = "numbers",
              .summary = "which number is which race, technology, building ... in your copy of the game",
              .usage = "[KIND] [--find WORD] [--language LANGUAGE] [--data-dir DIR]",
              .examples = "  openmoo2-tool campaign numbers\n"
                          "  openmoo2-tool campaign numbers race\n"
                          "  openmoo2-tool campaign numbers --find laser\n"
                          "Without KIND it lists the kinds. The names come from your own game data: for your screen,\n"
                          "not for publishing. A campaign holds the numbers only.\n",
              .run = run_campaign_numbers});
}

}  // namespace openmoo2::cli
