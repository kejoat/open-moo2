// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The scripts of mods in a game: the lines of a save and the moments of a turn (script.hpp).
#include "openmoo2/mods/script.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <iterator>
#include <optional>
#include <string_view>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/formats/disc.hpp"
#include "openmoo2/formats/zip.hpp"
#include "openmoo2/package/archive.hpp"
#include "openmoo2/scripting/lua_engine.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "script_moments.hpp"
#include "script_names.hpp"
#include "script_sights.hpp"

namespace openmoo2::mods {
namespace {

using scripting::Command;
using scripting::Event;
using scripting::EventInfo;
using scripting::Function;
using scripting::Value;

std::vector<std::int64_t> first_values(const Mod& mod) {
    std::vector<std::int64_t> out;
    for (const ScriptVariable& v : mod.variables) {
        out.push_back(v.start);
    }
    return out;
}

}  // namespace

std::string script_mark(const Mod& mod) {
    return mod.mark;
}

GameScripts scripts_of(std::span<const std::shared_ptr<const Mod>> mods, std::uint32_t galaxy_seed) {
    GameScripts out;
    for (const std::shared_ptr<const Mod>& mod : mods) {
        if (!mod->script.empty() && out.size() < kMostScripts) {
            out.push_back(
                {.mod = mod, .values = first_values(*mod), .dice = first_dice(script_mark(*mod), galaxy_seed)});
        }
    }
    return out;
}

// SplitMix64: each step adds a fixed odd number, so the row begins again only after 2^64 steps. The few numbers that
// would make the lowest throws a little likelier are passed over. Less than one in 2^32 is such a number, so a handful
// of tries always does.
std::int64_t throw_dice(std::uint64_t& dice, std::int64_t from, std::int64_t to) noexcept {
    const auto next = [&dice] {
        dice += 0x9E37'79B9'7F4A'7C15U;
        std::uint64_t z = dice;
        z = (z ^ (z >> 30U)) * 0xBF58'476D'1CE4'E5B9U;
        z = (z ^ (z >> 27U)) * 0x94D0'49BB'1331'11EBU;
        return z ^ (z >> 31U);
    };
    constexpr int kMostTries = 8;
    const std::uint64_t sides = static_cast<std::uint64_t>(to - from) + 1;  // both are at most a thousand million
    const std::uint64_t uneven = (std::uint64_t{0} - sides) % sides;  // what is left of 2^64 when it is shared out
    std::uint64_t thrown = next();
    for (int n = 1; thrown < uneven && n < kMostTries; ++n) {
        thrown = next();
    }
    return from + static_cast<std::int64_t>(thrown % sides);
}

// ---- in a save ----

namespace {

constexpr std::array<std::string_view, 4> kEnds{"runs", "stopped", "ended", "declined"};  // in the order of ScriptEnd
constexpr std::string_view kFirstWord = "script ";
constexpr std::size_t kLongestReason = 200;

std::vector<std::string_view> words_of(std::string_view line) {
    constexpr std::size_t kMostWords = 12;  // one more than the longest line has: a longer one is none
    std::vector<std::string_view> out;
    while (!line.empty() && out.size() < kMostWords) {
        const std::size_t space = std::min(line.find(' '), line.size());
        out.push_back(line.substr(0, space));
        line.remove_prefix(std::min(space + 1, line.size()));
    }
    return out;
}

std::optional<std::int64_t> number_in(std::string_view s) {
    std::int64_t out = 0;
    const auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), out);
    return !s.empty() && error == std::errc{} && end == s.data() + s.size() ? std::optional{out} : std::nullopt;
}

