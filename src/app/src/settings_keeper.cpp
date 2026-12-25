// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/settings_keeper.hpp"

#include <utility>

#include "openmoo2/app/settings_host.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"

namespace openmoo2::app {
namespace {

void call(const std::function<void()>& what) {
    if (what) {
        what();
    }
}

}  // namespace

void SettingsKeeper::take(const ComfortSettings& values, bool accepted) {
    ComfortSettings& stored = p_.stored;
    Session& session = p_.session;
    // --language is never written back, unless the player picks a language on the screen itself (#194).
    const bool picked = values.language != session.language;
    const Language file_language = picked ? values.language : stored.language;
    const bool file_chosen = picked || stored.language_chosen;
    stored = settings_of_page(values, stored);
    stored.language = file_language;
    stored.language_chosen = file_chosen;
    session.language_chosen = session.language_chosen || picked;
    session.language = values.language;
    session.last_rules_remake = stored.last_rules_remake;
    p_.comfort = p_.in_force ? p_.in_force() : stored;
    call(p_.act);
    waiting_ = true;
    if (accepted) {
        write();
    }
}

void SettingsKeeper::take_program(ProgramChange change) {
    call(p_.act_on_program);
    lines_.push_back(std::move(change));
    waiting_ = true;
}

void SettingsKeeper::take_window(ProgramChange change) {
    window_changed_ = true;
    lines_.push_back(std::move(change));
    waiting_ = true;
}

std::string SettingsKeeper::file_text() const {
    if (p_.file.empty()) {
        return {};
    }
    auto text = read_file_text(p_.file, kMostSettingsBytes);
    return text ? std::move(*text) : std::string{};
}

SettingsKeeper::Undo SettingsKeeper::remember() {
    window_changed_ = false;
    lines_.clear();
    waiting_ = false;
    return [this, stored = p_.stored, comfort = p_.comfort, language = p_.session.language,
            chosen = p_.session.language_chosen, rules = p_.session.last_rules_remake, vsync = p_.options.vsync,
            pointer = p_.options.pointer, pointer_from_config = p_.options.pointer_from_config,
            window = p_.window ? p_.window() : Undo{}, text = file_text()] {
        OPENMOO2_LOG_INFO("app", "settings cancelled: everything as it was when the page opened");
        // What the program itself has written down meanwhile is no change of the player's: it stays.
        p_.stored = settings_of_page(stored, p_.stored);
        p_.comfort = settings_of_page(comfort, p_.comfort);
        p_.session.language = language;
        p_.session.language_chosen = chosen;
        p_.session.last_rules_remake = rules;
        p_.options.vsync = vsync;
        p_.options.pointer = pointer;
        p_.options.pointer_from_config = pointer_from_config;
        call(p_.act);
        call(p_.act_on_program);
        if (window_changed_) {
            call(window);
        }
        lines_.clear();
        waiting_ = false;
        window_changed_ = false;
        // Something else wrote the file meanwhile (a save made before an import, #292), with the changes in it.
        if (!p_.file.empty() && file_text() != text) {
            write();
        }
    };
}

void SettingsKeeper::finish() {
    if (waiting_) {
        write();  // the window was closed with a page of the settings open
    }
}

// The configuration file gets everything that waits.
void SettingsKeeper::write() {
    waiting_ = false;
    const std::vector<ProgramChange> lines = std::exchange(lines_, {});
    if (p_.file.empty()) {
        return;
    }
    std::string error = save_settings(p_.file, p_.stored);
    if (error.empty() && !lines.empty()) {
        error = change_program_settings(p_.file, [&lines](ProgramSettings& program) {
            for (const ProgramChange& line : lines) {
                line(program);
            }
        });
    }
    if (!error.empty()) {
        if (p_.report) {
            p_.report(error);
        }
        return;
    }
    OPENMOO2_LOG_INFO("app", "settings written to '{}'", log::path_str(p_.file));
}

void note_options(ComfortSettings& stored, ComfortSettings& comfort, const GameOptions& values) {
    stored.game = comfort.game = values;
}

void note_rules(Session& session, ComfortSettings& stored, ComfortSettings& comfort, bool classic,
                const std::vector<std::string>& ids) {
    if (classic) {
        stored.last_rules_classic = comfort.last_rules_classic = session.last_rules_classic = ids;
        return;
    }
    stored.last_rules_remake = comfort.last_rules_remake = session.last_rules_remake = ids;
    // From here on the list speaks for the settings that became rules (#940).
    stored.moved_settings = comfort.moved_settings = session.moved_settings = kMovedSettings;
}

}  // namespace openmoo2::app
