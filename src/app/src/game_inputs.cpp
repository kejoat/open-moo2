// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game's inputs from the player's data, each with an error when its file cannot be read, and the notice about it.
#include "game_inputs.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/assets.hpp"

namespace openmoo2::app {
namespace {

constexpr std::string_view kExtension = ".LBX";
// The text files that came with version 1.3: older data have none of them, newer data have all.
constexpr std::array<std::string_view, 6> kLaterTexts{"ESTRINGS.LBX", "HESTRNGS.LBX", "KENTEXT1.LBX",
                                                      "JIMTEXT2.LBX", "RSTRING0.LBX", "BILLTEX2.LBX"};

bool name_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

// Whether the data are of an edition that never had this file.
bool left_out_by_edition(const content::DataFiles& files, std::string_view name) {
    return std::ranges::find(kLaterTexts, name) != kLaterTexts.end() &&
           std::ranges::none_of(kLaterTexts, [&files](std::string_view n) { return files.file_path(n).has_value(); });
}

// An error that counts: "" for a file the edition never had.
std::string counted(const Session& session, const std::string& error) {
    if (left_out_by_edition(*session.files, data_file_of(error))) {
        OPENMOO2_LOG_DEBUG("app", "this edition of the data never had it: {}", error);
        return {};
    }
    return error;
}

// The texts of the language that is played are gone. Files of another language do not matter (#1565).
std::string language_fault(const content::DataFiles& files) {
    const DataLanguage played = files.language();
    const std::string_view texts = content::language_files(played).e_strings;
    if (played == DataLanguage::english || files.file_path(texts)) {
        return {};
    }
    return std::format("archive '{}' is not in the data folder '{}'", texts, content::to_utf8(files.dir()));
}

}  // namespace

std::string data_file_of(std::string_view error) {
    std::string upper{error};
    std::ranges::transform(upper, upper.begin(),
                           [](char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); });
    for (std::size_t at = upper.find(kExtension); at != std::string::npos; at = upper.find(kExtension, at + 1)) {
        const std::size_t end = at + kExtension.size();
        std::size_t begin = at;
        while (begin > 0 && name_char(upper[begin - 1])) {
            --begin;
        }
        if (begin < at && (end == upper.size() || (!name_char(upper[end]) && upper[end] != '.'))) {
            return upper.substr(begin, end - begin);
        }
    }
    return {};
}

bool stops_the_game(const Session& session, std::string_view error) {
    const std::string file = data_file_of(error);
    return !file.empty() && session.files && !left_out_by_edition(*session.files, file);
}

// The texts the design routines copy into ship records come from the player's own data: the six hull class names (the
// strategic design update names slot 5 after the sixth, verified on a live technology gift 2026-12-17) and the names of
// the colony ship, the outpost ship and the transport.
std::string fill_ship_texts(const Session& session, sim::TurnState& state) {
    if (!session.files || !session.assets) {
        return {};
    }
    if (std::string gone = language_fault(*session.files); !gone.empty()) {
        return gone;
    }
    const auto tech = session.assets->tech_names();
    if (!tech) {
        return tech.error();
    }
    constexpr std::size_t kLastName = 550;  // the largest number asked for, also by the battle's texts
    if ((*tech)->size() <= kLastName) {
        return std::format("{} has {} names, the game needs {}", ui::kTechNameArchive, (*tech)->size(), kLastName + 1);
    }
    state.hull_names.clear();
    // Entries of the technology name table: the six hull classes.
    for (const std::size_t k : {542U, 543U, 544U, 545U, 546U, 547U}) {
        state.hull_names.push_back((**tech)[k]);
    }
    auto support = session.assets->support_ship_names();
    if (!support) {
        return counted(session, support.error());
    }
    state.colony_ship_name = std::move(support->colony);
    state.outpost_ship_name = std::move(support->outpost);
    state.transport_name = std::move(support->transport);
    constexpr std::size_t kScoutNameMessage = 4;
    if (auto scout = session.assets->data_message("KENTEXT1.LBX", kScoutNameMessage)) {
        state.scout_name = std::move(*scout);
    } else if (std::string error = counted(session, scout.error()); !error.empty()) {
        return error;
    }
    const auto e = session.assets->data_e_strings();
    if (!e) {
        return counted(session, e.error());
    }
    std::string missing;
    const auto format = [&](std::size_t k) {
        const auto s = (*e)->at(k);
        if (!s) {
            missing = std::format("{}: {}", ui::kEStringArchive, s.error().message);
        }
        return s ? std::string{*s} : std::string{};
    };
    // The monsters of owners 10..14: the breeding monster's young and the monsters random events bring.
    constexpr std::array<std::size_t, 5> kMonsterNames{173, 246, 272, 281, 324};
    for (std::size_t k = 0; k < kMonsterNames.size(); ++k) {
        state.monster_names[k] = format(kMonsterNames[k]);
    }
    state.ship_name_format = format(0x2A);
    state.ship_name_format_short = format(0x48);
    return missing;
}

