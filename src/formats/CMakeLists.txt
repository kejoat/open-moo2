# formats: file formats of the original and generic value types of the data (no game rules). For now the
# 256-colour palette and the LBX container reader (#29); the other readers come with their work packages.
openmoo2_add_module(formats SOURCES src/palette.cpp src/lbx.cpp DEPS openmoo2::core)
