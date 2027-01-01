// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The question before a script, its turn and its end (campaign_script.hpp).
#include "campaign_script.hpp"

#include <algorithm>
#include <format>
#include <utility>
#include <vector>

#include "campaign_boxes.hpp"
#include "campaign_start.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kMostRemembered = 40;
constexpr std::size_t kMarkLetters = 32;  // of the 64 of a SHA-256: nobody finds a second text for them

std::string_view short_mark(std::string_view mark) {
    return mark.substr(0, kMarkLetters);
}

std::vector<std::string_view> marks_in(std::string_view text) {
    std::vector<std::string_view> out;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find(' '), text.size());
        if (end > 0) {
            out.push_back(text.substr(0, end));
        }
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return out;
}

campaign::ScriptedMap map_of(const Session& session, const CampaignGame& game) {
    return {.package = *game.package,
            .station = game.station(),
            .mission = game.mission,
            .level = game.run.level,
            .mode = session.program_is_classic() ? GameMode::classic : GameMode::remake};
}

// Black, with the question over it; a yes puts the waiting screen in its place. `ask` opens the question and tells
// what comes after its answer.
class ScriptQuestionScreen final : public ui::Screen {
public:
    // Goes on with the waiting screen.
    using GoOn = std::function<ui::Transition()>;
    using Ask = std::function<Expected<ui::Transition, std::string>(GoOn go_on)>;
    ScriptQuestionScreen(Session& session, std::unique_ptr<ui::Screen> first, Ask ask)
        : session_(session), first_(std::move(first)), ask_(std::move(ask)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "campaign-script"; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    ui::Transition tick() override {
        if (yes_) {
            return ui::Transition::replace(std::move(first_));
        }
        if (std::exchange(asked_, true)) {
            return ui::Transition::stay();
        }
        auto question = ask_([this] {
            yes_ = true;
            return ui::Transition::stay();
        });
        return question ? std::move(*question) : stop_campaign_with(session_, question.error());
    }
    // The question has the colours of the picture under it; as the first screen of the program there is none yet.
    void draw(ui::Surface& surface) override {
        if (!colours_ && session_.assets) {
            const auto art = ui::load_confirm_box_art(*session_.assets);
            colours_ = art ? (*art)->palette : std::nullopt;
        }
        if (colours_) {
            surface.apply(*colours_);
            formats::Vga6Palette black = surface.palette();
            black[0] = {};  // the art has a mark there, not a colour
            surface.set_palette(black);
        }
        surface.fill(0);
    }

private:
    Session& session_;
    std::unique_ptr<ui::Screen> first_;
    Ask ask_;
    std::optional<formats::PalettePart> colours_{};
    bool asked_ = false;
    bool yes_ = false;
};

}  // namespace

// ---- the player's yes ----

bool script_mark_allowed(const Session& session, std::string_view mark) {
    const std::string_view known = short_mark(mark);
    return known.empty() || session.scripts_allowed.contains(std::string{known}) ||
           std::ranges::count(marks_in(session.options.allowed_scripts), known) != 0;
}

bool script_allowed(const Session& session, const campaign::Package& package) {
    return script_mark_allowed(session, campaign::script_mark(package));
}

std::string with_allowed_script(std::string_view remembered, std::string_view mark) {
    std::vector<std::string_view> marks = marks_in(remembered);
    std::erase(marks, mark);
    marks.push_back(mark);
    std::string out;
    for (std::size_t i = marks.size() - std::min(marks.size(), kMostRemembered); i < marks.size(); ++i) {
        out += out.empty() ? "" : " ";
        out += marks[i];
    }
    return out;
}

void allow_script_mark(Session& session, std::string_view mark, bool remember) {
    const std::string known{short_mark(mark)};
    if (known.empty()) {
        return;
    }
    session.scripts_allowed.insert(known);
    OPENMOO2_LOG_INFO("app", "the script {} may run", known);
    if (remember) {
        session.options.allowed_scripts = with_allowed_script(session.options.allowed_scripts, known);
        if (session.remember_options) {
            session.remember_options(session.options);
        }
    }
}

void allow_script(Session& session, const campaign::Package& package, bool remember) {
    allow_script_mark(session, campaign::script_mark(package), remember);
}