std::string fill_ship_names(const Session& session, sim::TurnState& state) {
    if (!session.files) {
        return {};
    }
    auto names = content::load_ship_names(*session.files);
    if (!names) {
        return names.error();
    }
    state.ship_names = std::move(*names);
    // The invaders' ships are named after entries of the same list, eight names per hull size.
    constexpr std::size_t kFirstInvaderName = 624, kNamesPerSize = 8;
    for (std::size_t k = 0; k < state.invader_names.size(); ++k) {
        if (const std::size_t at = kFirstInvaderName + kNamesPerSize * k; at < state.ship_names.size()) {
            state.invader_names[k] = state.ship_names[at];
        }
    }
    if (const std::size_t at = kFirstInvaderName + kNamesPerSize * state.invader_names.size();
        at < state.ship_names.size()) {
        state.prize_ship_name = state.ship_names[at];  // the list goes on with the ship of the special star's guardian
    }
    return {};
}

std::string fill_nebulae(const Session& session, sim::TurnState& state) {
    if (!session.save) {
        state.movement_shell.nebulae_asked = true;
        return {};
    }
    return fill_nebulae_of(session, *session.save, rule_option_on(session, "fix.galaxy.nebula_mark"), state);
}

std::string fill_nebulae_of(const Session& session, const save::SaveFile& game, bool true_place,
                            sim::TurnState& state) {
    state.movement_shell.nebulae_asked = true;
    if (!session.files) {
        return {};
    }
    const auto galaxy = save::read_galaxy_block(game, session.save_name);
    if (!galaxy) {
        return galaxy.error().message;
    }
    auto nebulae =
        load_movement_nebulae(*session.files, std::span{galaxy->nebulae}.first(galaxy->nebula_count), true_place);
    if (!nebulae) {
        return nebulae.error();
    }
    state.movement_shell.nebulae = std::move(*nebulae);
    return {};
}

std::string fill_effect_pictures(const Session& session, sim::TurnState& state) {
    if (!session.files) {
        return {};
    }
    // Explosion kind -> archive and entry (the pictures the original's explosion animation loads).
    struct Source {
        std::string_view archive;
        std::size_t entry;
    };
    static constexpr std::array<Source, 5> kSources{
        {{"CMBTSFX.LBX", 0x34}, {"CMBTSFX.LBX", 0x34}, {"CMBTSFX.LBX", 6}, {"SPHERSFX.LBX", 0}, {"SPHERSFX.LBX", 1}}};
    for (std::size_t k = 0; k < kSources.size(); ++k) {
        const auto e = session.files->entry(kSources[k].archive, kSources[k].entry);
        if (!e) {
            return e.error();
        }
        if (e->size() < 8) {
            return std::format("{} entry {} has {} bytes, a picture needs 8 for its size", kSources[k].archive,
                               kSources[k].entry, e->size());
        }
        const auto s16 = [&e](std::size_t at) {
            return static_cast<int>(
                static_cast<std::int16_t>(static_cast<std::uint16_t>((*e)[at] | ((*e)[at + 1] << 8))));
        };
        state.effect_pictures[k] = {s16(0), s16(6)};
    }
    return {};
}

