// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The scripts of mods from a new game to the save (mod_scripts.hpp).
#include "mod_scripts.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <iterator>
#include <utility>

#include "campaign_script.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/units.hpp"

namespace openmoo2::app {
namespace {

static_assert(mods::kMostScriptFiles <= save::kRemakeMaxCampaign, "a save has no room for the scripts of its mods");

constexpr std::size_t kLongestText = 600;  // letters of a message, so that its box fits the screen
constexpr std::size_t kMostNamed = 2;      // titles in one sentence
constexpr std::size_t kLongestOfTwo = 24;  // letters of a title beside another one
constexpr std::size_t kLongestName = 40;   // letters of a title in a box
constexpr std::array<Language, 2> kLanguages{Language::english, Language::german};  // in the order of BothTexts

// The title of a mod as one line, in quotation marks.
std::string title_of(const mods::Mod& mod, Language language, std::size_t longest = kLongestName) {
    return quoted_title(mod.title(language == Language::german ? "de" : "en"), longest);
}

// "\"A\", \"B\" and more: 2".
std::string titles_of(const mods::GameScripts& scripts, Language language, const auto& counts,
                      std::size_t most = kMostNamed) {
    const std::size_t longest = std::ranges::count_if(scripts, counts) > 1 ? kLongestOfTwo : kLongestName;
    std::string out;
    std::size_t named = 0, more = 0;
    for (const mods::GameScript& s : scripts) {
        if (!counts(s)) {
            continue;
        }
        if (named++ < most) {
            out += (out.empty() ? "" : ", ") + title_of(*s.mod, language, longest);
        } else {
            ++more;
        }
    }
    if (more > 0) {
        out += std::format("{}{}", language == Language::german ? " und weitere: " : " and more: ", more);
    }
    return out;
}

GameMode mode_of(const Session& session) {
    return session.program_is_classic() ? GameMode::classic : GameMode::remake;
}

bool is_unknown(const Session& session, const mods::GameScript& script) {
    return script.runs() && !script_mark_allowed(session, mods::script_mark(*script.mod));
}

// The number a game's galaxy is made of (docs/re/rng.md).
std::uint32_t galaxy_seed(const save::SaveFile& game) {
    constexpr std::size_t kGalaxySeed = 0x108;
    std::uint32_t out = 0;
    for (std::size_t i = 0; i < sizeof out; ++i) {
        out |= std::uint32_t{game.header.raw.at(kGalaxySeed + i)} << (8 * i);
    }
    return out;
}

// The scripts the player has not allowed do not run in this game: he has said no, or a new game got them by a way that
// did not ask.
void decline_unknown(const Session& session, mods::GameScripts& scripts) {
    for (mods::GameScript& s : scripts) {
        if (is_unknown(session, s)) {
            OPENMOO2_LOG_WARN("app", "the script of the mod {} is not allowed: the game goes on without it",
                              log::untrusted(s.mod->head.id));
            s.end = mods::ScriptEnd::declined;
        }
    }
}

// This PC cannot run them: the game goes on without.
void end_all(mods::GameScripts& scripts, std::int64_t turn) {
    for (mods::GameScript& s : scripts) {
        if (s.runs()) {
            s.end = mods::ScriptEnd::fault;
            s.state.stop = scripting::ScriptStop{
                .fault = scripting::Fault::machine, .event = scripting::Event::turn_start, .turn = turn};
        }
    }
}

void add(BothTexts& texts, const BothTexts& more) {
    for (std::size_t i = 0; i < texts.size(); ++i) {
        if (!more[i].empty()) {
            texts[i] += (texts[i].empty() ? "" : "\n\n") + more[i];
        }
    }
}

}  // namespace

// ---- words ----

std::string quoted_mod_title(const mods::Mod& mod, Language language) {
    return title_of(mod, language);
}

std::string mod_script_question(const Session& session, const std::string& title, bool pages) {
    const std::string name = quoted_title(title, kLongestName);
    if (session.language == Language::german) {
        return std::format(
            "Der Mod {} hat ein Skript, ein kleines Programm seines Autors. Es kann dein Spiel ändern {}und sonst "
            "nichts: keine Dateien, kein Netzwerk, kein anderes Programm. Einschalten?",
            name, pages ? "und dir Seiten zeigen " : "");
    }
    return std::format(
        "The mod {} has a script, a small program by its author. It can change your game {}and nothing else: no files, "
        "no network, no other program. Switch it on?",
        name, pages ? "and show you pages " : "");
}

std::string mod_load_question(const Session& session, const mods::GameScripts& scripts) {
    const std::string titles = titles_of(
        scripts, session.language, [&session](const mods::GameScript& s) { return is_unknown(session, s); },
        1);  // the box with YES and NO has little room
    const bool pages = std::ranges::any_of(
        scripts, [&session](const mods::GameScript& s) { return is_unknown(session, s) && !s.mod->window.empty(); });
    return session.language == Language::german
               ? std::format(
                     "Dieses Spiel hat Skripte von Mods, die hier neu sind: {}. Sie können ein Spiel ändern {}und "
                     "sonst nichts: keine Dateien, kein Netzwerk, kein anderes Programm. Von jetzt an erlauben? "
                     "Bei Nein geht dieses Spiel ohne sie weiter.",
                     titles, pages ? "und Seiten zeigen " : "")
               : std::format(
                     "This game has scripts of mods that are new here: {}. They can change a game {}and nothing "
                     "else: no files, no network, no other program. Allow them from now on? With No this game "
                     "goes on without them.",
                     titles, pages ? "and show pages " : "");
}

mods::Units units_of(const Session& session) {
    const unsigned language = unit_language(session);
    return {.money = std::string{ui::money_unit(language)}, .research = std::string{ui::research_unit(language)}};
}

std::string mod_script_report(const mods::GameScripts& scripts, const mods::ScriptNews& news, Language language,
                              const mods::Units& units) {
    const mods::GameScript& script = scripts.at(news.script);
    const bool de = language == Language::german;
    const std::string title = title_of(*script.mod, language);
    if (!news.stopped) {
        // One line: the box stays low, and who speaks stands at its top whatever the text is.
        std::string text = script.mod->words.find(news.text, de ? "de" : "en", script.mod->head.default_language);
        std::ranges::replace(text, '\n', ' ');
        return std::format("Mod {}: {}", title, shortened(mods::with_units(text, units), kLongestText));
    }
    const StopWords stop = stop_words_of(script.state.stop.value_or(scripting::ScriptStop{}), language);
    return de ? std::format(
                    "Das Skript des Mods {} wurde {} angehalten: {}. Das Spiel geht ohne es weiter. Der Autor "
                    "findet die Stelle in der Logdatei des Programms.",
                    title, stop.when, stop.why)
              : std::format(
                    "The script of the mod {} was stopped {}: {}. The game goes on without it. The author finds "
                    "the place in the log file of the program.",
                    title, stop.when, stop.why);
}

// ---- a new game ----

Expected<NewModScripts, std::string> begin_mod_scripts(const Session& session, save::SaveFile& game, bool alone) {
    NewModScripts out;
    if (session.program_is_classic() || session.new_game_mods.scripted.empty()) {
        return out;
    }
    mods::GameScripts scripts = mods::scripts_of(session.new_game_mods.scripted, galaxy_seed(game));
    const auto all = [](const mods::GameScript&) { return true; };
    if (!alone) {
        for (std::size_t i = 0; i < kLanguages.size(); ++i) {
            const std::string titles = titles_of(scripts, kLanguages[i], all);
            out.told[i] =
                kLanguages[i] == Language::german
                    ? std::format(
                          "Skripte von Mods laufen bisher nur in einem Spiel mit einer Person. Dieses Spiel "
                          "beginnt ohne die Skripte von {}.",
                          titles)
                    : std::format(
                          "Scripts of mods run only in a game with one person so far. This game begins without "
                          "the scripts of {}.",
                          titles);
        }
        return out;
    }
    decline_unknown(session, scripts);
    auto state = save::to_turn_state(game, "new game");
    if (!state) {
        return Unexpected<std::string>{state.error().message};
    }
    const auto rules = new_game_rules(session);
    if (!rules) {
        return Unexpected<std::string>{"new game: no rule tables are open"};
    }
    const mods::GameScripts first = scripts;
    mods::ScriptsStep step = mods::run_scripts(scripts, *state, *rules, mode_of(session), true);
    if (!step.machine_fault.empty()) {
        OPENMOO2_LOG_ERROR("app", "the game begins without the scripts of its mods: {}", step.machine_fault);
        scripts = first;
        end_all(scripts, 1);
        step = {};
        for (std::size_t i = 0; i < scripts.size(); ++i) {
            if (scripts[i].end == mods::ScriptEnd::fault) {
                step.news.push_back({.script = i, .stopped = true});
            }
        }
    } else if (step.game_changed) {
        if (auto error = save::apply_turn_state(game, *state, "new game")) {
            return Unexpected<std::string>{error->message};
        }
    }
    for (const mods::ScriptNews& news : step.news) {
        out.reports.push_back(
            render::utf8_to_font_text(mod_script_report(scripts, news, session.language, units_of(session))));
    }
    out.journal = std::move(step.journal);
    out.scripts = std::make_shared<const mods::GameScripts>(std::move(scripts));
    return out;
}

// ---- the end of a turn ----

std::optional<ModScriptsTurn> mod_scripts_turn(Session& session, sim::TurnState& state, const sim::TurnRules& rules) {
    if (!session.mod_scripts || session.program_is_classic() || session.campaign) {
        return std::nullopt;
    }
    if (played_by_seats(session)) {  // #2803; a game that begins so has none
        OPENMOO2_LOG_DEBUG("app", "the scripts of mods wait: several people play this game");
        return std::nullopt;
    }
    if (mod_question_waits(session)) {  // end_turn() has asked already; no text runs without a yes, whoever calls
        return ModScriptsTurn{.refusal = mod_question_waits_text(session)};
    }
    mods::GameScripts scripts = *session.mod_scripts;
    if (std::ranges::none_of(scripts, &mods::GameScript::runs)) {
        return std::nullopt;
    }
    ModScriptsTurn out;
    out.step = mods::run_scripts(scripts, state, rules, mode_of(session));
    if (out.step.machine_fault.empty()) {
        session.script_misses = 0;
        out.after = std::make_shared<const mods::GameScripts>(std::move(scripts));
        return out;
    }
    OPENMOO2_LOG_ERROR("app", "the turn does not count, a script of a mod could not run here: {}",
                       out.step.machine_fault);
    const bool de = session.language == Language::german;
    if (++session.script_misses > 1) {
        session.script_misses = 0;
        auto without = std::make_shared<mods::GameScripts>(*session.mod_scripts);
        end_all(*without, sim::mission_turn(state));
        session.mod_scripts = std::move(without);
        out.refusal = de ? "dieser PC kann die Skripte der Mods nicht ausführen. Ab jetzt geht das Spiel ohne sie "
                           "weiter. Beende den Spielzug noch einmal."
                         : "this PC cannot run the scripts of the mods. From now on the game goes on without them. End "
                           "the turn once more.";
        return out;
    }
    out.refusal =
        de ? "dieser PC kann die Skripte der Mods gerade nicht ausführen. Schließe andere Programme und "
             "beende den Spielzug noch einmal. Hilft das nicht, geht das Spiel ohne sie weiter; willst du sie "
             "behalten, speichere jetzt und spiele an einem anderen PC weiter."
           : "this PC cannot run the scripts of the mods just now. Close other programs and end the turn "
             "again. If that does not help, the game goes on without them; to keep them, save now and play on "
             "with another PC.";
    return out;
}

void store_mod_scripts_turn(Session& session, ModScriptsTurn turn) {
    session.mod_scripts = std::move(turn.after);
    const std::int64_t stardate = session.save ? save::full_stardate(*session.save) : std::int64_t{0};
    for (const std::string& order : turn.step.journal) {
        std::ranges::move(save::journal_lines(stardate, order), std::back_inserter(session.journal));
    }
    for (const mods::ScriptNews& news : turn.step.news) {
        session.pending_reports.push_back(render::utf8_to_font_text(
            mod_script_report(*session.mod_scripts, news, session.language, units_of(session))));
    }
}

// ---- save and load ----

void write_mod_scripts(const Session& session, save::Sidecar& sidecar) {
    if (session.mod_scripts && !session.mod_scripts->empty()) {
        sidecar.mod_files = mods::script_files(*session.mod_scripts);
        sidecar.mod_scripts = mods::script_lines(*session.mod_scripts);
    }
}

LoadedModScripts take_mod_scripts(const Session& session, save::Sidecar& sidecar) {
    LoadedModScripts out;
    const auto files = std::exchange(sidecar.mod_files, {});
    const auto lines = std::exchange(sidecar.mod_scripts, {});
    if ((files.empty() && lines.empty()) || !session.rules) {
        return out;
    }
    mods::ReadScripts read = mods::read_scripts(files, lines, session.rules.base(), session.rules.limits());
    const auto ended = [](const mods::GameScript& s) { return s.ended_now; };
    if (std::ranges::any_of(read.scripts, ended)) {
        for (std::size_t i = 0; i < kLanguages.size(); ++i) {
            const std::string titles = titles_of(read.scripts, kLanguages[i], ended);
            out.told[i] =
                kLanguages[i] == Language::german
                    ? std::format(
                          "Die Skripte dieser Mods können nicht weiterlaufen: {}. Das Spiel wurde mit einer "
                          "anderen Version des Programms gespeichert, oder der Spielstand wurde geändert. Das "
                          "Spiel geht ohne sie weiter.",
                          titles)
                    : std::format(
                          "The scripts of these mods cannot go on: {}. The game was saved with another version "
                          "of the program, or the save was changed. The game goes on without them.",
                          titles);
        }
    }
    if (read.lost > 0) {
        OPENMOO2_LOG_WARN("app", "{} scripts of mods in the save cannot be read", read.lost);
        add(out.told, {"A script of a mod in this save cannot be read. The game goes on without it.",
                       "Ein Skript eines Mods in diesem Spielstand lässt sich nicht lesen. Das Spiel geht ohne es "
                       "weiter."});
    }
    if (!read.scripts.empty()) {
        out.scripts = std::make_shared<const mods::GameScripts>(std::move(read.scripts));
    }
    return out;
}

bool mod_question_waits(const Session& session) {
    return session.mod_scripts && std::ranges::any_of(*session.mod_scripts, [&session](const mods::GameScript& s) {
               return is_unknown(session, s);
           });
}

std::string mod_question_waits_text(const Session& session) {
    return session.language == Language::german
               ? "die Frage nach den Skripten der Mods dieses Spiels ist noch nicht beantwortet. Lade das Spiel noch "
                 "einmal und beantworte sie."
               : "the question about the scripts of the mods of this game is not answered yet. Load the game again and "
                 "answer it.";
}

std::unique_ptr<ui::Screen> behind_mod_question(Session& session, std::unique_ptr<ui::Screen> first) {
    if (!mod_question_waits(session)) {
        return first;
    }
    const auto unknown = [&session](const mods::GameScript& s) { return is_unknown(session, s); };
    std::vector<std::string> marks;
    for (const mods::GameScript& s : *session.mod_scripts) {
        if (unknown(s)) {
            marks.push_back(mods::script_mark(*s.mod));
        }
    }
    std::string text = mod_load_question(session, *session.mod_scripts);
    return script_question_screen(session, std::move(first), std::move(text), std::move(marks), [&session] {
        auto without = std::make_shared<mods::GameScripts>(*session.mod_scripts);
        decline_unknown(session, *without);
        session.mod_scripts = std::move(without);
    });
}

}  // namespace openmoo2::app
