# platform: the only module that uses SDL3 (window, events, presentation; plan: ADR 0004). Its public headers expose no
# SDL types. Adapted from OpenA4's platform module.
find_package(SDL3 CONFIG REQUIRED)

openmoo2_add_module(platform
    SOURCES
        src/platform.cpp
        src/window.cpp
    DEPS openmoo2::core openmoo2::render)
target_link_libraries(openmoo2_platform PRIVATE SDL3::SDL3)
