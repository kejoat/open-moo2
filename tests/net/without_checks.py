# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Do the tests of the code word notice when one of its checks is missing (#2457)? Takes the checks out one after the
other, builds and expects red tests. The sources are put back at the end.

    py -3 -I without_checks.py BUILD_FOLDER [line]        (built with -DOPENMOO2_NET_ALONE=ON; line: those of the library)
"""
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parents[2] / "src/net/src"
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
    ("another end after the guest's proof is no wrong word", "code_word.cpp",
     "end_ = guessed ? WordEnd::wrong_word : why;", "(void)guessed;\n        end_ = why;"),
    ("a new call while the proof is open", "word_door.cpp",
     "    if (told_->line != nullptr) {  // first: it may just be waiting for the answer to his proof, and that counts\n"
     "        told_->line->close();\n    }\n", ""),
    ("a secret clears the wrong words of its address", "word_door.cpp",
     "    seat.word.reset();  // it has done its work\n", "    seat.word.reset();\n    wrong_.erase(visitor.from.device);\n"),
    ("newcomers come in before the waiting packets are read", "word_door.cpp",
     "std::unique_ptr<Connection> WordHost::accept() {\n", "std::unique_ptr<Connection> WordHost::accept() {\n    let_visitors_in();\n"),
    ("whoever comes back may be sent away for a stranger", "word_door.cpp", "++sure[*seat] <= kSureOfSeat", "false"),
    ("all lines of a seat are safe", "word_door.cpp", "++sure[*seat] <= kSureOfSeat", "++sure[*seat] <= 1000"),
    ("any address gives way", "word_door.cpp", "if (lines.size() == most) {", "if (most > 0) {"),
    ("the shut-out is not asked at the proof", "word_door.cpp",
     "(!known || known->word()) && shut_out(his->from.device, name)",
     "(!known || known->word()) && his->line->used().size == 0 && shut_out(his->from.device, name)"),
    ("wrong words shut out a secret, too", "word_door.cpp", "(!known || known->word()) && shut_out", "shut_out"),
    ("an address that is shut out is heard", "word_door.cpp", "                his->line->refuse(WordEnd::busy);\n", ""),
    ("a closed offer looks like a used one", "word_door.cpp", "            seat.closed = true;\n", ""),
    ("any secret out of a file is taken", "code_word.cpp",
     "return size == secret.value.size() && sodium_is_zero(secret.value.data(), size) == 0 && !names_word(name);", "return true;"),
    ("the called side forgets what it said before the proof", "code_word.cpp",
     "    proven_ = true;\n    send_waiting();\n}\n\nvoid ProvenConnection::send_waiting", "    proven_ = true;\n}\n\nvoid ProvenConnection::send_waiting"),
    ("another version is taken", "code_word.cpp",
     "if (body[0] != kWordVersion) {\n        refuse", "if (body[0] == 77) {\n        refuse"),
    ("wrong words of an address are not counted", "word_door.cpp", "++his.words;", ""),
    ("secrets of other games count as wrong words", "word_door.cpp", "if (!names_word(used.name)) {", "if (false) {"),
    ("secrets of other games are heard without end", "word_door.cpp", "++his.secrets;", ""),
    ("wrong tries of a word are not counted", "word_door.cpp", "        ++seat.wrong;\n", ""),
    ("a used word stays good", "word_door.cpp", "    seat.word.reset();  // it has done its work\n", ""),
    ("a wrong word may be tried again and again", "word_door.cpp", "told_->why == WordEnd::wrong_word || ", ""),
    ("people of other homes stay at the door", "word_door.cpp",
     "    std::erase_if(visitors_, [most](const auto& visitor) { return !within(visitor->from.reach, most); });\n", "    (void)most;\n"),
    ("every address counts as one at home", "word_door.cpp", "four.reach = reach_of(address);", "four.reach = Reach::home;"),
]
# The same for the library's line, with the tests [end].
MISSING_LINE = [
    ("the end of a line has no limit", "library_line.cpp",
     "        SteamAPI_ISteamNetworkingUtils_GetLocalTimestamp(utils()) < l.until) {", "        l.until != 0) {"),
    ("closed lines are not limited", "library_line.cpp", "if (all.size() >= kMostLeaving) {", "if (all.size() >= 100000) {"),
    ("the port closes with the last line at once", "library_line.cpp", ".door = std::move(door)", ".door = {}"),
    ("the host cannot open again", "library_line.cpp", "&& !door->takes_new) {", "&& false) {"),
]
# More of them where OPENMOO2_NETWORK_TESTS is set, on GitHub only: their tests use an address that others reach.
MISSING_NETWORK = [
    ("whoever is too far away is let in", "library_line.cpp",
     "if (!within(reach_of(bytes_of(news->m_info.m_addrRemote)), door->second->way.reach)) {", "if (false) {"),
    ("any address is called", "library_line.cpp", "!within(reach_of(bytes_of(there)), way_.reach)", "false"),
    ("the port may be open everywhere", "library_line.cpp", "if (!may_listen_on(way_.address, way_.reach)) {", "if (false) {"),
    ("the open port does not hear that fewer may come", "library_line.cpp", "    door_->way.reach = most;\n", ""),
]


def tests_pass(build: Path, target: str, which: list[str]) -> bool:
    built = subprocess.run(["cmake", "--build", str(build), "--target", target], capture_output=True, text=True)
    if built.returncode != 0:
        sys.exit(f"does not build:\n{built.stdout[-3000:]}")
    return subprocess.run([str(build / "tests" / target), *which], capture_output=True, env={**os.environ, "OPENMOO2_LINE_TESTS": "1"}).returncode == 0


def main() -> int:
    build = Path(sys.argv[1])
    line = sys.argv[2:] == ["line"]
    network = line and bool(os.environ.get("OPENMOO2_NETWORK_TESTS"))
    tests = ("net_alone_tests", [("[end],[network],[places]" if network else "[end]") if line else "[word]"])
    not_noticed = 0
    for what, name, old, new in MISSING_LINE + (MISSING_NETWORK if network else []) if line else MISSING:
        path = HERE / name
        text = path.read_text(encoding="utf-8")
        if text.count(old) != 1:
            sys.exit(f"{what}: the text stands {text.count(old)} times in {name}")
        try:
            path.write_text(text.replace(old, new), encoding="utf-8", newline="\n")
            noticed = not tests_pass(build, *tests)
        finally:
            path.write_text(text, encoding="utf-8", newline="\n")
        not_noticed += not noticed
        print(f"{'noticed    ' if noticed else 'NOT NOTICED'} {what}", flush=True)
    if not tests_pass(build, *tests):
        sys.exit("red with all checks in place")
    return 1 if not_noticed else 0


if __name__ == "__main__":
    sys.exit(main())
