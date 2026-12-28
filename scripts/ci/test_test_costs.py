# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of test_costs.py (the list of the long tests) with made-up ctest output."""
import hashlib
import unittest

import test_costs

OUTPUT = """\
2026-01-01T00:00:00.0Z    1/3 Test    #8: a short one .............   Passed    0.40 sec
2026-01-01T00:00:00.0Z    2/3 Test    #3: long: [with] brackets, ends with a dot. ...***Failed  Required  90.00 sec
2/3 Test    #3: long: [with] brackets, ends with a dot. .........   Passed   41.60 sec
    3/3 Test  #15: left out (needs data) ......***Skipped   0.32 sec
Total Test time (real) = 100.00 sec
"""


class TestCosts(unittest.TestCase):
    def test_times_takes_name_and_longest_seconds(self):
        self.assertEqual(test_costs.times(OUTPUT), {
            "a short one": 0.40, "long: [with] brackets, ends with a dot.": 90.0, "left out (needs data)": 0.32})

    def test_render_lists_long_tests_longest_first_under_the_hash_of_the_name(self):
        text = test_costs.render({"b": 31.4, "a": 700.0, "short": 29.0}, 30.0, "made up")
        lines = [line for line in text.splitlines() if line.startswith("set(")]
        key = hashlib.md5(b"a").hexdigest()
        self.assertEqual(lines[0], f"set(openmoo2_cost_{key} 700)  # a")
        self.assertEqual(len(lines), 2)
        self.assertNotIn("short", text)


if __name__ == "__main__":
    unittest.main()
