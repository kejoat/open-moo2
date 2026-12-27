// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Commands without any sense for the campaign editor's document (#1498), good ones and such as must be refused; for its
// tests and its fuzz target. The same start gives the same commands everywhere.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/editor/document.hpp"

namespace openmoo2::test {

class RandomCommands {
public:
    explicit RandomCommands(std::uint64_t start) : state_(start) {}

    // 0 .. below - 1
    std::size_t number(std::size_t below) {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::size_t>((state_ >> 33U) % below);
    }

    editor::Command command(const editor::Document& d) {
        editor::Path at = place(d);
        switch (number(5)) {
            case 0:
                return editor::set_value(std::move(at), value(d));
            case 1:
                return editor::insert_value(std::move(at), value(d), number(6));
            case 2:
                return editor::erase_value(std::move(at));
            case 3:
                return editor::move_value(std::move(at), number(6));
            default:
                // The place behind the last one, or a member with a new name.
                if (at.size() > 1 && std::holds_alternative<std::string>(at.back())) {
                    at.back() = "new_" + std::to_string(number(4));
                } else if (at.size() > 1) {
                    at.back() = std::get<std::size_t>(at.back()) + 1;
                }
                return editor::insert_value(std::move(at), value(d), number(6));
        }
    }

private:
    // A value somewhere in the document.
    editor::Path place(const editor::Document& d) {
        const std::vector<std::string> files = d.file_names();
        editor::Path path{files[number(files.size())]};
        const JsonValue* v = d.find(path);
        while (v != nullptr && (path.size() < 2 || number(5) != 0)) {
            if (v->is_array() && !v->items.empty()) {
                path.emplace_back(number(v->items.size()));
            } else if (v->is_object() && !v->members.empty()) {
                path.emplace_back(v->members[number(v->members.size())].key);
            } else {
                break;
            }
            v = d.find(path);
        }
        return path;
    }

    JsonValue value(const editor::Document& d) {
        JsonValue v;
        switch (number(9)) {
            case 0:
                return editor::number_value(static_cast<std::int64_t>(number(2000)) - 1000);
            case 1:
                return editor::truth_value(number(2) == 0);
            case 2:
                return editor::text_value("\xC3\xA4 \"quoted\" \\ \n\t\x01 \xC2\xA0 \xF0\x9F\x9A\x80");
            case 3:
                return editor::text_value("\xC3");  // no UTF-8: must be refused
            case 4:
                v.type = JsonValue::Type::number;
                v.string = number(4) == 0 ? "1.5.5" : "1.25e-7";  // the first is none
                return v;
            case 5:
                v.type = JsonValue::Type::array;
                return v;
            case 6:
                v.type = JsonValue::Type::object;
                return v;
            default:
                break;
        }
        const JsonValue* other = d.find(place(d));  // a part of the campaign once more
        return other != nullptr ? *other : v;
    }

    std::uint64_t state_;
};

}  // namespace openmoo2::test
