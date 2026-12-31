// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "program_rounds.hpp"

#include "openmoo2/core/log.hpp"

namespace openmoo2::app {

int run_rounds(const Options& cli_options, const RunRound& round) {
    Options options = cli_options;
    Options next = cli_options;
    DroppedFiles dropped;  // whoever drops a campaign during an import is asked about it in the round after it
    bool restart = false;
    int code = round(options, restart, next, dropped);
    while (restart && code == 0) {
        // The player imported another copy from the settings: the same program again, now with the new data. What
        // asked for the screen on the command line was done already.
        restart = false;
        options = next;
        // Not the save of the command line once more: the game that ran is in the auto-save slot ("Continue").
        options.load.clear();
        options.campaign.clear();
        options.campaigns = false;
        options.tactical.clear();
        options.import_screen = false;
        options.import_sources.clear();
        options.settings_screen = false;  // scripted steps of the first run are done
        options.settings_page.clear();
        options.input_script.clear();
        options.snap_at.clear();
        OPENMOO2_LOG_INFO("app", "restarting after the import of another copy of the game");
        code = round(options, restart, next, dropped);
    }
    return code;
}

}  // namespace openmoo2::app
