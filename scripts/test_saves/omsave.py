# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Reads and changes a save of the Remake (.omsave, docs/design/remake-save.md): texts, tables, blobs, check sum (#2977).

Only for making test saves: a few numbers of a game the program played itself are raised, then the program loads it. Fields are
named by their place in the record, which is the same for the first eight empires and for a game of thirteen.
"""
import hashlib
import struct
from pathlib import Path

MAGIC = b'OPENMOO2-SAVE'
HEADER_BYTES = 20         # magic and format version before the first section
TAIL_START = 0x31B4C      # blob original-tail: everything of the original's file after the ship table


def window_text(text):
    """A text of a waiting window as the save holds it: printable ASCII, everything else as %XX (also % and |)."""
    return ''.join(c if ' ' <= c <= '~' and c not in '%|' else ''.join(f'%{b:02X}' for b in c.encode('latin-1')) for c in text)


class Save:
    """One file: its sections as a list of [tag, payload]; tables and blobs can be changed in place."""

    def __init__(self, path):
        raw = Path(path).read_bytes()
        if raw[:len(MAGIC)] != MAGIC:
            raise ValueError(f'{path}: no save of the Remake (begins with {raw[:len(MAGIC)]!r})')
        self.start, self.sections, at = raw[:HEADER_BYTES], [], HEADER_BYTES
        while at < len(raw):
            if at + 8 > len(raw):
                raise ValueError(f'{path}: the section at byte {at} has no size')
            tag, size = raw[at:at + 4], struct.unpack_from('<I', raw, at + 4)[0]
            if at + 8 + size > len(raw):
                raise ValueError(f'{path}: section {tag!r} at byte {at} is {size} bytes, the file ends after {len(raw) - at - 8}')
            self.sections.append([tag, bytearray(raw[at + 8:at + 8 + size])])
            at += 8 + size
        if not self.sections or self.sections[-1][0] != b'SUMS':
            raise ValueError(f'{path}: the last section is not the check sum')
        self.tables, self.blobs = {}, {}
        for tag, data in self.sections:
            if tag in (b'TABL', b'BLOB'):
                name = data[1:1 + data[0]].decode('ascii')
                if tag == b'BLOB':
                    self.blobs[name] = (data, 1 + data[0])
                else:
                    _, size, slots, count = struct.unpack_from('<HIII', data, 1 + data[0])
                    self.tables[name] = (data, 15 + data[0], size, slots, count)

    def write(self, path):
        """Writes the file with a new check sum."""
        out = bytearray(self.start)
        for tag, data in self.sections:
            if tag == b'SUMS':
                data[:] = hashlib.sha256(bytes(out)).digest()
            out += tag + struct.pack('<I', len(data)) + data
        Path(path).write_bytes(out)

    def _record(self, name, record, offset, width):
        data, base, size, slots, _ = self.tables[name]
        if not 0 <= record < slots or not 0 <= offset <= size - width:
            raise ValueError(f'{name}[{record}] + {offset:#x} ({width} bytes): the table has {slots} records of {size} bytes')
        return data, base + record * size + offset

    def count(self, name):
        """How many records of a table are in use."""
        return self.tables[name][4]

    def slots(self, name):
        """How many records a table has."""
        return self.tables[name][3]

    def set_count(self, name, count):
        """Says how many records of a table are in use."""
        data, base, size, slots, _ = self.tables[name]
        struct.pack_into('<I', data, base - 4, count)
        self.tables[name] = (data, base, size, slots, count)

    def get(self, name, record, offset, kind='B'):
        """One number of a record; `kind` is a letter of `struct`."""
        data, at = self._record(name, record, offset, struct.calcsize(kind))
        return struct.unpack_from('<' + kind, data, at)[0]

    def set(self, name, record, offset, kind, value):
        """Changes one number of a record."""
        data, at = self._record(name, record, offset, struct.calcsize(kind))
        struct.pack_into('<' + kind, data, at, value)

    def set_text(self, name, record, offset, length, text):
        """Writes a text of at most `length - 1` characters into a record, filled with zeros."""
        raw = text.encode('latin-1')
        if len(raw) >= length:
            raise ValueError(f'{name}[{record}] + {offset:#x}: "{text}" is {len(raw)} characters, at most {length - 1} fit')
        data, at = self._record(name, record, offset, length)
        data[at:at + length] = raw.ljust(length, b'\0')

    def tail(self, offset, kind='B'):
        """A number behind the ship table by its place in the original's file."""
        data, base = self.blobs['original-tail']
        return struct.unpack_from('<' + kind, data, base + offset - TAIL_START)[0]

    def set_tail(self, offset, kind, value):
        """Changes a number behind the ship table."""
        data, base = self.blobs['original-tail']
        struct.pack_into('<' + kind, data, base + offset - TAIL_START, value)

    def header_byte(self, offset, value):
        """Changes a byte of the start of the original's file (kept as a blob)."""
        data, base = self.blobs['original-header']
        data[base + offset] = value

    def _section(self, tag):
        found = next((data for name, data in self.sections if name == tag), None)
        if found is None:
            raise ValueError(f'the save has no section {tag!r}')
        return found

    def value(self, tag, key):
        """The value of the line `key value` of a text section, None without such a line."""
        lines = self._section(tag).decode('utf-8').split('\n')
        return next((line[len(key) + 1:] for line in lines if line.startswith(key + ' ')), None)

    def set_value(self, tag, key, value):
        """Changes one line `key value` of a text section; the line has to be there."""
        data = self._section(tag)
        lines = data.decode('utf-8').split('\n')
        at = next((k for k, line in enumerate(lines) if line.startswith(key + ' ')), None)
        if at is None:
            raise ValueError(f'section {tag!r} has no line "{key} ..."')
        lines[at] = f'{key} {value}'
        data[:] = '\n'.join(lines).encode('utf-8')

    def drop(self, *tags):
        """Leaves out whole sections (the recording of the game before a change)."""
        self.sections = [s for s in self.sections if s[0] not in tags]

    def set_windows(self, empire, lines):
        """The windows that wait when the save is loaded (section `wind`), for one empire; no lines = none."""
        self.drop(b'wind')
        if lines:
            text = ''.join(f'{line}\n' for line in [f'empire {empire}', *lines])
            self.sections.insert(len(self.sections) - 1, [b'wind', bytearray(text.encode('ascii'))])

    def colonies_of(self, empire):
        """The records of an empire's colonies, outposts left out."""
        return [c for c in range(self.count('colony'))
                if self.get('colony', c, 0) == empire and self.get('colony', c, 6) == 0]

    def alive(self):
        """The numbers of the empires that still play."""
        return [p for p in range(self.count('player')) if self.get('player', p, 0x24) == 0]