// One small mod file of a save, read as the file of a stranger; null = it cannot be used here.
std::shared_ptr<const Mod> carried_mod(std::vector<std::uint8_t> bytes, const RuleFile& base,
                                       const sim::RuleLimits& limits) {
    const auto archive = package::Archive::read_bytes(mod_format(), std::move(bytes), "script of the save");
    if (!archive) {
        OPENMOO2_LOG_WARN("mods", "a script of the save cannot be read: {}",
                          log::untrusted(archive.error().sentence(Language::english), kLongestReason));
        return nullptr;
    }
    // Nothing else is in the file this program writes (Mod::carried), and no more of it: asked before anything is read,
    // for a save is loaded before the player is asked about its scripts.
    std::uint64_t bytes_in = 0;
    for (const package::PackedFile& f : (*archive)->files()) {
        bytes_in += f.size;
        const bool own = f.name == mod_format().main_file || f.name == kScriptFile || f.name == kWindowFile ||
                         f.name.starts_with(kLibFolder) || f.name.starts_with("text/");
        if (!own || bytes_in > kMostCarried) {
            OPENMOO2_LOG_WARN("mods", "a script of the save cannot be read: {} does not belong there, or is too large",
                              log::untrusted(f.name));
            return nullptr;
        }
    }
    ReadMod read = read_mod(**archive, base, limits);
    if (read.mod && !read.mod->script.empty()) {
        return read.mod;
    }
    OPENMOO2_LOG_WARN("mods", "a script of the save cannot be used: {}",
                      read.problems.empty()
                          ? std::string{"there is none in it"}
                          : log::untrusted(read.problems.front().sentence(Language::english), kLongestReason));
    return nullptr;
}

std::vector<std::shared_ptr<const Mod>> carried_mods(std::span<const std::uint8_t> files, const RuleFile& base,
                                                     const sim::RuleLimits& limits) {
    constexpr std::uint64_t kDirectory = std::uint64_t{4} << 10;
    std::vector<std::shared_ptr<const Mod>> out;
    if (files.empty() || files.size() > kMostScriptFiles) {
        return out;
    }
    const auto zip = formats::ZipArchive::open(std::make_shared<formats::MemorySource>("scripts of the save", files),
                                               {.entries = kMostScripts, .directory_bytes = kDirectory});
    if (!zip || zip->check_layout()) {
        return out;
    }
    for (const formats::ZipEntry& entry : zip->entries()) {
        out.emplace_back();
        if (entry.method != 0 || entry.size > kMostScriptFiles / kMostScripts) {
            continue;  // this program writes them unpacked, always
        }
        if (auto bytes = zip->read(entry)) {
            out.back() = carried_mod(std::move(*bytes), base, limits);
        }
    }
    return out;
}

// Keeps the numbers in the order of a save: by empire, then by name.
void note_shown(std::vector<ShownNumber>& all, const ShownNumber& one) {
    const auto place = [](const ShownNumber& n) { return std::pair{n.empire, n.name}; };
    const auto at = std::ranges::lower_bound(all, place(one), {}, place);
    if (at != all.end() && place(*at) == place(one)) {
        at->number = one.number;
    } else {
        all.insert(at, one);
    }
}

// "shown <empire> <name> <number>"; nothing = this program cannot have written it, or not for this script.
std::optional<ShownNumber> read_shown(const Mod& mod, std::span<const std::string_view> words) {
    constexpr std::size_t kWords = 4;
    if (words.size() != kWords) {
        return std::nullopt;
    }
    const auto empire = number_in(words[1]), number = number_in(words[3]);
    const auto name = std::ranges::find(mod.shown, words[2]);
    if (!empire || *empire < 1 || *empire > sim::kMostEmpires || name == mod.shown.end() || !number ||
        *number < -kMostCounter || *number > kMostCounter) {
        return std::nullopt;
    }
    return ShownNumber{.empire = static_cast<std::uint8_t>(*empire - 1),
                       .name = static_cast<std::uint8_t>(name - mod.shown.begin()),
                       .number = *number};
}

// "question <empire> <turn> <closed> <given or 0> <text> <answers>", places counted from 1.
constexpr std::size_t kQuestionWords = 6;  // without the answers

std::string question_line(const AskedQuestion& q) {
    std::string out =
        std::format("question {} {} {} {} {}", q.empire + 1, q.turn, q.closed + 1, q.given ? *q.given + 1 : 0, q.text);
    for (const std::string& key : q.answers) {
        out += " " + key;
    }
    return out;
}

