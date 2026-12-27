// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A variable of the environment of this test's process, for one test; the value before comes back.
#include <cstdlib>
#include <string>

#include "openmoo2/content/paths.hpp"

namespace openmoo2::test {

class Variable {
public:
    // An empty value takes the variable away.
    Variable(const char* name, const std::string& value) : name_(name), before_(content::environment_variable(name)) {
        set(value);
    }
    ~Variable() { set(before_); }
    Variable(const Variable&) = delete;
    Variable& operator=(const Variable&) = delete;

private:
    void set(const std::string& value) const {
#if defined(_WIN32)
        static_cast<void>(_putenv_s(name_, value.c_str()));
#else
        // NOLINTNEXTLINE(concurrency-mt-unsafe): one thread
        static_cast<void>(value.empty() ? unsetenv(name_) : setenv(name_, value.c_str(), 1));
#endif
    }
    const char* name_;
    std::string before_;
};

}  // namespace openmoo2::test
