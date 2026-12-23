# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of check_license_headers.py and check_cla.py with synthetic files."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_cla  # noqa: E402
import check_license_headers as chk  # noqa: E402

CPP_HEAD = "// SPDX-License-Identifier: AGPL-3.0-only\n// SPDX-FileCopyrightText: 2026 kejo.at\n"
PY_HEAD = "# SPDX-License-Identifier: AGPL-3.0-only\n# SPDX-FileCopyrightText: 2026 kejo.at\n"


class HeaderTest(unittest.TestCase):
    def run_check(self, files: dict[str, str], fix: bool = False) -> tuple[list[str], Path]:
        """Runs the check on a temporary tree."""
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        for name, text in files.items():
            path = root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(text.encode("utf-8"))
        return chk.check(root, fix=fix, files=list(files)), root

    def test_ok(self):
        problems, _ = self.run_check({"a/x.cpp": CPP_HEAD + "int x;\n", "y.py": PY_HEAD + "x = 1\n"})
        self.assertEqual(problems, [])

    def test_missing_reports_file_and_line(self):
        problems, _ = self.run_check({"a/x.cpp": "int x;\n"})
        self.assertEqual(len(problems), 1)
        self.assertIn("a/x.cpp", problems[0])
        self.assertIn("SPDX-License-Identifier: AGPL-3.0-only", problems[0])

    def test_second_line_only(self):
        problems, _ = self.run_check({"x.cpp": "// SPDX-License-Identifier: AGPL-3.0-only\nint x;\n"})
        self.assertIn("SPDX-FileCopyrightText", problems[0])
        self.assertNotIn("SPDX-License-Identifier", problems[0])

    def test_shebang_and_encoding_stay_first(self):
        text = "#!/usr/bin/env python3\n# -*- coding: utf-8 -*-\n" + PY_HEAD + "x = 1\n"
        problems, _ = self.run_check({"t.py": text})
        self.assertEqual(problems, [])
        problems, _ = self.run_check({"t.py": "#!/usr/bin/env python3\nx = 1\n"})
        self.assertEqual(len(problems), 1)

    def test_out_of_scope(self):
        problems, _ = self.run_check(
            {"original/cd/x.cpp": "x", "src/a.inc": "x", "README.md": "x", "data/a.json": "{}"}
        )
        self.assertEqual(problems, [])

    def test_cmake_and_rules(self):
        problems, _ = self.run_check({"CMakeLists.txt": "project(x)\n", "d/a.rules": "openmoo2-rules 1\n"})
        self.assertEqual(len(problems), 2)

    def test_fix_inserts_after_shebang_keeps_crlf(self):
        _, root = self.run_check({"s.sh": "#!/bin/sh\r\necho\r\n", "f.cpp": "int x;\n"}, fix=True)
        self.assertEqual(
            (root / "s.sh").read_bytes().decode(),
            "#!/bin/sh\r\n# SPDX-License-Identifier: AGPL-3.0-only\r\n# SPDX-FileCopyrightText: 2026 kejo.at\r\necho\r\n",
        )
        self.assertEqual((root / "f.cpp").read_text(), CPP_HEAD + "int x;\n")
        self.assertEqual(chk.check(root, files=["s.sh", "f.cpp"]), [])

    def test_license_hash(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self.assertIn("missing", chk.license_problem(root))
            (root / "LICENSE").write_text("GNU AFFERO", encoding="utf-8")
            self.assertIn("differs", chk.license_problem(root))

    def test_repo_license_is_official(self):
        self.assertIsNone(chk.license_problem(chk.repo_root()))


class ClaTest(unittest.TestCase):
    def test_owner_exempt(self):
        self.assertIsNone(check_cla.problem("kejoat", ""))

    def test_missing_line(self):
        self.assertIn("no agreement line", check_cla.problem("someone", "Fixes a bug"))
        self.assertIn("no agreement line", check_cla.problem("someone", None))

    def test_wrong_version(self):
        self.assertIsNotNone(check_cla.problem("someone", "I agree to the OpenMOO2 CLA 0.9 (CLA.md)"))

    def test_individual_line(self):
        body = "Text\r\n\r\n> I agree to the OpenMOO2 CLA 1.0 (CLA.md)\r\n"
        self.assertIsNone(check_cla.problem("someone", body))

    def test_entity_line(self):
        body = "I agree to the OpenMOO2 CLA-entity 1.0 (CLA-entity.md), entity: Example Ltd"
        self.assertIsNone(check_cla.problem("someone", body))
        self.assertIsNotNone(check_cla.problem("someone", body.replace("Example Ltd", "")))


if __name__ == "__main__":
    unittest.main()