// Nothing = this program cannot have written it, or not for this script.
std::optional<AskedQuestion> read_question(const Mod& mod, std::span<const std::string_view> words) {
    if (words.size() <= kQuestionWords || words.size() > kQuestionWords + scripting::kMostAnswers) {
        return std::nullopt;
    }
    const auto known = [&mod](std::string_view key) {
        return mod.words.has(std::string{key}, mod.head.default_language);
    };
    AskedQuestion out{.text = std::string{words[5]}};
    for (const std::string_view key : words.subspan(kQuestionWords)) {
        if (!known(key) || std::ranges::find(out.answers, key) != out.answers.end()) {
            return std::nullopt;
        }
        out.answers.emplace_back(key);
    }
    const auto most = static_cast<std::int64_t>(out.answers.size());
    const auto empire = number_in(words[1]), turn = number_in(words[2]), closed = number_in(words[3]),
               given = number_in(words[4]);
    if (!known(words[5]) || !empire || *empire < 1 || *empire > sim::kMostEmpires || !turn || *turn < 1 ||
        *turn > kMostCounter || !closed || *closed < 1 || *closed > most || !given || *given < 0 || *given > most) {
        return std::nullopt;
    }
    out.empire = static_cast<std::uint8_t>(*empire - 1);
    out.turn = *turn;
    out.closed = static_cast<std::uint8_t>(*closed - 1);
    if (*given > 0) {
        out.given = static_cast<std::uint8_t>(*given - 1);
    }
    return out;
}

// "dice <16 digits>": from the third version of the rules on, and then always.
constexpr int kDiceSince = 3;

std::optional<std::uint64_t> read_dice(std::string_view word) {
    constexpr std::size_t kDigits = 16;
    constexpr int kHex = 16;
    std::uint64_t out = 0;
    const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), out, kHex);
    return word.size() == kDigits && error == std::errc{} && end == word.data() + word.size() ? std::optional{out}
                                                                                              : std::nullopt;
}

// The lines of one script, from "script" on. False = they are not those of this script, or not of this program.
bool read_lines(GameScript& script, std::span<const std::string> lines) {
    constexpr std::size_t kWords = 8, kState = 4, kStop = 4, kValue = 3, kDice = 2;
    const std::vector<std::string_view> first = words_of(lines.front());
    if (first.size() != kWords || first[1] != script_mark(*script.mod)) {
        return false;
    }
    const auto rules = number_in(first[2]);
    if (!rules || *rules < kOldestRules || *rules > kScriptRules) {
        return false;
    }
    script.rules = static_cast<int>(*rules);
    const auto end = std::ranges::find(kEnds, first[3]);
    const auto state = scripting::read_state(std::span<const std::string_view>{first}.subspan(kState));
    if (end == kEnds.end() || !state) {
        return false;
    }
    script.end = static_cast<ScriptEnd>(end - kEnds.begin());
    script.state = *state;
    const std::vector<ScriptVariable>& known = script.mod->variables;
    std::vector<bool> seen(known.size(), false);
    std::optional<std::uint64_t> dice;
    for (const std::string& line : lines.subspan(1)) {
        const std::vector<std::string_view> w = words_of(line);
        if (w.size() == kStop && w[0] == "stop" && !script.state.stop) {
            script.state.stop = scripting::read_stop(std::span<const std::string_view>{w}.subspan(1));
            if (!script.state.stop) {
                return false;
            }
            continue;
        }
        if (!w.empty() && w[0] == "shown") {
            const auto one = read_shown(*script.mod, w);
            const auto same = [&one](const ShownNumber& n) { return n.empire == one->empire && n.name == one->name; };
            if (!one || std::ranges::any_of(script.shown, same)) {
                return false;
            }
            note_shown(script.shown, *one);
            continue;
        }
        if (!w.empty() && w[0] == "question") {
            if (script.asked || !script.runs() || script.rules < scripting::info(Function::ask).since) {
                return false;
            }
            script.asked = read_question(*script.mod, w);
            if (!script.asked) {
                return false;
            }
            continue;
        }
        if (w.size() == kDice && w[0] == "dice" && !dice && script.rules >= kDiceSince) {
            dice = read_dice(w[1]);
            if (!dice) {
                return false;
            }
            script.dice = *dice;
            continue;
        }
        if (w.size() == 2 && w[0] == "settled") {
            const auto turn = number_in(w[1]);
            if (script.settled != 0 || !script.mod->orders[1] || !turn || *turn < 1 || *turn > kMostCounter) {
                return false;
            }
            script.settled = *turn;
            continue;
        }
        const auto value = w.size() == kValue && w[0] == "value" ? number_in(w[2]) : std::nullopt;
        const auto at = value ? std::ranges::find(known, w[1], &ScriptVariable::id) : known.end();
        if (at == known.end() || *value < at->limits.min || *value > at->limits.max) {
            return false;
        }
        const auto place = static_cast<std::size_t>(at - known.begin());
        if (seen[place]) {
            return false;
        }
        seen[place] = true;
        script.values[place] = *value;
    }
    return script.state.stop.has_value() == (script.end == ScriptEnd::fault) &&
           dice.has_value() == (script.rules >= kDiceSince);
}

}  // namespace

