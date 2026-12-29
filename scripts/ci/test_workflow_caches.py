# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The caches of the server's workflows: a changed recipe of a library (cmake/vcpkg-ports) needs a new cache, and what main
saved is found by the checks of a batch and by the builds of branches (#2384)."""
import re
import unittest
from pathlib import Path

WORKFLOWS = Path(__file__).resolve().parents[2] / ".github" / "workflows"


def library_steps(workflow, action):
    """The steps of a workflow that restore or save (action) the libraries of vcpkg: (condition, paths, keys) for each."""
    found, step = [], []
    for line in (WORKFLOWS / workflow).read_text(encoding="utf-8").splitlines() + ["      - "]:
        if not line.startswith("      - "):
            step.append(line.strip())
            continue
        if any(x.startswith(f"uses: actions/cache/{action}@") for x in step) and any(x.startswith("key: vcpkg-") for x in step):
            condition = next((x[4:] for x in step if x.startswith("if: ")), "")
            at = next(i for i, x in enumerate(step) if x.startswith("key: "))
            paths = step[step.index("path: |") + 1:at]
            keys = [step[at][5:]] + [x for x in step[at + 1:] if x.startswith("vcpkg-")]
            found.append((condition, paths, keys))
        step = []
    return found


class WorkflowCachesTest(unittest.TestCase):
    def test_a_batch_finds_the_libraries_that_main_saved(self):
        # GitHub finds a cache only with the same path and the same beginning of the key.
        saved = library_steps("build-branch.yml", "save")
        self.assertEqual(len(saved), 1)
        _, path, (key,) = saved[0]
        readers = library_steps("build-branch.yml", "restore") + library_steps("ci.yml", "restore")
        self.assertEqual(len(readers), 3)  # branch builds, CI on Linux, CI on Windows
        for _, its_path, keys in readers:
            with self.subTest(keys=keys):
                self.assertEqual(its_path, path)
                self.assertEqual(keys[0], key)
                for beginning in keys[1:]:
                    self.assertTrue(key.startswith(beginning), beginning)
        self.assertNotIn("matrix.preset", key)  # one for each system, not one for each preset
        self.assertIn("steps.image.outputs.version", key)

    def test_only_main_saves_libraries(self):
        self.assertEqual(library_steps("ci.yml", "save"), [])
        for condition, _, _ in library_steps("build-branch.yml", "save"):
            self.assertTrue(condition.startswith("github.event_name == 'push' && "), condition)
        # and main is the only branch whose push starts that workflow
        self.assertIn("\n  push:\n    branches: [main]\n", (WORKFLOWS / "build-branch.yml").read_text(encoding="utf-8"))

    def test_only_main_and_a_joined_branch_for_itself_keep_compiled_files(self):
        # A run writes under the branch it was started on; GitHub shows that to runs of the same branch only, main's to all.
        modes = {file.name: [line.strip() for line in file.read_text(encoding="utf-8").splitlines() if "READ_WRITE" in line]
                 for file in WORKFLOWS.glob("*.yml")}
        self.assertEqual([name for name, lines in modes.items() if lines], ["build-branch.yml"])
        text = " ".join((WORKFLOWS / "build-branch.yml").read_text(encoding="utf-8").split())
        self.assertEqual(text.count("READ_WRITE"), 1)
        self.assertIn("SCCACHE_GHA_RW_MODE: ${{ (github.event_name == 'push' || (startsWith(github.ref, 'refs/heads/join-') && "
                      "github.ref == format('refs/heads/{0}', inputs.branch) && ", text)

    def test_a_run_only_ends_another_one_started_on_the_same_branch(self):
        self.assertIn("\n  group: build-${{ github.ref }}-${{ inputs.branch || 'cache' }}-${{ inputs.presets }}\n",
                      (WORKFLOWS / "build-branch.yml").read_text(encoding="utf-8"))

    def test_keys_of_the_library_caches_know_our_recipes(self):
        keys = [(file.name, line.strip()) for file in sorted(WORKFLOWS.glob("*.yml"))
                for line in file.read_text(encoding="utf-8").splitlines() if re.match(r"\s*key: vcpkg-", line)]
        self.assertGreater(len(keys), 0)
        for name, key in keys:
            with self.subTest(workflow=name, key=key):
                self.assertIn("hashFiles('vcpkg.json', 'cmake/**')", key)


if __name__ == "__main__":
    unittest.main()
