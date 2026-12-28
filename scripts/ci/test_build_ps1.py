# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of functions of build.ps1, run in every PowerShell of this Windows computer (skipped elsewhere)."""
import os
import shutil
import subprocess
import unittest
from pathlib import Path

BUILD = Path(__file__).resolve().parents[2] / "build.ps1"
SHELLS = [s for s in ("powershell", "pwsh") if shutil.which(s)]

# Defines the functions of build.ps1 without running the script.
LOAD = """$ErrorActionPreference = 'Stop'
$ast = [Management.Automation.Language.Parser]::ParseFile('{path}', [ref]$null, [ref]$null)
foreach ($f in $ast.FindAll({{ $args[0] -is [Management.Automation.Language.FunctionDefinitionAst] }}, $true)) {{
    Invoke-Expression $f.Extent.Text
}}
"""


def run(shell, script):
    """The words that `script` prints after the functions are defined."""
    command = LOAD.format(path=str(BUILD).replace("'", "''")) + script
    done = subprocess.run([shell, "-NoProfile", "-NonInteractive", "-Command", command], capture_output=True, text=True,
                          timeout=120, creationflags=subprocess.CREATE_NO_WINDOW)
    if done.returncode != 0:
        raise AssertionError(f"{shell} ended with {done.returncode}: {done.stderr}")
    return done.stdout.split()


@unittest.skipUnless(os.name == "nt" and SHELLS, "needs Windows with PowerShell")
class BuildScript(unittest.TestCase):
    def test_a_line_with_an_empty_value_removes_no_variable(self):
        script = ("$env:OM2_KEPT = 'kept'; Set-VsVariables @('OM2_KEPT=', 'OM2_NEW=a=b'); "
                  "\"$env:OM2_KEPT\"; \"$env:OM2_NEW\"")
        for shell in SHELLS:
            with self.subTest(shell=shell):
                self.assertEqual(run(shell, script), ["kept", "a=b"])

    def test_only_a_long_folder_gets_the_sentence(self):
        script = ("\"$([bool](Get-LongFolderWarning ('C:\\' + 'a' * 57)))\"; "
                  "\"$([bool](Get-LongFolderWarning ('C:\\' + 'a' * 58)))\"")
        for shell in SHELLS:
            with self.subTest(shell=shell):
                self.assertEqual(run(shell, script), ["False", "True"])


if __name__ == "__main__":
    unittest.main()