std::vector<std::uint8_t> script_files(const GameScripts& scripts) {
    if (scripts.empty()) {
        return {};
    }
    std::vector<formats::ZipFile> files;
    for (const GameScript& s : scripts) {
        files.push_back({.name = std::format("{}.ommod", files.size() + 1), .bytes = s.mod->carried});
    }
    return formats::write_stored_zip(files);
}

std::vector<std::string> script_lines(const GameScripts& scripts) {
    std::vector<std::string> out;
    if (const auto looks = std::ranges::find_if(scripts, [](const GameScript& s) { return s.runs() && s.seen; });
        looks != scripts.end()) {
        out = seen_lines(*looks->seen);  // once, before the first script: it is that of all
    }
    for (const GameScript& s : scripts) {
        out.push_back(std::format("{}{} {} {} {}", kFirstWord, script_mark(*s.mod), s.rules,
                                  kEnds.at(static_cast<std::size_t>(s.end)), scripting::state_words(s.state)));
        if (s.end == ScriptEnd::fault && s.state.stop) {
            out.push_back("stop " + scripting::stop_words(*s.state.stop));
        }
        if (s.rules >= kDiceSince) {
            out.push_back(std::format("dice {:016x}", s.dice));
        }
        for (std::size_t i = 0; i < s.values.size() && i < s.mod->variables.size(); ++i) {
            if (s.values[i] != s.mod->variables[i].start) {
                out.push_back(std::format("value {} {}", s.mod->variables[i].id, s.values[i]));
            }
        }
        for (const ShownNumber& n : s.shown) {
            out.push_back(std::format("shown {} {} {}", n.empire + 1, s.mod->shown.at(n.name), n.number));
        }
        if (s.runs() && s.asked) {
            out.push_back(question_line(*s.asked));
        }
        if (s.settled > 0 && s.mod->orders[1]) {
            out.push_back(std::format("settled {}", s.settled));
        }
    }
    return out;
}

ReadScripts read_scripts(std::span<const std::uint8_t> files, std::span<const std::string> lines, const RuleFile& base,
                         const sim::RuleLimits& limits) {
    ReadScripts out;
    if (files.empty() && lines.empty()) {
        return out;
    }
    const std::vector<std::shared_ptr<const Mod>> mods = carried_mods(files, base, limits);
    std::vector<std::span<const std::string>> groups;  // the lines of each script
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].starts_with(kFirstWord)) {
            std::size_t end = i + 1;
            while (end < lines.size() && !lines[end].starts_with(kFirstWord)) {
                ++end;
            }
            groups.push_back(lines.subspan(i, end - i));
        }
    }
    if (mods.empty()) {
        out.lost = std::clamp<std::size_t>(groups.size(), 1, kMostScripts);
        return out;
    }
    const auto first = std::ranges::find_if(lines, [](const std::string& l) { return l.starts_with(kFirstWord); });
    const auto seen = read_seen(lines.first(static_cast<std::size_t>(first - lines.begin())));
    // Lines and files that do not belong together: nobody knows whose they are.
    const bool fit = groups.size() == mods.size();
    for (std::size_t i = 0; i < mods.size(); ++i) {
        if (!mods[i]) {
            ++out.lost;
            continue;
        }
        GameScript script{.mod = mods[i], .values = first_values(*mods[i])};
        if (!fit || !read_lines(script, groups[i])) {
            OPENMOO2_LOG_WARN(
                "mods",
                "the script of the mod {} ends: its lines in the save are damaged, or of other rules than "
                "number {}",
                log::untrusted(mods[i]->head.id), kScriptRules);
            script = {
                .mod = mods[i], .end = ScriptEnd::other_program, .values = first_values(*mods[i]), .ended_now = true};
        }
        script.seen = script.runs() && script.rules >= kDiceSince ? seen : nullptr;
        out.scripts.push_back(std::move(script));
    }
    return out;
}

// ---- a turn ----

