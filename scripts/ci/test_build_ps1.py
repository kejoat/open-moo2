# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of functions of build.ps1 and build-installer.ps1, run in every PowerShell of this Windows computer (skipped elsewhere)."""
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build.ps1"
INSTALLER = ROOT / "packaging/windows/build-installer.ps1"
SHELLS = [s for s in ("powershell", "pwsh") if shutil.which(s)]

# Defines the functions of a script without running it.
LOAD = """$ErrorActionPreference = 'Stop'
$ast = [Management.Automation.Language.Parser]::ParseFile('{path}', [ref]$null, [ref]$null)
foreach ($f in $ast.FindAll({{ $args[0] -is [Management.Automation.Language.FunctionDefinitionAst] }}, $true)) {{
    Invoke-Expression $f.Extent.Text
}}
"""


def run(shell, script, file=BUILD):
    """The words that `script` prints after the functions are defined."""
    command = LOAD.format(path=str(file).replace("'", "''")) + script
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

    def test_python_is_found_where_its_setup_puts_it(self):
        # python on PATH; only the stand-in of Windows and the launcher py, which is the usual setup; nothing at all
        cases = {("real/python.exe", "py/py.exe"): "python.exe", ("WindowsApps/python.exe", "py/py.exe"): "py.exe -3",
                 ("py/py.exe",): "py.exe -3", ("WindowsApps/python.exe",): "not found"}
        for files, expected in cases.items():
            with tempfile.TemporaryDirectory(prefix="openmoo2 python ") as folder:
                for file in files:
                    (Path(folder) / file).parent.mkdir()
                    (Path(folder) / file).write_bytes(b"MZ")
                path = ";".join(str((Path(folder) / file).parent) for file in files)
                script = (f"$env:PATH = '{path}'; try {{ $p = @(Get-PythonCall) }} catch {{ 'not found'; exit 0 }}; "
                          "$p[0] = Split-Path -Leaf $p[0]; \"$p\"")
                for shell in SHELLS:
                    with self.subTest(shell=shell, files=files):
                        self.assertEqual(" ".join(run(shell, script, INSTALLER)), expected)


if __name__ == "__main__":
    unittest.main()
