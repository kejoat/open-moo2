// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/core/log.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

namespace {

using openmoo2::log::Level;

openmoo2::log::Config test_config(std::string levels) {
    openmoo2::log::Config config;
    config.levels = std::move(levels);
    config.read_env = false;  // OPENMOO2_LOG of the developer must not change test results
    config.recent_capacity = 16;
    return config;
}

void log_from_helper(int value) {
    OPENMOO2_LOG_INFO("test", "helper value {}", value);
}

}  // namespace

TEST_CASE("parse_level accepts names case-insensitively", "[core][log]") {
    CHECK(openmoo2::log::parse_level("trace") == Level::trace);
    CHECK(openmoo2::log::parse_level("DEBUG") == Level::debug);
    CHECK(openmoo2::log::parse_level(" Info ") == Level::info);
    CHECK(openmoo2::log::parse_level("warning") == Level::warn);
    CHECK(openmoo2::log::parse_level("critical") == Level::fatal);
    CHECK(openmoo2::log::parse_level("off") == Level::off);
    CHECK(!(openmoo2::log::parse_level("loud").has_value()));
    CHECK(!(openmoo2::log::parse_level("").has_value()));
    CHECK(openmoo2::log::to_string(Level::fatal) == "FATAL");
}

TEST_CASE("parse_level_spec splits default and module levels", "[core][log]") {
    const auto parsed = openmoo2::log::parse_level_spec("info, sim=trace ,render=warn,");
    REQUIRE(parsed.has_value());
    const openmoo2::log::LevelSpec spec = parsed.value_or(openmoo2::log::LevelSpec{});
    CHECK(spec.default_level == Level::info);
    REQUIRE(spec.modules.size() == 2);
    CHECK(spec.modules[0] == std::pair<std::string, Level>{"sim", Level::trace});
    CHECK(spec.modules[1] == std::pair<std::string, Level>{"render", Level::warn});

    const auto empty = openmoo2::log::parse_level_spec("");
    REQUIRE(empty.has_value());
    CHECK(empty.value_or(openmoo2::log::LevelSpec{.default_level = Level::off}).default_level == std::nullopt);

    std::string error;
    CHECK(!(openmoo2::log::parse_level_spec("info,sim=loud", &error).has_value()));
    CHECK(error.find("'loud'") != std::string::npos);
    CHECK(error.find("info,sim=loud") != std::string::npos);
    CHECK(!(openmoo2::log::parse_level_spec("=debug", &error).has_value()));
    CHECK(!(openmoo2::log::parse_level_spec("bad name=debug", &error).has_value()));
}

TEST_CASE("per-module levels are applied and merged at runtime", "[core][log]") {
    REQUIRE(openmoo2::log::init(test_config("warn,sim=trace")));
    CHECK(openmoo2::log::level("sim") == Level::trace);
    CHECK(openmoo2::log::level("render") == Level::warn);
    CHECK(openmoo2::log::module("sim").enabled(Level::trace));
    CHECK(!(openmoo2::log::module("render").enabled(Level::trace)));  // below sink and ring level

    REQUIRE(openmoo2::log::set_levels("render=debug"));
    CHECK(openmoo2::log::level("render") == Level::debug);
    CHECK(openmoo2::log::level("sim") == Level::trace);   // untouched
    CHECK(openmoo2::log::level("other") == Level::warn);  // default unchanged

    std::string error;
    CHECK(!(openmoo2::log::set_levels("error,sim=nonsense", &error)));
    CHECK(openmoo2::log::level("other") == Level::warn);  // invalid spec changes nothing
    CHECK(!(error.empty()));
}

TEST_CASE("ring buffer keeps the last lines in order, including levels below the sink level", "[core][log]") {
    auto config = test_config("info");
    config.recent_capacity = 4;
    config.recent_level = Level::debug;
    REQUIRE(openmoo2::log::init(config));
    for (int i = 0; i < 5; ++i) {
        OPENMOO2_LOG_INFO("test", "line {}", i);
    }
    OPENMOO2_LOG_DEBUG("test", "debug line");  // below the sink level, recorded by the ring
    OPENMOO2_LOG_TRACE("test", "trace line");  // below the ring level: not even formatted

    const auto lines = openmoo2::log::recent_lines();
    REQUIRE(lines.size() == 4);
    CHECK(lines[0].ends_with("line 2"));
    CHECK(lines[1].ends_with("line 3"));
    CHECK(lines[2].ends_with("line 4"));
    CHECK(lines[3].ends_with("debug line"));
    CHECK(lines[3].find(" DEBUG ") != std::string::npos);
}

TEST_CASE("formatted lines carry level, module, thread and source location", "[core][log]") {
    REQUIRE(openmoo2::log::init(test_config("info")));
    log_from_helper(42);
    const auto lines = openmoo2::log::recent_lines();
    REQUIRE(!(lines.empty()));
    const std::string& line = lines.back();
    INFO(line);
    CHECK(line.find(" INFO  [test] t" + std::to_string(openmoo2::log::thread_id()) + " ") != std::string::npos);
    CHECK(line.find("log_from_helper (") != std::string::npos);
    CHECK(line.find("log_test.cpp:") != std::string::npos);
    CHECK(line.ends_with("helper value 42"));
    CHECK(line.find('Z') == 23);  // "2026-12-04 13:45:12.123Z"
}

TEST_CASE("function names and source paths are shortened", "[core][log]") {
    using openmoo2::log::detail::short_function_name;
    CHECK(short_function_name("void openmoo2::sim::Train::tick(int) const") == "openmoo2::sim::Train::tick");
    CHECK(short_function_name("std::vector<int> openmoo2::f<std::pair<int, int>>(T) [with T = int]") ==
          "openmoo2::f<std::pair<int, int>>");
    CHECK(short_function_name("void (anonymous namespace)::run(int)") == "(anonymous namespace)::run");
    CHECK(short_function_name("void __cdecl `anonymous-namespace'::run(int)") == "`anonymous-namespace'::run");
    CHECK(short_function_name("auto Foo::operator()(int) const") == "Foo::operator()");
    CHECK(short_function_name("void __cdecl ns::f::<lambda_1>::operator ()(void) const") ==
          "ns::f::<lambda_1>::operator ()");
    CHECK(short_function_name("main") == "main");

    const std::string_view relative = openmoo2::log::detail::relative_source_path(__FILE__);
    INFO(relative);
    CHECK(relative.starts_with("tests"));
    CHECK(relative.ends_with("log_test.cpp"));
}