namespace {

constexpr int kControl = 0x28;  // who plays the empire (save/seats.hpp)
constexpr std::uint8_t kPerson = 100;

// One script for the length of one turn: its answers, its orders and the room.
class Running final : public scripting::GameAccess {
public:
    Running(GameScript& script, std::size_t place, sim::TurnState& game, const sim::TurnRules& rules, ScriptsStep& step,
            scripting::ScriptEngine& engine, GameMode mode, Sights& sights)
        : script_(script), place_(place), game_(game), rules_(rules), step_(step), sights_(sights) {
        if (!script.runs()) {
            return;
        }
        for (const ScriptVariable& v : script.mod->variables) {
            map_.variables.push_back(v.limits);
        }
        state_.variables = script.values;
        dice_ = script.dice;
        scripting::Limits limits = scripting::kModLimits;
        limits.version = script.rules;
        const std::string why = host_.start(mode, script.mod->script, engine, limits, script.mod->lib);
        if (why.empty()) {
            host_.restore(script.state);
        } else if (host_.start_fault() == scripting::Fault::machine) {
            step_.machine_fault = host_.detail().empty() ? why : host_.detail();
        } else if (host_.start_fault() != scripting::Fault::none) {  // none: Classic
            const std::int64_t turn = std::max<std::int64_t>(sim::mission_turn(game), 0);
            script_.state.stop = {.fault = host_.start_fault(),
                                  .event = turn == 0 ? Event::turn_start : Event::turn_end,
                                  .turn = std::max<std::int64_t>(turn, 1)};
            ended();
        }
    }

    // The question that has waited is over, whether the script listens or not: the answer of the person, or the one for
    // "closed". Nothing holds it up, also not that the empire is beaten or somebody else plays it by now.
    void answer(std::int64_t turn) {
        if (!script_.runs() || !script_.asked) {
            return;
        }
        const AskedQuestion q = *std::exchange(script_.asked, std::nullopt);
        tell({.event = Event::answered,
              .turn = turn,
              .who = std::int64_t{q.empire} + 1,
              .question = q.text,
              .answer = q.answers.at(q.given.value_or(q.closed))});
    }

    // Whether it listens to something that is found by comparing with what was seen last.
    [[nodiscard]] bool compares() const {
        return script_.runs() && (host_.wants(Event::colony_founded) || host_.wants(Event::colony_lost) ||
                                  host_.wants(Event::technology_known));
    }
    void saw(std::shared_ptr<const SeenGame> seen) { script_.seen = std::move(seen); }

    // Tells the script about a moment and takes over what it leaves. `next_` = the turn in which a person can answer.
    void tell(EventInfo event) {
        if (!step_.machine_fault.empty() || !script_.runs() || !host_.wants(event.event)) {
            return;
        }
        turn_ = event.turn;
        next_ = event.event == Event::turn_start ? event.turn : event.turn + 1;
        owners_.clear();
        room_.clear();
        if (event.event == Event::turn_end && script_.rules >= kDiceSince) {
            event.left_out = left_out_;
        }
        const std::uint64_t dice = dice_;
        if (!scripting::is_happening(event.event)) {
            host_.notify(event, *this);
        } else if (!host_.tell_happening(event, *this)) {
            ++left_out_;
            dice_ = dice;  // as if it had not begun
        }
        if (host_.state().stop && host_.state().stop->fault == scripting::Fault::machine) {
            step_.machine_fault = host_.detail().empty() ? "this PC cannot run it" : host_.detail();
            return;
        }
        script_.state = host_.state();
        script_.values = state_.variables;
        script_.dice = dice_;
        if (script_.state.stop) {
            ended();
        }
    }

    Expected<Value, std::string> ask(Function question, std::span<const Value> args) const override {
        if (question == Function::turn) {
            return Value{turn_};
        }
        if (question == Function::empires) {
            return Value{std::int64_t{game_.num_players}};
        }
        if (question == Function::person) {
            const auto empire = empire_of(words(), args[0]);
            if (!empire) {
                return Unexpected{empire.error()};
            }
            return Value{person(*empire)};
        }
        if (question == Function::random) {
            const std::int64_t from = std::get<std::int64_t>(args[0]), to = std::get<std::int64_t>(args[1]);
            if (from > to) {
                return Unexpected{std::format("there is no number from {} to {}", from, to)};
            }
            return Value{throw_dice(dice_, from, to)};
        }
        if (scripting::is_sight(question)) {
            return sights_.ask(question, args);
        }
        const auto c = condition_of(words(), question, args);
        if (!c) {
            return Unexpected{c.error()};
        }
        if (question == Function::treaty) {
            return Value{treaty(*c)};
        }
        std::int64_t value = 0;
        if (question == Function::systems) {
            if (owners_.empty()) {
                owners_ = sim::star_owners(game_);
            }
            value = std::ranges::count(owners_, c->who);
        } else if (question == Function::fleet_strength) {
            value = sim::fleet_strength(game_, c->who);
        } else {
            value = sim::condition_value(game_, map_, state_, *c);
        }
        const scripting::Param& row = scripting::info(question).result;
        if (row.kind == scripting::Kind::boolean) {
            return Value{value != 0};
        }
        return Value{std::clamp(value, row.min, row.max)};  // the game can hold more than a script is told
    }

