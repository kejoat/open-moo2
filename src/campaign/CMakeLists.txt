# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# campaign: single-player campaigns (docs/design/campaign.md, #620): the model of the author's files with its strict
# reader and checks, the texts, the run from station to station. No SDL, no pictures.
openmoo2_add_module(campaign SOURCES src/reader.cpp src/checks.cpp src/texts.cpp src/sentences.cpp src/package.cpp
                    src/run.cpp src/card.cpp src/bag.cpp src/fleet.cpp src/research.cpp src/run_file.cpp src/fault_words.cpp src/start.cpp src/start_reader.cpp src/start_checks.cpp
                    src/script.cpp src/script_names.cpp src/script_trial.cpp
                    DEPS openmoo2::core openmoo2::sim openmoo2::scripting openmoo2::package)
