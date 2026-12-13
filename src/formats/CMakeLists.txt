# formats: file formats of the original and generic value types of the data (no game rules). For now the
# 256-colour palette, the LBX container reader (#29), pictures/palettes/fonts of the LBX entries (#49) and the disc image readers (ISO 9660, BIN/CUE, IMG; #32); the other readers come with their work packages.
openmoo2_add_module(formats SOURCES src/palette.cpp src/lbx.cpp src/disc.cpp src/iso9660.cpp src/gfx_error.cpp src/picture.cpp
                      src/palette_entry.cpp src/font.cpp DEPS openmoo2::core)