Expected<ui::Transition, std::string> ask_for_marks(Session& session, const std::string& text,
                                                    std::vector<std::string> marks,
                                                    std::function<ui::Transition(bool yes)> then) {
    auto art = session.assets ? ui::load_confirm_box_art(*session.assets)
                              : Unexpected<std::string>{std::string{"no data is open"}};
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    auto fonts = session.assets->fonts();
    if (!fonts) {
        return Unexpected<std::string>{fonts.error()};
    }
    auto question = std::make_unique<ui::ConfirmBoxScreen>(*art, *fonts, render::utf8_to_font_text(text), nullptr,
                                                           ui::box_text_base(ui::kQuestionKindBase, 0));
    question->set_beside_game();
    question->set_follow_up([&session, marks = std::move(marks), then = std::move(then)](bool yes) {
        OPENMOO2_LOG_INFO("app", "{} scripts: the player says {}", marks.size(), yes ? "yes" : "no");
        for (const std::string& mark : marks) {
            if (yes) {
                allow_script_mark(session, mark, true);
            }
        }
        return then(yes);
    });
    return ui::Transition::push(std::move(question));
}

Expected<ui::Transition, std::string> ask_for_script(Session& session, const campaign::Package& package,
                                                     std::function<ui::Transition(bool yes)> then) {
    const std::string text =
        campaign_words(session,
                       "This campaign contains a script, a small program its author has written. It can change this "
                       "game and nothing else: it reaches no files, no network and no other program. Do you want to "
                       "play with it?",
                       "Diese Kampagne enthält ein Skript, ein kleines Programm ihres Autors. Es kann dieses Spiel "
                       "verändern und sonst nichts: Es kommt an keine Dateien, kein Netzwerk und kein anderes "
                       "Programm. Möchtest du damit spielen?");
    return ask_for_marks(session, text, {campaign::script_mark(package)}, std::move(then));
}

std::unique_ptr<ui::Screen> script_question_screen(Session& session, std::unique_ptr<ui::Screen> first,
                                                   std::string text, std::vector<std::string> marks,
                                                   std::function<void()> without) {
    return std::make_unique<ScriptQuestionScreen>(
        session, std::move(first),
        [&session, text = std::move(text), marks = std::move(marks),
         without = std::move(without)](const ScriptQuestionScreen::GoOn& go_on) {
            return ask_for_marks(session, text, marks, [go_on, without](bool yes) {
                if (!yes) {
                    without();
                }
                return go_on();
            });
        });
}

std::unique_ptr<ui::Screen> behind_script_question(Session& session, std::unique_ptr<ui::Screen> first) {
    if (!session.campaign || !session.campaign->script.runs() || script_allowed(session, *session.campaign->package)) {
        return first;
    }
    return std::make_unique<ScriptQuestionScreen>(
        session, std::move(first), [&session](const ScriptQuestionScreen::GoOn& go_on) {
            return ask_for_script(session, *session.campaign->package,
                                  [&session, go_on](bool yes) { return yes ? go_on() : leave_campaign(session); });
        });
}

// ---- one turn ----

std::unique_ptr<ScriptedTurn> ScriptedTurn::of(const Session& session) {
    if (!session.campaign || !session.campaign->script.runs() || session.campaign->map_ended()) {
        return nullptr;
    }
    return std::unique_ptr<ScriptedTurn>{new ScriptedTurn(session)};  // NOLINT(*-owning-memory): private constructor
}

ScriptedTurn::ScriptedTurn(const Session& session)
    : after_(std::make_shared<CampaignGame>(*session.campaign)),
      script_(script_allowed(session, *after_->package)
                  ? std::make_unique<campaign::MapScript>(map_of(session, *after_), after_->state, after_->script)
                  : nullptr) {}

void ScriptedTurn::listen(sim::TurnHooks& hooks) {
    if (!script_) {
        return;
    }
    hooks.battle_begins = [this](const sim::TurnState& state, const sim::BattleFight& fight) {
        script_->battle_begins(state, fight);
    };
    hooks.battle_fought = [this](const sim::TurnState& state, const sim::BattleFight& fight, int rounds) {
        script_->battle_fought(state, fight, rounds);
    };
}

sim::MissionStep ScriptedTurn::end(sim::TurnState& state, sim::UsualEnd usual, const sim::TurnRules& rules) {
    return script_ ? script_->end_turn(state, usual, &rules) : sim::MissionStep{};
}

