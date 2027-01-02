// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/settings_keeper.hpp"

#include <algorithm>
#include <iterator>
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
    // --monitor-look counts until the player changes the look itself, also when it ends as it was in the file.
    if (values.monitor != stored.monitor) {
        p_.options.monitor_look.reset();
    }
    stored = settings_of_page(values, stored);
    stored.language = file_language;
    stored.language_chosen = file_chosen;
    session.language_chosen = session.language_chosen || picked;
    session.language = values.language;
    session.last_rules_remake = stored.last_rules_remake;
    session.own_rules = stored.own_rules;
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

void SettingsKeeper::let_go_of_shape() {
    OPENMOO2_LOG_INFO("app", "the window has another shape by hand: Widescreen is 'fill' now");
    p_.stored.widescreen = p_.comfort.widescreen = Widescreen::fill;
    window_changed_ = true;
    call(p_.act);
    if (!waiting_) {  // else an open page holds changes back: its Accept, its Cancel or the end of the program writes
        write();
    }
}

void SettingsKeeper::release(const std::vector<std::string>& keys) {
    released_.insert(released_.end(), keys.begin(), keys.end());
    waiting_ = true;
}

SettingsKeeper::Undo SettingsKeeper::remember() {
    window_changed_ = false;
    released_.clear();
    lines_.clear();
    waiting_ = false;
    return
        [this, stored = p_.stored, comfort = p_.comfort, language = p_.session.language,
         chosen = p_.session.language_chosen, rules = p_.session.last_rules_remake, own_rules = p_.session.own_rules,
         vsync = p_.options.vsync, pointer = p_.options.pointer, pointer_from_config = p_.options.pointer_from_config,
         monitor_look = p_.options.monitor_look, window = p_.window ? p_.window() : Undo{}] {
            OPENMOO2_LOG_INFO("app", "settings cancelled: everything as it was when the page opened");
            // What the program itself has written down meanwhile is no change of the player's: it stays.
            p_.stored = settings_of_page(stored, p_.stored);
            p_.comfort = settings_of_page(comfort, p_.comfort);
            p_.session.language = language;
            p_.session.language_chosen = chosen;
            p_.session.last_rules_remake = rules;
            p_.session.own_rules = own_rules;
            p_.options.vsync = vsync;
            p_.options.pointer = pointer;
            p_.options.pointer_from_config = pointer_from_config;
            p_.options.monitor_look = monitor_look;
            call(p_.act);
            call(p_.act_on_program);
            if (window_changed_) {
                call(window);
            }
            lines_.clear();
            released_.clear();
            waiting_ = false;
            window_changed_ = false;
            // The program wrote the file meanwhile (a save made before an import, #292), with the changes in it.
            if (p_.file.misses(p_.stored)) {
                write();
            }
        };
}

void SettingsKeeper::finish() {
    // The window was closed with a page of the settings open, or another program held the file.
    if (waiting_ || !late_.empty() || p_.file.misses(p_.stored)) {
        write(kPatience);
    }
}

// The configuration file gets everything that waits.
void SettingsKeeper::write(std::chrono::milliseconds patience) {
    waiting_ = false;
    std::ranges::move(std::exchange(lines_, {}), std::back_inserter(late_));
    std::ranges::move(std::exchange(released_, {}), std::back_inserter(late_released_));
    if (p_.file.path().empty()) {
        late_.clear();
        late_released_.clear();
        return;
    }
    std::string error = p_.file.save(p_.stored, patience, late_released_);
    if (error.empty() && !late_.empty()) {
        error = p_.file.change_program([this](ProgramSettings& program) {
            for (const ProgramChange& line : late_) {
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
    late_.clear();
    late_released_.clear();
    OPENMOO2_LOG_INFO("app", "settings written to '{}'", log::path_str(p_.file.path()));
}

void note_options(ComfortSettings& stored, ComfortSettings& comfort, const GameOptions& values) {
    // Classic has no pace between (#2427), so it is in the file but not in use there. It stays until somebody switches
    // the fast animations on.
    const bool half = stored.game.battle.half_fast && !comfort.game.battle.half_fast && !values.battle.fast;
    stored.game = comfort.game = values;
    stored.game.battle.half_fast = stored.game.battle.half_fast || half;
}

void note_own_rules(Session& session, ComfortSettings& stored, ComfortSettings& comfort, const OwnRuleSets& sets) {
    stored.own_rules = comfort.own_rules = session.own_rules = sets;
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
