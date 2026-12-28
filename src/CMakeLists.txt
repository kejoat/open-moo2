# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# One library per layer (ADR 0005); lower layers never link higher ones (openmoo2_add_module checks it at configure
# time, scripts/ci/check_layers.py checks the includes and the SDL3 rule). Empty layers are INTERFACE libraries that
# get sources when their first work package starts.

add_subdirectory(core)       # logging, crash handler, SHA-256, version info
add_subdirectory(formats)    # file formats; for now the 256-colour palette type
add_subdirectory(sim)        # deterministic simulation (no I/O, no SDL)
add_subdirectory(package)    # files of strangers: one archive, its names, limits and head
add_subdirectory(content)    # edition database, identification, importer
add_subdirectory(save)       # original-format saves and the sidecar
add_subdirectory(campaign)   # single-player campaigns: model, reader, run
add_subdirectory(editor)     # campaign editor without its pages: document, undo, copies
add_subdirectory(mods)       # data mods: reader, checks, order
add_subdirectory(scripting)  # mod scripting
add_subdirectory(render)     # indexed canvas, palette conversion, scaling rules (no SDL)
add_subdirectory(ui)         # own widget toolkit (no SDL)
add_subdirectory(audio)      # sound and music logic (no SDL)
add_subdirectory(platform)   # the only SDL3 user: window, events, presentation
add_subdirectory(net)        # messages of a network game as bytes, the interfaces for the line (no network yet)
add_subdirectory(app)        # the game program openmoo2 (command line, main loop)
add_subdirectory(cli)        # openmoo2-cli: import, identify, self-tests (headless)
add_subdirectory(viewer)     # asset viewer
