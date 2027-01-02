// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// One mod as its author made it (docs/design/mods.md section 5): the package with mod.json, its words, the numbers of
// the rules it changes and its script. The file comes from a stranger; what is wrong with it is a sentence with file
// and line, and a mod with a mistake changes nothing at all.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/formats/own_picture.hpp"
#include "openmoo2/formats/own_sound.hpp"
#include "openmoo2/package/archive.hpp"
#include "openmoo2/package/head.hpp"
#include "openmoo2/package/problem.hpp"
#include "openmoo2/package/words.hpp"
#include "openmoo2/scripting/script_host.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/sim/rule_limits.hpp"

namespace openmoo2::mods {

// The file: a zip archive with the ending .ommod, or an author's folder with the same content.
[[nodiscard]] const package::Format& mod_format() noexcept;

// One sound: more than the longest one has, so that it is unpacked in a moment. Music may have
// package::kMostEntryBytes.
inline constexpr std::uint64_t kMostSoundBytes = std::uint64_t{4} << 20;
// One picture: three times what the largest one of the game takes without packing. And the dots of all pictures of
// one mod together, which stay in memory while it is switched on: some fifty whole screens.
inline constexpr std::uint64_t kMostPictureBytes = std::uint64_t{4} << 20;
inline constexpr std::uint64_t kMostPictureDots = std::uint64_t{16} << 20;
inline constexpr std::size_t kMostNumbers = 20'000;  // more than the rule tables have
// The script of a mod (#2801), the one place there is, and how many flags and counters it may name.
inline constexpr std::string_view kScriptFile = "script/main.lua";
inline constexpr std::size_t kMostVariables = 64;
// The second text, which fills the windows of the mod (#2804), and how many numbers the first one may pass on to it.
inline constexpr std::string_view kWindowFile = "script/window.lua";
inline constexpr std::size_t kMostShown = 32;
// The files that both may take with use() (#2953): script/lib/NAME.lua.
inline constexpr std::string_view kLibFolder = "script/lib/";
// The screens that a panel of a mod can stand beside (#2846): the galaxy map, a colony, the list of colonies and the
// fleets, in the order of ui::kModPanelScreens.
inline constexpr std::array<std::string_view, 4> kPanelScreens{"map", "colony", "colonies", "fleets"};
// What a mod may ask for besides (#2847): orders for the player behind a button, and at the start of his turn.
inline constexpr std::array<std::string_view, 2> kOrderMoments{"press", "my_turn"};
inline constexpr std::int64_t kMostCounter = 1'000'000'000;  // as in a campaign
// What a save carries of a mod with a script: mod.json, the words and the script together.
inline constexpr std::size_t kMostCarried = std::size_t{512} << 10;

// "economy.building_cost.7": one number of a rule table.
struct Number {
    std::string table{};
    std::uint32_t row = 0, col = 0;
    std::int32_t value = 0;
    std::string file{};  // where the author wrote it
    std::uint32_t line = 0;
};
// "opt.galaxy.no_wormholes": true. One switch of the Rules window for a new game (#2942).
struct Switch {
    std::string id{};
    bool on = false;
    std::string file{};  // where the author wrote it
    std::uint32_t line = 0;
};
// The one value that a place may have although its table allows more: a boarding shuttle has one attempt
// (combat.fighter_shots.0).
[[nodiscard]] std::optional<std::int32_t> only_value(std::string_view table, std::uint32_t col) noexcept;

// A mod that cannot run beside this one.
struct NotWith {
    std::string id{};
    std::string why{};  // the name of a text, may be empty
};

// A piece of music or a sound in place of the game's (#1883).
struct ModSound {
    const formats::SoundPlace* place = nullptr;
    formats::SoundShape shape{};  // for an author with the true length, else as the head of the file says
    std::string file{};           // "sounds/click.wav"
    package::PackedPlace where{};
};

// A PNG in place of a still picture of the player's data (#2945).
struct ModPicture {
    std::string archive{};   // "BUFFER0.LBX"
    std::size_t number = 0;  // its entry there
    std::string file{};      // "pictures/buffer0/161.png"
    formats::PngSize size{};
    // The entry that takes the place of the data's; null while nobody has looked at it with the player's data.
    std::shared_ptr<const std::vector<std::uint8_t>> entry{};
};

// A flag or a counter in which the script remembers something. One that is written for each empire stands here once for
// every empire there can be, "debt_1" and so on.
struct ScriptVariable {
    std::string id{};
    bool counter = false;
    sim::MissionVariable limits{};
    std::int64_t start = 0;
};

// Own names for things of the game (#2490): "building:7" (formats::named_thing) with the name as its author wrote it.
using NameList = std::map<std::string, std::string, std::less<>>;

struct Mod {
    package::Head head{};
    package::Words words{};
    std::vector<std::string> after{};  // a hint for the order
    std::vector<NotWith> not_with{};
    std::vector<Number> numbers{};                         // by table, row and column, each place once
    std::size_t tables = 0;                                // of the rules it changes
    std::vector<Switch> switches{};                        // by id, each once; at most one of a line is on
    std::vector<ModSound> sounds{};                        // each place once
    std::map<std::string, NameList, std::less<>> names{};  // by language
    std::vector<ModPicture> pictures{};                    // each place once; only shown, like names
    std::vector<std::string> pictures_elsewhere{};         // files for another copy of the game, left out here
    std::string script{};                                  // its text, empty = none. Only its signs are looked at here
    std::vector<ScriptVariable> variables{};
    std::string window{};                   // the text that fills its windows, empty = none; only beside a script
    std::vector<scripting::LibFile> lib{};  // the files that both may use, by name
    std::vector<std::string> shown{};       // the names of the numbers that the script may show a person in them
    std::array<bool, kPanelScreens.size()> panels{};  // beside which screens its window text fills a panel
    std::array<bool, kOrderMoments.size()> orders{};  // when its window text wants to order something for the player
    [[nodiscard]] bool wants_orders() const noexcept { return orders[0] || orders[1]; }
    // What runs: each of the two texts with the files it may use.
    [[nodiscard]] scripting::ScriptText rule_script() const { return {script, lib}; }
    [[nodiscard]] scripting::ScriptText window_script() const { return {window, lib}; }
    // mod.json, the words and all texts of the script as a mod of their own, for the save; empty without a script.
    std::vector<std::uint8_t> carried{};
    std::string mark{};    // SHA-256 of it: what the player has allowed is asked for all the time
    std::string sha256{};  // of the file, empty = a folder
    // SHA-256 of what a game takes from it: the main file, the words, the numbers and the script. Names are only shown,
    // so a save says the same with and without them.
    std::string content{};
    [[nodiscard]] std::string title(std::string_view language) const {
        return words.find(head.title, language, head.default_language);
    }
    // The things that have a name for a player whose data have this language: in it, or in the default language.
    [[nodiscard]] std::vector<std::string> named_things(std::string_view language) const;
    // Those that have one in any language.
    [[nodiscard]] std::vector<std::string> named_things() const;
};

// A mod, or what is wrong with it.
struct ReadMod {
    std::shared_ptr<const Mod> mod{};  // null after a mistake
    package::Head head{};              // as far as it could be read, for a list that shows the mod all the same
    std::string title{};               // in the default language, may be empty
    std::vector<package::Problem> problems{};
};
// `base` are the numbers of the program and `limits` what each table allows (content::rule_limits).
// `whole` = for an author: his sounds are unpacked to their end and must have their check sums. The game only looks at
// their heads here, or a folder full of mods would stop it for a minute, and at the rest when it plays them. A sign in
// a name that the game draws as another one is a mistake for him; in the game the mod works, with a stroke in its
// place.
// `pictures` finds what a PNG takes the place of; without it only the heads of the files are looked at, and nothing
// of them can be shown.
[[nodiscard]] ReadMod read_mod(const package::Archive& archive, const RuleFile& base, const sim::RuleLimits& limits,
                               bool whole = false, const formats::FindPicture& pictures = {});

// "economy.building_cost.7" or "design.hull.2.0" for a place of a table: a single value has no number behind its name,
// a table of one row only the column.
[[nodiscard]] std::string place_name(std::string_view table, const sim::RuleLimit& shape, std::uint32_t row,
                                     std::uint32_t col);

}  // namespace openmoo2::mods
