# sim: Deterministic simulation (ADR 0005): records, commands, turn processing, RNG. No I/O, no clock, no SDL.
# Empty layer for now (INTERFACE library); the layer order is checked by openmoo2_add_module.
openmoo2_add_module(sim DEPS openmoo2::core)