    std::string refusal(const Command& command) const override {
        std::string why = fault_of(command);
        if (!why.empty() || command.function != Function::add_people || std::get<std::int64_t>(command.args[3]) < 0) {
            return why;
        }
        return full(*order_of(words(), command)) ? "the colony is full" : "";  // the order itself looks again
    }

    std::string apply(const Command& command) override {
        if (std::string why = fault_of(command); !why.empty()) {
            return why;  // an order before it has changed what this one hangs on
        }
        if (command.function == Function::show) {  // no change of the game: no line in its journal
            note_shown(script_.shown, {.empire = static_cast<std::uint8_t>(*empire_of(words(), command.args[0])),
                                       .name = static_cast<std::uint8_t>(*shown_name(*script_.mod, command.args[1])),
                                       .number = std::get<std::int64_t>(command.args[2])});
            return {};
        }
        if (command.function == Function::ask) {  // nor is a question one
            script_.asked = *question_of(words(), command);
            script_.asked->turn = next_;
            step_.asked.push_back(script_.asked->empire);
            return {};
        }
        owners_.clear();
        room_.clear();
        sights_.forget();
        // What these orders change stands in these tables.
        const std::array<sim::RecordTable, 4> before{game_.players, game_.colonies, game_.planets, game_.stars};
        sim::MissionStep step;
        std::string why = sim::carry_out_order(game_, map_, state_, *order_of(words(), command), step, &rules_);
        for (sim::MissionNews& news : step.news) {
            step_.news.push_back({.script = place_, .empire = news.who, .text = std::move(news.text)});
        }
        const auto same = [](const sim::RecordTable& a, const sim::RecordTable& b) {
            return std::ranges::equal(a.bytes(), b.bytes());
        };
        const bool changed = !same(before[0], game_.players) || !same(before[1], game_.colonies) ||
                             !same(before[2], game_.planets) || !same(before[3], game_.stars);
        for (std::string& line : step.journal) {
            if (changed && step_.journal.size() < kMostJournalLines) {
                step_.journal.push_back(std::move(line));
            }
        }
        step_.game_changed = step_.game_changed || step.game_changed;
        return why;
    }

private:
    // Why the order cannot be given, as far as a look at the tables tells.
    [[nodiscard]] std::string fault_of(const Command& command) const {
        if (command.function == Function::show) {
            const auto empire = empire_of(words(), command.args[0]);
            const auto name = shown_name(*script_.mod, command.args[1]);
            return !empire            ? empire.error()
                   : !name            ? name.error()
                   : !person(*empire) ? std::format("no person plays empire {}", *empire + 1)
                                      : std::string{};
        }
        if (command.function == Function::ask) {
            const auto question = question_of(words(), command);
            return !question                   ? question.error()
                   : !person(question->empire) ? std::format("no person plays empire {}", question->empire + 1)
                   : script_.asked             ? std::string{"a question of this mod waits already"}
                                               : boxes_fault(question->empire);
        }
        const auto order = order_of(words(), command);
        if (!order) {
            return order.error();
        }
        if (order->kind == sim::CampaignOrderKind::message && !person(order->who)) {
            return std::format("no person plays empire {}", order->who + 1);
        }
        if (order->kind == sim::CampaignOrderKind::message) {
            if (std::string why = boxes_fault(order->who); !why.empty()) {
                return why;
            }
        }
        return sim::campaign_order_fault(game_, map_, state_, *order);
    }
    [[nodiscard]] ScriptWords words() const { return {.mod = *script_.mod, .empires = game_.num_players}; }
    [[nodiscard]] bool person(int empire) const {
        return empire >= 0 && empire < game_.num_players && game_.players.u8(empire, kControl) == kPerson;
    }
    // Why this person gets no further box at the end of this turn; "" = he does.
    [[nodiscard]] std::string boxes_fault(int empire) const {
        const auto told = [empire](const ScriptNews& n) { return !n.stopped && n.empire == empire; };
        const auto boxes = std::ranges::count_if(step_.news, told) + std::ranges::count(step_.asked, empire);
        return boxes < kMostMessages ? std::string{}
                                     : std::format("empire {} has had {} messages and questions", empire + 1, boxes);
    }
    // Whether nobody more finds room in the colony of the order, which the game has. Looked up once for a moment.
    [[nodiscard]] bool full(const sim::CampaignOrder& o) const {
        if (room_.empty()) {
            room_ = sim::room_for_people(game_, rules_);
        }
        const int planet = planet_at(game_, o.star, o.orbit);
        return planet < 0 || room_.at(static_cast<std::size_t>(planet)) == 0;
    }
    void ended() {
        script_.asked.reset();  // nobody would hear the answer
        script_.end = ScriptEnd::fault;
        step_.news.push_back({.script = place_, .stopped = true});
    }
    // The strongest that there is: a pact before the treaties that can stand beside it.
    [[nodiscard]] std::string treaty(sim::MissionCondition c) const {
        for (const auto& [kind, name] :
             {std::pair{sim::TreatyKind::alliance, "alliance"},
              std::pair{sim::TreatyKind::non_aggression, "non_aggression"}, std::pair{sim::TreatyKind::trade, "trade"},
              std::pair{sim::TreatyKind::research, "research"}}) {
            c.treaty = kind;
            if (sim::condition_value(game_, map_, state_, c) != 0) {
                return name;
            }
        }
        return "none";
    }

