# audio: Sound and music logic (no SDL; the device is platform's job).
# Empty layer for now (INTERFACE library); the layer order is checked by openmoo2_add_module.
openmoo2_add_module(audio DEPS openmoo2::core)
