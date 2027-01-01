// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a page of the settings changes, until the player accepts or cancels (#902, docs/design/settings.md): every
// change acts at once, the configuration file waits for Accept, and Cancel brings back what was there when the page
// opened. A program that ends with a page open keeps the changes (#787).
#include <chrono>
#include <functional>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/display_store.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/config_file.hpp"

namespace openmoo2::app {

class SettingsKeeper {
public:
    using ProgramChange = std::function<void(ProgramSettings&)>;
    using Undo = std::function<void()>;
    // What it works on; all of it outlives the keeper. Unset functions = tests.
    struct Program {
        SettingsFile& file;
        ComfortSettings& stored;   // as the file has them, or will have
        ComfortSettings& comfort;  // as they count now (command line, mode)
        Session& session;
        Options& options;
        std::function<ComfortSettings()> in_force{};  // `comfort` from `stored`
        std::function<void()> act{};                  // everything outside the session follows `comfort`
        std::function<void()> act_on_program{};       // the same for what stands in `options` (vsync)
        std::function<Undo()> window{};               // remembers the window; the result puts it back
        std::function<void(const std::string&)> report{};
    };
    explicit SettingsKeeper(Program program) : p_(std::move(program)) {}

    // The handler of a page: its values, `accepted` when it closes with Accept.
    void take(const ComfortSettings& values, bool accepted);
    // A setting of the program that has been changed already; its line in the file waits.
    void take_program(ProgramChange change);
    // The same for the window's settings.
    void take_window(ProgramChange change);
    // The player has given the window another shape than the setting Widescreen keeps (#2934): it is "fill" from now
    // on, at once in the file. Cancel on an open page brings both back.
    void let_go_of_shape();
    // "Default" has put these keys back: a line that names their default stands behind a '#' again (#1060).
    void release(const std::vector<std::string>& keys);
    // Remembers everything as it is now, when a page opens. The result is what Cancel does.
    [[nodiscard]] Undo remember();
    // The program ends: what an open page has changed is kept, and what could not be written before is tried again.
    void finish();

private:
    void write(std::chrono::milliseconds patience = {});

    Program p_;
    bool waiting_ = false;  // something is changed that the file does not have yet
    bool window_changed_ = false;
    std::vector<ProgramChange> lines_{};
    std::vector<ProgramChange> late_{};  // accepted, but the file could not be written yet
    std::vector<std::string> released_{};
    std::vector<std::string> late_released_{};
};

// What the program itself remembers on the way (the original's switches, the slot used last, the rules of the last new
// game) goes into the settings of the file AND into those in force: after Cancel on a page, and after every change on
// one, the session gets the second ones back (apply_settings).
void note_options(ComfortSettings& stored, ComfortSettings& comfort, const GameOptions& values);
void note_rules(Session& session, ComfortSettings& stored, ComfortSettings& comfort, bool classic,
                const std::vector<std::string>& ids);
// The same for the player's own sets of the Rules window (Session::remember_own_rules).
void note_own_rules(Session& session, ComfortSettings& stored, ComfortSettings& comfort, const OwnRuleSets& sets);

}  // namespace openmoo2::app
