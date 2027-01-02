# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The list of the program's screens, read from its source (#2977).

Every screen class says its name in `name()`; those names are the list the catalogue of test saves has to cover.
"""
import re
from pathlib import Path

# `name()` of a class: the words of a screen, or of several (one class with two faces).
_NAME = re.compile(r'std::string_view name\(\) const noexcept override')
_WORD = re.compile(r'"([a-z][a-z0-9-]*)"')
_CONSTANT = re.compile(r'constexpr std::string_view (k\w*Name) = "([a-z][a-z0-9-]*)"')
_RETURNS = re.compile(r'return (k\w*Name);')
# A name() that only passes on another screen's name is no screen of its own.
_BY_HAND = {'KeyPageScreen': ('key-page',), 'RoomScreen': ('room-audience', 'room-news', 'room-invaders', 'room-council')}
_CLASS = re.compile(r'^\s*(?:class|struct)\s+(\w+)\b(?!.*;\s*$)')


def _sources(source):
    return sorted(p for p in Path(source).rglob('*') if p.suffix in ('.hpp', '.cpp'))


def screen_names(source):
    """Every screen name of the source tree `source`, with the file and line that say it."""
    texts = {p: p.read_text(encoding='utf-8').split('\n') for p in _sources(source)}
    constants = {m.group(1): m.group(2) for lines in texts.values() for line in lines for m in _CONSTANT.finditer(line)}
    found = {}
    for path, lines in texts.items():
        for number, line in enumerate(lines):
            if not _NAME.search(line):
                continue
            where = f'{path.relative_to(source).as_posix()}:{number + 1}'
            body = line
            if line.rstrip().endswith('{'):  # the function goes on: up to its closing brace
                for more in lines[number + 1:number + 10]:
                    body += ' ' + more.strip()
                    if more.strip() == '}':
                        break
            words = _WORD.findall(body)
            constant = _RETURNS.search(body)
            if constant and constant.group(1) in constants:
                words = [constants[constant.group(1)]]
            if not words:
                owner = next((m.group(1) for k in range(number, -1, -1) if (m := _CLASS.match(lines[k]))), '')
                words = _BY_HAND.get(owner)
                if words is None:
                    raise ValueError(f'{where}: the screen name of class "{owner}" cannot be read: {line.strip()}')
            for word in words:
                found.setdefault(word, where)
    return found
