# render: 8-bit indexed canvas, palette conversion, scaling rules (ADR 0004) and the test picture. No SDL (platform's
# job). Adapted from OpenA4's render module.
openmoo2_add_module(render
    SOURCES
        src/framebuffer.cpp
        src/scaling.cpp
        src/test_pattern.cpp
    DEPS openmoo2::core openmoo2::formats)
