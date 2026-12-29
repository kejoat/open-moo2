#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Starts the two programs of game_trial.cpp on this computer and waits for both (#2457). What the line is like comes from
# the environment (TRIAL_LOST, TRIAL_DELAY, ...).
#   run_two.sh PROGRAM NAME [FOLDER for the logs]        TRIAL_TRACE=1: writes every network call with strace
set -uo pipefail
program="$1"
name="$2"
logs="${3:-.}"
mkdir -p "$logs"
export TRIAL_WORD="$logs/$name-word.txt"
rm -f "$TRIAL_WORD"
start() {  # which of the two
    if [[ -n "${TRIAL_TRACE:-}" ]]; then
        exec strace -f -qq -e trace=network -o "$logs/$name-$1.trace" "$program" "[$1]"
    fi
    exec "$program" "[$1]"
}
start host > "$logs/$name-host.txt" 2>&1 &
host=$!
start guest > "$logs/$name-guest.txt" 2>&1 &
guest=$!
wait "$host"
a=$?
[[ $a == 0 ]] || kill "$guest" 2>/dev/null # only the one started here
wait "$guest"
b=$?
echo "== $name: host $a, guest $b"
for log in "$logs/$name-host.txt" "$logs/$name-guest.txt"; do
    if [[ $a == 0 && $b == 0 ]]; then
        grep -E "turns" "$log"
    else
        tail -n 40 "$log"
    fi
done
[[ $a == 0 && $b == 0 ]]
