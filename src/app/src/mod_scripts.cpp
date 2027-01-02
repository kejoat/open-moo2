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
#include "openmoo2/core/key_texts.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/titled_box.hpp"
#include "openmoo2/ui/units.hpp"

namespace openmoo2::app {
namespace {

static_assert(mods::kMostScriptFiles <= save::kRemakeMaxCampaign, "a save has no room for the scripts of its mods");

constexpr std::size_t kLongestText = mods::kLongestMessage;  // letters, so that its box fits the screen
// Of a question and an answer: with ordinary letters the box has one page.
constexpr std::size_t kLongestQuestion = mods::kLongestQuestion, kLongestAnswer = mods::kLongestAnswer;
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

// A text of the mod as one line: the box stays low, and who speaks stands at its top whatever the text is.
std::string one_line(const mods::Mod& mod, const std::string& key, Language language, const mods::Units& units,
                     std::size_t longest) {
    std::string text = mod.words.find(key, language == Language::german ? "de" : "en", mod.head.default_language);
    std::ranges::replace(text, '\n', ' ');
    return shortened(mods::with_units(text, units), longest);
}

// Whether the scripts of this game run at the end of a turn (mod_scripts_turn).
bool scripts_run(const Session& session) {
    return session.mod_scripts && session.save && !session.program_is_classic() && !session.campaign &&
           !played_by_seats(session) && !mod_question_waits(session);
}

// The script whose question is the first that the person at the computer has to answer.
const mods::GameScript* asking_script(const Session& session) {
    if (!scripts_run(session) || session.turn) {
        return nullptr;
    }
    const auto asks = [&session](const mods::GameScript& s) {
        const mods::AskedQuestion* q = s.open_question();
        return q != nullptr && q->empire == session.viewer;
    };
    const auto it = std::ranges::find_if(*session.mod_scripts, asks);
    return it == session.mod_scripts->end() ? nullptr : &*it;
}

void note_answer(Session& session, std::size_t script, std::uint8_t answer) {
    auto after = std::make_shared<mods::GameScripts>(*session.mod_scripts);
    (*after)[script].asked->given = answer;
    session.mod_scripts = std::move(after);
}

}  // namespace

// ---- words ----

std::string quoted_mod_title(const mods::Mod& mod, Language language) {
    return title_of(mod, language);
}

std::string whole_mod_title(const mods::Mod& mod, Language language) {
    constexpr std::size_t kWhole = 60;  // as many letters as the file of a mod may give its title
    return title_of(mod, language, kWhole);
}

namespace {
// What the script can do besides, as it stands in both questions: "and show you pages ". `to_you`: one mod, one player.
std::string_view also(bool german, bool pages, bool orders, bool to_you) {
    if (orders) {  // the question at a load has the least room
        return german ? (to_you ? "und dir Seiten zeigen, mit deiner Erlaubnis auch Befehle geben, "
                                : "und Seiten zeigen, auf Wunsch Befehle geben ")
                      : (to_you ? "and show you pages, with your leave also give orders, "
                                : "and show pages, give orders if you allow it, ");
    }
    if (!pages) {
        return {};
    }
    return german ? (to_you ? "und dir Seiten zeigen " : "und Seiten zeigen ")
                  : (to_you ? "and show you pages " : "and show pages ");
}
}  // namespace

std::string mod_script_question(const Session& session, const std::string& title, bool pages, bool orders) {
    const std::string name = quoted_title(title, kLongestName);
    if (session.language == Language::german) {
        return std::format(
            "Der Mod {} hat ein Skript, ein kleines Programm seines Autors. Es kann dein Spiel ändern {}und sonst "
            "nichts: keine Dateien, kein Netzwerk, kein anderes Programm. Einschalten?",
            name, also(true, pages, orders, true));
    }
    return std::format(
        "The mod {} has a script, a small program by its author. It can change your game {}and nothing else: no files, "
        "no network, no other program. Switch it on?",
        name, also(false, pages, orders, true));
}

std::string mod_load_question(const Session& session, const mods::GameScripts& scripts) {
    const std::string titles = titles_of(
        scripts, session.language, [&session](const mods::GameScript& s) { return is_unknown(session, s); },
        1);  // the box with YES and NO has little room
    const bool pages = std::ranges::any_of(
        scripts, [&session](const mods::GameScript& s) { return is_unknown(session, s) && !s.mod->window.empty(); });
    const bool orders = std::ranges::any_of(
        scripts, [&session](const mods::GameScript& s) { return is_unknown(session, s) && s.mod->wants_orders(); });
    return session.language == Language::german
               ? std::format(
                     "Dieses Spiel hat neue Skripte von Mods: {}. Sie können ein Spiel ändern {}und "
                     "sonst nichts: keine Dateien, kein Netzwerk, kein anderes Programm. Von jetzt an erlauben? "
                     "Bei NO geht es ohne sie weiter.",
                     titles, also(true, pages, orders, false))
               : std::format(
                     "This game has scripts of mods that are new here: {}. They can change a game {}and nothing "
                     "else: no files, no network, no other program. Allow them from now on? With NO this game "
                     "goes on without them.",
                     titles, also(false, pages, orders, false));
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
        return std::format("Mod {}: {}", title, one_line(*script.mod, news.text, language, units, kLongestText));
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

// ---- a question to the player ----

bool mod_asks(const Session& session) noexcept {
    return asking_script(session) != nullptr;
}

std::vector<sim::ModQuestion> mod_questions(const Session& session) {
    std::vector<sim::ModQuestion> out;
    if (!scripts_run(session)) {
        return out;
    }
    for (std::size_t i = 0; i < session.mod_scripts->size(); ++i) {
        const mods::GameScript& s = (*session.mod_scripts)[i];
        if (s.runs() && s.asked) {
            out.push_back({.script = static_cast<std::uint8_t>(i),
                           .empire = s.asked->empire,
                           .answers = static_cast<std::uint8_t>(s.asked->answers.size()),
                           .turn = static_cast<std::uint32_t>(s.asked->turn),
                           .given = s.asked->given});
        }
    }
    return out;
}

sim::CommandResult give_mod_answer(Session& session, const sim::Command& command) {
    const std::string text = sim::to_text(command);
    const auto rules = play_rules(session);
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state || !rules) {
        const std::string why = state ? "no rule tables are loaded" : state.error().message;
        OPENMOO2_LOG_WARN("app", "command '{}' not applied: {}", text, why);
        return {.refusal = sim::CommandRefusal::unsupported, .message = why};
    }
    state->mod_questions = mod_questions(session);
    sim::CommandResult result = sim::apply_command(*state, *rules, command);
    if (!result.ok()) {
        OPENMOO2_LOG_WARN("app", "command '{}' refused ({}): {}", text, sim::to_string(result.refusal), result.message);
        return result;
    }
    const auto& answer = std::get<sim::AnswerMod>(command.order);
    note_answer(session, answer.script, answer.answer);
    std::ranges::move(save::journal_lines(state->stardate, text), std::back_inserter(session.journal));
    session.undo.ordered(command, false);
    session.replay.catch_up(session);
    session.replay.ordered(session, command);
    OPENMOO2_LOG_INFO("app", "command '{}' applied: {}", text, result.message);
    return result;
}

std::optional<ModQuestionText> mod_question_text(const Session& session) {
    const mods::GameScript* script = asking_script(session);
    if (script == nullptr) {
        return std::nullopt;
    }
    const mods::Units units = units_of(session);
    const bool de = session.language == Language::german;
    const mods::AskedQuestion& q = *script->asked;
    ModQuestionText out{.title = "Mod " + title_of(*script->mod, session.language),
                        .text = one_line(*script->mod, q.text, session.language, units, kLongestQuestion),
                        .closed = q.closed};
    for (const std::string& key : q.answers) {
        out.answers.push_back(one_line(*script->mod, key, session.language, units, kLongestAnswer));
    }
    // The program's own words, also with one answer: closing binds as an answer does, whatever the mod says about it.
    out.closing = de ? std::format("(Schließt du dieses Fenster, zählt Antwort {}.)", q.closed + 1)
                     : std::format("(If you close this box, answer {} counts.)", q.closed + 1);
    const std::string key = key_of_action("mod_pages", session.keys, session.language, KeyForm::brief);
    if (session.comforts.screen_keys && !key.empty()) {
        out.way_out = de ? std::format("(Dieses Skript beenden: {} auf der Karte.)", key)
                         : std::format("(To end this script: {} on the map.)", key);
    }
    return out;
}

ui::Transition mod_question_box(Session& session) {
    const auto asks = mod_question_text(session);
    if (!asks) {
        return ui::Transition::stay();
    }
    const auto script = static_cast<std::size_t>(asking_script(session) - session.mod_scripts->data());
    const auto answer = [&session, script, turn = session.mod_scripts->at(script).asked->turn](std::size_t option) {
        const sim::Command command{.player = session.viewer,
                                   .order = sim::AnswerMod{.script = static_cast<std::uint8_t>(script),
                                                           .answer = static_cast<std::uint8_t>(option),
                                                           .turn = static_cast<std::uint32_t>(turn)}};
        const mods::AskedQuestion* const open = session.mod_scripts && script < session.mod_scripts->size()
                                                    ? session.mod_scripts->at(script).open_question()
                                                    : nullptr;
        const bool there = open != nullptr && open->turn == turn;
        if (!issue_command(session, command).ok() && there) {
            // Nothing may ask for ever, but another question than that of this box stays. The log has the reason.
            note_answer(session, script, session.mod_scripts->at(script).asked->closed);
        }
        return ui::Transition::pop();
    };
    auto art = session.assets ? ui::load_notice_box_art(*session.assets)
                              : Unexpected<std::string>{std::string{"no data folder is open"}};
    auto fonts = session.assets ? session.assets->fonts() : Unexpected<std::string>{std::string{"no fonts"}};
    if (!fonts) {
        OPENMOO2_LOG_WARN("app", "the question of a mod cannot be shown, the answer for a closed box counts: {}",
                          fonts.error());
        (void)answer(asks->closed);
        return ui::Transition::stay();
    }
    OPENMOO2_LOG_INFO("app", "question of the mod {} shown: {} answers",
                      log::untrusted(session.mod_scripts->at(script).mod->head.id), asks->answers.size());
    const auto words = [](std::string_view text) { return render::utf8_to_font_text(text); };
    const bool de = session.language == Language::german;
    std::vector<ui::ChoiceOption> options;
    for (const std::string& text : asks->answers) {
        options.push_back({.text = words(text)});
    }
    std::string note = words(asks->closing);
    if (const std::string way_out = words(asks->way_out); !way_out.empty()) {
        render::TextStyle style;
        style.font = ui::kNoticeFont;
        style.outline_style = 0;
        if (render::text_width(**fonts, style, way_out) <= ui::kNoticeTextWidth) {  // one line or nothing
            note += "\n" + way_out;
        }
    }
    constexpr std::int32_t kAir = 7;  // the title is as far from the question as the other parts from each other
    return ui::Transition::push(std::make_unique<ui::ChoiceBoxScreen>(
        art ? *art : ui::plain_notice_box_art(), *fonts,
        ui::ChoiceBoxScreen::Words{
            .title = ui::fitting_box_title(
                **fonts, words("Mod " + whole_mod_title(*session.mod_scripts->at(script).mod, session.language))),
            .text = words(asks->text),
            .back = words(de ? "Zurück" : "Back"),
            .next = words(de ? "Weiter" : "Next"),
            .note = std::move(note),
            .air = kAir},
        std::move(options),
        ui::ChoiceBoxScreen::Hooks{.choose = answer,
                                   .leave = [answer, closed = asks->closed] { return answer(closed); },
                                   .leave_answers = true}));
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
