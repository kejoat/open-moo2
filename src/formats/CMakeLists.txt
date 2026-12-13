# formats: file formats of the original and generic value types of the data (no game rules). For now only the
# 256-colour palette; the LBX reader (M0 part 2) and the other readers come with their work packages.
openmoo2_add_module(formats SOURCES src/palette.cpp DEPS openmoo2::core)
