# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# formats: file formats of the original and generic value types of the data (no game rules). For now the
# 256-colour palette, the LBX container reader (#29), pictures/palettes/fonts of the LBX entries (#49) and the disc image readers (ISO 9660, BIN/CUE, IMG; #32), text/record tables and sound entries (#54), PNG (#61, moved from the viewer), Smacker 2 video (#57), zip archives and MDS/MDF images (#63); the other readers come with their work packages.
openmoo2_add_module(formats SOURCES src/palette.cpp src/lbx.cpp src/disc.cpp src/iso9660.cpp src/gfx_error.cpp src/picture.cpp
                      src/inflate.cpp
                      src/palette_entry.cpp src/font.cpp src/text.cpp src/sound.cpp src/png.cpp src/zip.cpp src/smk.cpp
                      src/picture_file.cpp src/wuffs_library.cpp
                      DEPS openmoo2::core)

# Wuffs reads the player's own pictures that are no PNG (#1177). It comes as one source file (cmake/vcpkg-ports), compiled
# here in wuffs_library.cpp and used in picture_file.cpp alone; SYSTEM: its warnings are not ours.
find_path(WUFFS_INCLUDE_DIR "wuffs/wuffs-v0.4.c" REQUIRED)
target_include_directories(openmoo2_formats SYSTEM PRIVATE "${WUFFS_INCLUDE_DIR}")