std::string check_report_data(const Session& session) {
    if (!session.files || !session.assets) {
        return {};
    }
    if (std::string gone = language_fault(*session.files); !gone.empty()) {
        return gone;
    }
    const auto error_of = [&](const auto& result) { return result ? std::string{} : counted(session, result.error()); };
    ui::Assets& assets = *session.assets;
    // The stories and their words, the strings of the reports and the log, the cost record of the score.
    for (std::string error :
         {error_of(session.files->archive(event_archive(assets.language()))),
          error_of(session.files->archive("JIMTEXT2.LBX")), error_of(assets.tech_names()), error_of(assets.e_strings()),
          error_of(assets.h_strings()), error_of(assets.r_strings()),
          error_of(session.files->archive("KENTEXT1.LBX")),  // the summary has no line without it (#575)
          error_of(session.files->entry("RACESTUF.LBX", 6))}) {
        if (!error.empty()) {
            return error;
        }
    }
    return {};
}

void look_for_missing_file(Session& session) {
    const std::string file = std::exchange(session.data_missing, {});
    // The language of an open folder is decided once, so a file of another one changes nothing.
    if (!file.empty() && session.files) {
        (void)session.files->look_again(file);
    }
}

void look_again_without_click(Session& session) {
    // The file can have been named in another box, and this notice be about something else.
    if (!session.data_missing.empty() && session.data_notice.find(session.data_missing) != std::string::npos) {
        session.data_notice.clear();
    }
    look_for_missing_file(session);
}

std::string repair_advice(const Session& session) {
    const bool german = session.language == Language::german;
    std::error_code ec;
    const bool imported =
        session.files && (std::filesystem::exists(session.files->dir() / content::kManifestName, ec) ||
                          std::filesystem::exists(session.files->dir() / content::kUnfinishedName, ec));
    if (!imported) {
        return german ? "Lege die Datei in den Ordner mit den Spieldaten zurück"
                      : "Put the file back into the data folder";
    }
    return german ? "Lege die Datei zurück oder importiere dein Spiel neu"
                  : "Put the file back or import your game again";
}

std::string idle_colony_text(const Session& session, std::string_view colony, std::string_view file) {
    const std::string advice = repair_advice(session);
    return render::utf8_to_font_text(
        session.language == Language::german
            ? std::format("Die Kolonie {} baut nichts, und ihre Ansicht lässt sich nicht zeigen: Die Datei {} der "
                          "Spieldaten ist nicht lesbar. {}, dann gib ihr einen Auftrag.",
                          colony, file, advice)
            : std::format("The colony {} builds nothing, and its screen cannot be shown: the file {} of the game data "
                          "cannot be read. {}, then give it a project.",
                          colony, file, advice));
}

std::string replay_stop_text(Session& session, std::string_view error) {
    if (!stops_the_game(session, error)) {
        return std::string{error};
    }
    const std::string file = data_file_of(error);
    session.data_missing = file;  // the next try looks for it
    OPENMOO2_LOG_WARN("app", "replay: {}", error);
    const std::string advice = repair_advice(session);
    return session.language == Language::german
               ? std::format(
                     "Die Wiederholung kann nicht weiterlaufen: Die Datei {} der Spieldaten ist nicht lesbar. "
                     "Deinem Spiel schadet das nicht. {} und öffne die Wiederholung noch einmal.",
                     file, advice)
               : std::format(
                     "The replay cannot go on: the file {} of the game data cannot be read. Your game itself "
                     "is not harmed. {}, then open the replay again.",
                     file, advice);
}