std::string ScriptedTurn::refusal(Session& session) const {
    if (!script_) {
        return campaign_words(session, "you have not allowed the script of this campaign yet. Load the game again.",
                              "Du hast das Skript dieser Kampagne noch nicht erlaubt. Lade das Spiel noch einmal.");
    }
    if (script_->machine_fault().empty()) {
        session.script_misses = 0;
        return {};
    }
    OPENMOO2_LOG_ERROR("app", "the turn does not count, its script could not run here: {}", script_->machine_fault());
    if (++session.script_misses > 1) {
        session.script_misses = 0;
        auto without = std::make_shared<CampaignGame>(*session.campaign);
        without->script.end = campaign::ScriptEnd::fault;
        without->script.state.stop = scripting::ScriptStop{
            .fault = scripting::Fault::machine, .event = scripting::Event::turn_end, .turn = after_->script.state.turn};
        session.campaign = std::move(without);
        return campaign_words(session,
                              "this PC cannot run the script of the campaign. From now on the game goes on without it; "
                              "parts of the story may be missing, and the map can be won like a normal game, too. End "
                              "the turn once more.",
                              "Dieser PC kann das Skript der Kampagne nicht ausführen. Ab jetzt geht das Spiel ohne es "
                              "weiter; Teile der Geschichte können fehlen, und die Karte lässt sich auch wie ein "
                              "normales Spiel gewinnen. Beende den Spielzug noch einmal.");
    }
    return campaign_words(session,
                          "this PC cannot run the script of the campaign just now. Close other programs and end the "
                          "turn again. If that does not help, the game goes on without the script; to keep it, save "
                          "now and play on with another PC.",
                          "Dieser PC kann das Skript der Kampagne gerade nicht ausführen. Schließe andere Programme "
                          "und beende den Spielzug noch einmal. Hilft das nicht, geht das Spiel ohne das Skript "
                          "weiter; willst du es behalten, speichere jetzt und spiele an einem anderen PC weiter.");
}

// ---- what is told ----

StopWords stop_words_of(const scripting::ScriptStop& stop, Language language) {
    const bool de = language == Language::german;
    std::string when;
    switch (stop.event) {
        case scripting::Event::page:  // no stop has it: a window is no moment of the game
        case scripting::Event::panel:
        case scripting::Event::press:
        case scripting::Event::my_turn:
        case scripting::Event::turn_start:
            when = de ? "am Beginn von Spielzug {}" : "at the start of turn {}";
            break;
        case scripting::Event::turn_end:
            when = de ? "am Ende von Spielzug {}" : "at the end of turn {}";
            break;
        case scripting::Event::battle_start:
        case scripting::Event::battle_round:
            when = de ? "bei einem Kampf in Spielzug {}" : "at a battle in turn {}";
            break;
        case scripting::Event::goal_reached:
            when = de ? "beim Erreichen eines Ziels in Spielzug {}" : "when a goal was reached in turn {}";
            break;
        case scripting::Event::answered:
            when =
                de ? "nach der Antwort auf seine Frage in Spielzug {}" : "after the answer to its question in turn {}";
            break;
        case scripting::Event::colony_founded:
        case scripting::Event::colony_lost:
        case scripting::Event::technology_known:
        case scripting::Event::battle_fought:
            when = de ? "nach einem Ereignis in Spielzug {}" : "after something that happened in turn {}";
            break;
    }
    when = std::vformat(when, std::make_format_args(stop.turn));
    std::string_view why;
    switch (stop.fault) {
        case scripting::Fault::instructions:
            why = de ? "Es hat zu viel gerechnet" : "it did too much work";
            break;
        case scripting::Fault::memory:
            why = de ? "Es hat zu viel Speicher gebraucht" : "it used too much memory";
            break;
        case scripting::Fault::machine:
            why = de ? "Dieser PC kann es nicht ausführen" : "this PC cannot run it";
            break;
        default:
            why = de ? "Es enthält einen Fehler" : "there is a mistake in it";
            break;
    }
    return {.when = std::move(when), .why = std::string{why}};
}

std::string script_stopped_text(const Session& session, const campaign::ScriptRun& script) {
    const bool de = session.language == Language::german;
    const auto [when, why] = stop_words_of(script.state.stop.value_or(scripting::ScriptStop{}), session.language);
    return de ? std::format(
                    "Das Skript dieser Kampagne wurde {} angehalten: {}. Das Spiel geht ohne es weiter. Teile der "
                    "Geschichte können fehlen; die Karte lässt sich jetzt auch wie ein normales Spiel gewinnen. "
                    "Der Autor findet die Stelle in der Logdatei des Programms.",
                    when, why)
              : std::format(
                    "The script of this campaign was stopped {}: {}. The game goes on without it. Parts of the "
                    "story may be missing; the map can now be won like a normal game, too. The author finds "
                    "the place in the log file of the program.",
                    when, why);
}

std::array<std::string, 2> script_left_out_text() {
    return {
        "The script of this campaign cannot go on: the game was saved with another version of the program, or the save "
        "was changed. The game goes on without it. Parts of the story may be missing; the map can now be won like a "
        "normal game, too.",
        "Das Skript dieser Kampagne kann nicht weiterlaufen: Das Spiel wurde mit einer anderen Version des Programms "
        "gespeichert, oder der Spielstand wurde geändert. Das Spiel geht ohne es weiter. Teile der Geschichte können "
        "fehlen; die Karte lässt sich jetzt auch wie ein normales Spiel gewinnen."};
}

}  // namespace openmoo2::app
