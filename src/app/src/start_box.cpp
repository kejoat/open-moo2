// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The box of a start that failed or of an error that ended the program: when and with which words (start_box.hpp).
#include "openmoo2/app/start_box.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::app {

bool start_box_wanted(std::span<const std::string_view> args, const Options* options, std::string_view video_driver,
                      bool output_unseen) {
    if (!output_unseen ||
        std::ranges::any_of(args, [](std::string_view arg) { return arg.starts_with("--headless"); })) {
        return false;
    }
    Options known = options != nullptr ? *options : Options{};
    if (known.video_driver.empty()) {
        known.video_driver = video_driver;
    }
    return !run_by_machine(known);
}

namespace {

// The first line: what happened.
std::string_view what_happened(StartFault fault, bool de) {
    if (fault == StartFault::running) {
        return de ? "OpenMOO2 musste wegen eines Fehlers beendet werden." : "OpenMOO2 had to stop because of an error.";
    }
    return de ? "OpenMOO2 kann nicht starten." : "OpenMOO2 cannot start.";
}

// `load`: there is a saved game to go on with, as far as the program knows. What to send along with a report is named
// in the box below; never all files of the folder: a .dmp holds parts of the memory (#1400).
std::string what_to_do(StartFault fault, bool load, bool report, bool logs, bool de) {
    switch (fault) {
        case StartFault::options:
            return de ? "Starte OpenMOO2 ohne Zusätze oder berichtige sie in der Verknüpfung. Einen Spielstand lädst "
                        "du im Spiel, im Hauptmenü."
                      : "Start OpenMOO2 without any options, or correct them in the shortcut. A saved game is loaded "
                        "in the game itself, from the main menu.";
        case StartFault::running: {
            const std::string_view again = load ? (de ? "Starte OpenMOO2 neu und lade deinen letzten Spielstand."
                                                      : "Start OpenMOO2 again and load your last saved game.")
                                                : (de ? "Starte OpenMOO2 neu." : "Start OpenMOO2 again.");
            const std::string_view send =
                report ? (de ? " und schicke die Datei mit dem Bericht mit" : " and send the file with the report")
                : logs ? (de ? " und schicke die Logdateien (.log) aus dem Ordner unten mit"
                             : " and send the log files (.log) of the folder below")
                       : "";
            return de ? std::format("{} Kommt der Fehler wieder, dann melde ihn bitte{}.", again, send)
                      : std::format("{} If the error comes back, please report it{}.", again, send);
        }
        case StartFault::start:
            break;
    }
    return de ? "Versuche es noch einmal. Hilft das nicht, installiere OpenMOO2 neu, in denselben Ordner."
              : "Try it once more. If that does not help, install OpenMOO2 again, into the same folder.";
}

// The game that ran, two sentences at most; empty = there was none.
std::string your_game(const AfterError& game, bool de) {
    const std::string file = content::to_utf8(game.file.filename());
    switch (game.game) {
        case AfterError::Game::saved:
            return de ? std::format("Deine Partie wurde vorher gespeichert, in der Datei {}. Die Ladeliste zeigt sie.",
                                    file)
                      : std::format("Your game was saved first, in the file {}. The load list shows it.", file);
        case AfterError::Game::unchanged:
            return de ? std::format("Du hattest seit dem Laden nichts gespielt: {} ist dein letzter Stand.", file)
                      : std::format("You had played nothing since loading: {} is where you were.", file);
        case AfterError::Game::lost:
            return de ? "Deine Partie konnte dabei nicht gespeichert werden. Ältere Spielstände sind unverändert."
                      : "Your game could not be saved. Older saved games are unchanged.";
        case AfterError::Game::never:
            return de ? "Deine Kampagne erlaubt kein Speichern. Die Karte ist deshalb verloren."
                      : "Your campaign allows no saving, so the map is lost.";
        case AfterError::Game::none:
            break;
    }
    return {};
}

}  // namespace

StartBox start_box(StartFault fault, std::string_view reason, const std::filesystem::path& logs, Language language,
                   const AfterError& game, const std::filesystem::path& report) {
    constexpr std::size_t kMostLetters = 800;  // a box of the system does not scroll
    const bool de = language == Language::german;
    StartBox box{.title = "OpenMOO2", .text = std::string{what_happened(fault, de)}};
    if (const std::string text = your_game(game, de); fault == StartFault::running && !text.empty()) {
        box.text += std::format("\n\n{}", text);
    }
    if (!reason.empty()) {
        const std::string words = log::untrusted(reason, kMostLetters);
        box.text += std::format("\n\n{}\n{}", de ? "Der Grund:" : "The reason:", words);
    }
    box.text +=
        std::format("\n\n{}\n{}", de ? "Was du tun kannst:" : "What you can do:",
                    what_to_do(fault, game.game != AfterError::Game::lost && game.game != AfterError::Game::never,
                               !report.empty(), !logs.empty(), de));
    if (!report.empty()) {
        box.text +=
            std::format("\n\n{}\n{}",
                        de ? "Der Bericht über den Fehler:" : "The report about the error:", content::to_utf8(report));
    }
    if (!logs.empty()) {
        box.text +=
            std::format("\n\n{}\n{}",
                        de ? "Mehr steht in der Logdatei in diesem Ordner:" : "The log file in this folder says more:",
                        content::to_utf8(logs));
    }
    return box;
}

void take_error(StartFailure& failure, const std::exception& error,
                const std::function<std::filesystem::path(const std::string&)>& write_report) noexcept {
    failure.fault = picture_shown() ? StartFault::running : StartFault::start;
    try {
        failure.reason = std::format("unhandled error: {}", error.what());
        failure.report = write_report(failure.reason);
    } catch (const std::exception& again) {
        OPENMOO2_LOG_ERROR("app", "no crash report: {}", log::names_only(again.what()));
    }
}

}  // namespace openmoo2::app
