// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's tour for new players: its steps and when each counts as done.
#include "openmoo2/core/tutorial.hpp"

#include "openmoo2/core/log.hpp"

namespace openmoo2 {
namespace {

// The steps with their English and German text and, per screen, what is marked.
using P = TutorialPlace;
using S = TutorialStep;

constexpr std::array<TutorialEntry, kTutorialSteps> kSteps{{
    {S::start,
     "Welcome. Start a new game. A small galaxy and an easy level are a good choice for the first one.",
     "Willkommen. Beginne ein neues Spiel. Für das erste eignen sich eine kleine Galaxie und eine leichte Stufe.",
     {{{"main-menu", P::new_game}}}},
    {S::look,
     "This is the galaxy. Your home star is marked. Click it to see its planets, then close the box.",
     "Das ist die Galaxie. Dein Heimatstern ist markiert. Klicke ihn an, um seine Planeten zu sehen, und schließe "
     "das Fenster wieder.",
     {{{"galaxy-map", P::home_star}}}},
    {S::research,
     "Your scientists need a goal. Click the glowing research figure and choose a project.",
     "Deine Wissenschaft braucht ein Ziel. Klicke die leuchtende Forschungsanzeige an und wähle ein Projekt.",
     {{{"galaxy-map", P::research}}}},
    {S::build,
     "Open your colonies and click a colony's name. There press the glowing button and choose what to build.",
     "Öffne deine Kolonien und klicke den Namen einer Kolonie an. Drücke dort den leuchtenden Knopf und wähle, was "
     "gebaut wird.",
     {{{"galaxy-map", P::colonies_entry}, {"colonies-list", P::colony_names}, {"colony", P::colony_item}}}},
    {S::colonists,
     "Colonists farm, work or research. On a colony, click a colonist and then the row of another job.",
     "Kolonisten sorgen für Nahrung, Industrie oder Forschung. Klicke in der Kolonie einen an und dann die Zeile einer "
     "anderen Arbeit.",
     {{{"galaxy-map", P::colonies_entry}, {"colonies-list", P::colony_names}, {"colony", P::colonists}}}},
    {S::scout,
     "Explore. On the map, click one of your fleets, then a star nearby. A star out of range is refused.",
     "Erkunde. Klicke auf der Karte eine deiner Flotten an, dann einen Stern in der Nähe. Zu weite Sterne werden "
     "abgelehnt.",
     {{{"galaxy-map", P::own_fleet}, {"fleet-panel", P::none}}}},
    {S::settle,
     "Found a second colony: send a colony ship to a star with a free planet and confirm. This may take some turns.",
     "Gründe eine zweite Kolonie: Schicke ein Kolonieschiff zu einem Stern mit freiem Planeten und bestätige. Das kann "
     "einige Spielzüge dauern.",
     {{{"galaxy-map", P::colony_fleet}, {"fleet-panel", P::none}}}},
    {S::turn,
     "When all orders are given, end the turn with the glowing button. Then production and ships move on.",
     "Sind alle Befehle erteilt, beende den Spielzug mit dem leuchtenden Knopf. Dann gehen Bau und Flüge weiter.",
     {{{"galaxy-map", P::turn_button}}}},
    {S::talk,
     "You have met another empire. Open this screen and ask for an audience.",
     "Du bist einem anderen Reich begegnet. Öffne diesen Schirm und bitte um eine Audienz.",
     {{{"galaxy-map", P::races_entry},
       {"races", P::none,
        "Press the first of the four buttons at the lower right, then click the picture of an empire. The audience "
        "begins.",
        "Drücke den ersten der vier Knöpfe unten rechts und klicke dann das Bild eines Reiches an. Die Audienz "
        "beginnt."}}}},
    {S::end,
     "That was the tour. {help} lists the keys, and a right click explains most things. Have a good game.",
     "Das war der Rundgang. {help} zeigt die Tasten, und ein Rechtsklick erklärt das meiste. Viel Freude beim Spielen.",
     {{{"galaxy-map", P::none}}}},
}};

}  // namespace

std::span<const TutorialEntry, kTutorialSteps> tutorial_steps() noexcept {
    return kSteps;
}

void TutorialRun::go_to(int step) noexcept {
    index_ = step >= 0 && static_cast<std::size_t>(step) < kTutorialSteps ? static_cast<std::size_t>(step) : 0;
    start_.reset();
    seen_ = false;
    OPENMOO2_LOG_DEBUG("core", "tutorial at step {}", index_);
}

std::optional<TutorialPlace> TutorialRun::place_on(std::string_view screen) const noexcept {
    for (const TutorialScreen& s : entry().screens) {
        if (!s.screen.empty() && s.screen == screen) {
            return s.place;
        }
    }
    return std::nullopt;
}

std::string_view TutorialRun::text_on(std::string_view screen, bool german) const noexcept {
    for (const TutorialScreen& s : entry().screens) {
        if (s.screen == screen && !s.english.empty()) {
            return german ? s.german : s.english;
        }
    }
    return german ? entry().german : entry().english;
}

bool TutorialRun::skip() noexcept {
    if (last()) {
        return false;
    }
    go_to(static_cast<int>(index_) + 1);
    return true;
}

bool TutorialRun::observe(std::string_view screen, const TutorialFacts& facts) noexcept {
    const std::size_t before = index_;
    while (!last()) {
        // An older game or another human at the same computer: measure from here.
        if (start_ && facts.in_game && (facts.stardate < start_->stardate || facts.viewer != start_->viewer)) {
            start_.reset();
            seen_ = false;
        }
        if (!start_ && facts.in_game) {
            start_ = facts;
        }
        const TutorialStep step = entry().step;
        seen_ = seen_ || (step == S::look && screen == "star-system-popup") ||
                (step == S::research && (screen == "research-box" || screen == "research-advisor")) ||
                (step == S::build && screen == "build") || (step == S::talk && screen == "audience");
        if (!done(screen, facts)) {
            break;
        }
        (void)skip();
    }
    return index_ != before;
}

bool TutorialRun::done(std::string_view screen, const TutorialFacts& facts) const noexcept {
    if (entry().step == S::start) {
        return facts.in_game && screen == "galaxy-map";
    }
    if (!start_ || !facts.in_game) {
        return false;
    }
    const TutorialFacts& was = *start_;
    switch (entry().step) {
        case S::look:
            return seen_;
        case S::research:
            return facts.research_chosen && screen != "research-box" && screen != "research-advisor" &&
                   (seen_ || !was.research_chosen);
        case S::build:
            return facts.first_items != was.first_items || (seen_ && screen != "build" && facts.any_item);
        case S::colonists: {
            const auto total = [](const std::array<int, 3>& j) { return j[0] + j[1] + j[2]; };
            return total(facts.jobs) == total(was.jobs) && facts.jobs != was.jobs;
        }
        case S::scout:
            return facts.fleets_under_way > was.fleets_under_way;
        case S::settle:
            return facts.colonies > was.colonies;
        case S::turn:
            return facts.stardate > was.stardate;
        case S::talk:
            // With nobody to talk to the step goes by itself.
            return !facts.knows_empire || (seen_ && screen != "audience");
        case S::start:
        case S::end:
            break;
    }
    return false;
}

}  // namespace openmoo2