bool tell_data_stop(Session& session, DataStop what, std::string_view error) {
    if (!stops_the_game(session, error)) {
        return false;
    }
    const std::string file = data_file_of(error);
    session.data_missing = file;
    struct Words {
        std::string_view english, german;
        std::string english_end, german_end;
    };
    const std::string advice = repair_advice(session);  // in the player's language
    const Words w = [what, &advice]() -> Words {
        switch (what) {
            case DataStop::turn:
                return {"The turn did not run", "Der Spielzug ist nicht gelaufen", advice + ", then press TURN.",
                        advice + " und beende den Spielzug noch einmal."};
            case DataStop::order:
                return {"The order was not carried out", "Der Befehl wurde nicht ausgeführt",
                        advice + ", then give it again.", advice + " und gib ihn dann noch einmal."};
            case DataStop::question:
                return {"A question of the game cannot be shown", "Eine Frage des Spiels lässt sich nicht zeigen",
                        advice + ", then press TURN.", advice + " und beende dann den Spielzug."};
            case DataStop::research:
                return {"The choice of a research field cannot be shown",
                        "Die Wahl eines Forschungsgebiets lässt sich nicht zeigen",
                        advice + ", then press TURN. Or click the research figures on the map and choose there.",
                        advice +
                            " und beende dann den Spielzug. Oder klicke auf die Forschungsanzeige der Karte und "
                            "wähle dort."};
            case DataStop::end:
                return {"The game is over, but its end cannot be shown",
                        "Das Spiel ist zu Ende, aber der Schluss lässt sich nicht zeigen", "Press TURN to see it.",
                        "Beende den Spielzug, um ihn zu sehen."};
            case DataStop::start:
                break;
        }
        return {"This does not work now", "Das geht gerade nicht", advice + ", then try again.",
                advice + " und versuche es noch einmal."};
    }();
    // The last turn of a game did run.
    const bool german = session.language == Language::german;
    const std::string_view kept = what == DataStop::end ? ""
                                  : german              ? "Dein Spiel ist unverändert. "
                                                        : "Your game is unchanged. ";
    session.data_notice =
        render::utf8_to_font_text(german ? std::format("{}: Die Datei {} der Spieldaten ist nicht lesbar. {}{}",
                                                       w.german, file, kept, w.german_end)
                                         : std::format("{}: the file {} of the game data cannot be read. {}{}",
                                                       w.english, file, kept, w.english_end));
    OPENMOO2_LOG_WARN("app", "a notice about the data file {} is shown: {}", file, error);
    return true;
}

ui::Transition cannot_open(Session& session, std::string_view error) {
    OPENMOO2_LOG_WARN("app", "{}", error);
    if (session.program_is_remake() && tell_data_stop(session, DataStop::start, error)) {
        // One that was missing when the folder was opened may be back: then the next click works, as the box says.
        (void)session.files->look_again(session.data_missing);
    }
    return ui::Transition::stay();
}

void tell_turn_failed(Session& session, std::string_view error) {
    if (tell_data_stop(session, DataStop::turn, error)) {
        return;
    }
    const std::string_view what =
        session.language == Language::german ? "Der Spielzug ist nicht gelaufen" : "The turn did not run";
    session.data_notice = render::utf8_to_font_text(std::format("{}: {}", what, error));
}

void tell_after_turn(Session& session, std::string_view error) {
    const std::string_view what = session.language == Language::german ? "Nach dem Spielzug ging etwas schief"
                                                                       : "Something failed after the turn";
    std::string text = render::utf8_to_font_text(std::format("{}: {}", what, error));
    if (session.game_end) {
        session.data_notice = std::move(text);  // no window of the turn comes any more
    } else if (played_by_seats(session)) {
        keep_notices(session, {std::move(text)});
    } else {
        session.pending_reports.insert(session.pending_reports.begin(), std::move(text));
    }
}

namespace {

// The box about a window of the turn that needed the file.
std::string lost_window_text(const Session& session, std::string_view file) {
    const std::string advice = repair_advice(session);
    return render::utf8_to_font_text(
        session.language == Language::german
            ? std::format("Ein Fenster dieses Spielzugs lässt sich nicht zeigen: Die Datei {} der Spieldaten ist nicht "
                          "lesbar. Das Spiel geht weiter. {}.",
                          file, advice)
            : std::format(
                  "A window of this turn cannot be shown: the file {} of the game data cannot be read. The game "
                  "goes on. {}.",
                  file, advice));
}

}  // namespace

