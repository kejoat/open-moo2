# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of watcomtypes.py, the reader of the debug type records."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import watcomtypes  # noqa: E402


def rec(index, kind, values=None, name="", members=None):
    """One type record."""
    return {"module": 1, "index": index, "kind": kind, "values": values or {}, "name": name, "members": members or []}


class WatcomTypesTest(unittest.TestCase):
    def test_export(self):
        types = [
            rec(1, "scalar", {"scalar": 19}),
            rec(2, "scalar", {"scalar": 48}),
            rec(3, "ptr_near386", {"base": 1}),
            rec(4, "struct", {"count": 2, "size": 8}, members=[
                {"offset": 4, "type": 3, "kind": "field_byte", "name": "b"},
                {"offset": 0, "type": 1, "kind": "field_byte", "name": "a"}]),
            rec(5, "name", {"scope": 1, "type": 4}, "tag"),
            rec(6, "proc_near386", {"return": 2, "count": 2, "params": [1, 5]}),
        ]
        info = {"sections": [{"types": types, "routines": [
            {"module": 1, "type_index": 6, "params": ["EAX", "EDX"], "return_loc": "", "address": 4096}]}]}
        rows = watcomtypes.export(info)
        self.assertEqual(rows[0], ["S", "tag", "8", "0", "u4", "a", "4", "p(u4)", "b"])
        self.assertEqual(rows[1], ["F", "4096", "", "v", "EAX", "u4", "EDX", "s:tag"])


if __name__ == "__main__":
    unittest.main()
