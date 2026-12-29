# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Do the tests of the code word notice when one of its checks is missing (#2457)? Takes the checks out one after the
other, builds and expects red tests. The sources are put back at the end.

    py -3 -I without_checks.py BUILD_FOLDER        (a folder in which trial_word_tests was built)
"""
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
# What is missing, the file, the text that stands there once, and what comes in its place.
MISSING = [
    ("the guest does not look at the host's proof", "code_word.cpp",
     "body.size() != his_proof_.size() + kStreamHead ||\n        sodium_memcmp(body.data(), his_proof_.data(), his_proof_.size()) != 0 ||",
     "body.size() != his_proof_.size() + kStreamHead ||"),
    ("the host does not look at the guest's proof", "code_word.cpp",
     "!still->same(known_) ||\n        sodium_memcmp(body.data(), his_proof_.data(), his_proof_.size()) != 0)",
     "!still->same(known_))"),
    ("a bad point is taken", "code_word.cpp",
     "return crypto_scalarmult_ristretto255(out.data(), secret.data(), point.data()) == 0;",
     "(void)crypto_scalarmult_ristretto255(out.data(), secret.data(), point.data());\n    return true;"),
    ("both sides have the same role", "code_word.cpp",
     'kCaller = "openmoo2 guest", kCalled = "openmoo2 host"', 'kCaller = "openmoo2", kCalled = "openmoo2"'),
    ("an unanswered proof counts as a cut line", "code_word.cpp",
     "const bool wrong = calls_ && due_ == kCalledProof && known_.word();", "const bool wrong = false;"),
    ("another version is taken", "code_word.cpp",
     "if (body[0] != kWordVersion) {\n        refuse", "if (body[0] == 77) {\n        refuse"),
    ("wrong words of an address are not counted", "word_door.cpp", "++his.times;", ""),
    ("wrong tries of a word are not counted", "word_door.cpp", "++seat.wrong >= kWrongOfWord", "false"),
    ("a used word stays good", "word_door.cpp", "    seat.word.reset();  // it has done its work\n", ""),
    ("an address may take all places", "word_door.cpp", "|| of_address >= kMostUnprovenOfAddress", ""),
    ("a wrong word may be tried again and again", "word_door.cpp", "told_->why == End::wrong_word || ", ""),
]


def tests_pass(build: Path) -> bool:
    built = subprocess.run(["cmake", "--build", str(build), "--target", "trial_word_tests"], capture_output=True, text=True)
    if built.returncode != 0:
        sys.exit(f"does not build:\n{built.stdout[-3000:]}")
    return subprocess.run([str(build / "trial_word_tests")], capture_output=True).returncode == 0


def main() -> int:
    build = Path(sys.argv[1])
    not_noticed = 0
    for what, name, old, new in MISSING:
        path = HERE / name
        text = path.read_text(encoding="utf-8")
        if text.count(old) != 1:
            sys.exit(f"{what}: the text stands {text.count(old)} times in {name}")
        try:
            path.write_text(text.replace(old, new), encoding="utf-8", newline="\n")
            noticed = not tests_pass(build)
        finally:
            path.write_text(text, encoding="utf-8", newline="\n")
        not_noticed += not noticed
        print(f"{'noticed    ' if noticed else 'NOT NOTICED'} {what}", flush=True)
    if not tests_pass(build):
        sys.exit("red with all checks in place")
    return 1 if not_noticed else 0


if __name__ == "__main__":
    sys.exit(main())