void tell_left_out(Session& session, const std::vector<LeftOut>& windows) {
    if (!played_by_seats(session)) {
        for (const LeftOut& w : windows) {
            tell_lost_window(session, "window of the turn", w.error);
        }
        return;
    }
    // Every person's box waits with the windows a save holds for him (tell_mind_control does the same).
    for (const save::Seat& seat : save::living_seats(*session.save)) {
        std::set<std::string> files;
        for (const LeftOut& w : windows) {
            if ((w.empire < 0 || w.empire == static_cast<int>(seat.empire)) && stops_the_game(session, w.error)) {
                files.insert(data_file_of(w.error));
            }
        }
        if (files.empty()) {
            continue;
        }
        auto own = std::ranges::find(session.loaded_windows, seat.empire, &WaitingWindows::empire);
        if (own == session.loaded_windows.end()) {
            session.loaded_windows.push_back({.empire = seat.empire});
            own = session.loaded_windows.end() - 1;
        }
        for (const std::string& file : files) {
            session.data_missing = file;
            own->reports.push_back(lost_window_text(session, file));
        }
    }
}

void tell_no_map(Session& session, std::string_view error, bool ran, bool turn_button) {
    const bool german = session.language == Language::german;
    const std::string file = stops_the_game(session, error) ? data_file_of(error) : std::string{};
    session.data_missing = file;
    std::string text = german ? (ran ? "Der Spielzug ist gelaufen, aber die Karte" : "Die Karte")
                              : (ran ? "The turn has run, but the map" : "The map");
    text += german ? " lässt sich nicht zeigen: " : " cannot be shown: ";
    text += file.empty() ? std::string{error}
            : german     ? std::format("Die Datei {} der Spieldaten ist nicht lesbar", file)
                         : std::format("the file {} of the game data cannot be read", file);
    if (turn_button) {
        text += german ? ". Beende den Spielzug, um sie zu sehen." : ". Press TURN to see it.";
    } else {
        text += german ? ". Schließe diese Meldung, um es noch einmal zu versuchen." : ". Close this box to try again.";
        // Only where closing the window writes this very game.
        if (ran && session.in_game && !session.door && !campaign_forbids_saving(session)) {
            text += german ? " Du kannst auch das Programmfenster schließen: Dabei wird dein Spiel gespeichert."
                           : " You can also close the window of the program: your game is saved then.";
        }
    }
    OPENMOO2_LOG_WARN("app", "no map: {}", error);
    session.data_notice = render::utf8_to_font_text(text);
}

void tell_lost_window(Session& session, std::string_view what, std::string_view error) {
    OPENMOO2_LOG_WARN("app", "{} not shown: {}", what, error);
    if (!stops_the_game(session, error)) {
        return;
    }
    const std::string file = data_file_of(error);
    session.data_missing = file;  // the next try looks for it
    if (!session.lost_told.insert(file).second) {
        return;
    }
    session.pending_reports.push_back(lost_window_text(session, file));
}

bool hold_question(Session& session, std::string_view error, bool research) {
    // The research figures of the map open a box of their own, which needs neither the scientist nor the room: they
    // are named only when one of these is the file that cannot be read, and only in Classic (the Remake opens the
    // choice without them).
    const std::string file = data_file_of(error);
    const bool figures = research && !session.program_is_remake() && (file.starts_with("SR_") || file == "SCIENCE.LBX");
    if (!tell_data_stop(session, figures ? DataStop::research : DataStop::question, error)) {
        return false;
    }
    session.windows_held = true;
    return true;
}

void hold_end(Session& session, std::string_view error) {
    if (!tell_data_stop(session, DataStop::end, error)) {
        session.data_notice = render::utf8_to_font_text(std::format(
            "{}: {}",
            session.language == Language::german ? "Das Spiel ist zu Ende, aber der Schluss lässt sich nicht zeigen"
                                                 : "The game is over, but its end cannot be shown",
            error));
    }
    session.windows_held = true;  // the windows of the last turn do not come instead of it
}

}  // namespace openmoo2::app