    GameScript& script_;
    std::size_t place_;
    sim::TurnState& game_;
    const sim::TurnRules& rules_;
    ScriptsStep& step_;
    Sights& sights_;      // shared by all scripts of the turn
    sim::Mission map_{};  // nothing but the limits of the flags and counters
    sim::MissionState state_{};
    std::int64_t turn_ = 0;
    std::int64_t next_ = 0;
    mutable std::vector<int> owners_{};  // of this moment: a script may ask a thousand times
    mutable std::vector<int> room_{};    // the same: for how many people there is room, by planet
    mutable std::uint64_t dice_ = 0;     // a question throws them
    std::int64_t left_out_ = 0;          // what happened in this turn without being told
    scripting::ScriptHost host_{};
};

}  // namespace

ScriptsStep run_scripts(GameScripts& scripts, sim::TurnState& game, const sim::TurnRules& rules, GameMode mode,
                        bool begins) {
    ScriptsStep step;
    if (mode == GameMode::classic || std::ranges::none_of(scripts, &GameScript::runs)) {
        return step;
    }
    const auto engine = scripting::make_lua_engine();
    Sights sights(game, rules);
    std::vector<std::unique_ptr<Running>> all;
    for (std::size_t i = 0; i < scripts.size(); ++i) {
        all.push_back(std::make_unique<Running>(scripts[i], i, game, rules, step, *engine, mode, sights));
    }
    const std::int64_t turn = std::max<std::int64_t>(sim::mission_turn(game), 0);
    if (!begins) {
        // Found before the first script runs: what one of them does adds nothing to it and takes nothing away.
        const auto looks = std::ranges::find_if(scripts, [](const GameScript& s) { return s.runs() && s.seen; });
        const std::shared_ptr<const SeenGame> seen = looks == scripts.end() ? nullptr : looks->seen;
        const std::vector<EventInfo> happened = happenings(game, seen.get(), turn);
        for (const auto& one : all) {
            one->answer(turn);
        }
        for (const EventInfo& moment : happened) {
            for (const auto& one : all) {
                one->tell(moment);
            }
        }
        for (const auto& one : all) {
            one->tell({.event = Event::turn_end, .turn = turn});
        }
    }
    for (const auto& one : all) {
        one->tell({.event = Event::turn_start, .turn = turn + 1});
    }
    if (step.machine_fault.empty()) {
        const bool needed = std::ranges::any_of(all, [](const auto& one) { return one->compares(); });
        const auto now = needed ? std::make_shared<const SeenGame>(see(game)) : nullptr;
        for (const auto& one : all) {
            one->saw(one->compares() ? now : nullptr);
        }
    }
    return step;
}

}  // namespace openmoo2::mods
