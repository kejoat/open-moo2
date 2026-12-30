# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Was the pushed commit tested already? The job 'changes' of ci.yml asks this after a push to main (#52, #2507, docs/ci-runners.md).

Yes when a run of ci.yml that somebody started by hand on a branch int-batch* is green in every one of its jobs, and it tested
  - this commit itself: the outputs are dup=true, site=false; or
  - a commit that differs from this one in nothing but files below website/: dup=true, site=true. The builds and the tests of the game read
    nothing there (test_tested_before.py watches over that); guard and the Python checks, which do, run again on the pushed commit.
Everything else, every doubt and every error give dup=false: then the whole matrix runs. Only a push to main asks; manual runs never skip.
The landing script takes this file's name in ci.yml as the sign that a push to main knows the rule.

Run: python3 -I scripts/ci/tested_before.py, with GH_TOKEN and the GITHUB_* variables of a workflow. The exit code is always 0.
"""
import json
import logging
import os
import re
import subprocess
import sys

log = logging.getLogger("tested-before")
SITE = "website/"
RUNS = "actions/workflows/ci.yml/runs?event=workflow_dispatch&status=success&per_page=100"


def ask(path: str) -> dict:
    """One question to GitHub about this repository; it changes nothing."""
    r = subprocess.run(["gh", "api", f"repos/{os.environ['GITHUB_REPOSITORY']}/{path}"], capture_output=True, text=True, timeout=60, check=True)
    return json.loads(r.stdout)


def git(*args: str, cwd: str | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(["git", *args], cwd=cwd, capture_output=True, encoding="utf-8", errors="surrogateescape", timeout=300, check=False)


def only_website(tested: str, sha: str, cwd: str | None = None) -> bool:
    """The two commits differ in nothing outside website/. False when one of them cannot be read.
    Without the search for renames: a file moved from src/ to website/ would else stand there under its new name only."""
    if git("cat-file", "-e", tested + "^{commit}", cwd=cwd).returncode:
        git("fetch", "--quiet", "--no-tags", "origin", tested, cwd=cwd)  # its branch may be gone; the comparison says whether it came
    r = git("diff-tree", "-r", "-z", "--name-only", "--no-renames", tested, sha, cwd=cwd)
    return r.returncode == 0 and all(name.startswith(SITE) for name in r.stdout.split("\0") if name)


def whole(run: dict) -> bool:
    """A finished, green run by hand on int-batch* in which no job was red, cancelled or skipped."""
    if (run["event"], run["conclusion"]) != ("workflow_dispatch", "success") or not (run["head_branch"] or "").startswith("int-batch"):
        return False
    answer = ask(f"actions/runs/{run['id']}/jobs?per_page=100")
    jobs = answer["jobs"]
    return 0 < len(jobs) == answer["total_count"] and all(j["conclusion"] == "success" for j in jobs)


def tested(sha: str, cwd: str | None = None) -> tuple[int, str] | None:
    """The run that counts for this commit and the commit it tested: one of exactly this commit first, then the newest of the others."""
    for run in ask(f"{RUNS}&head_sha={sha}")["workflow_runs"]:
        if run["head_sha"] == sha and whole(run):
            return run["id"], sha
    for run in ask(RUNS)["workflow_runs"]:
        head = run["head_sha"]
        if re.fullmatch(r"[0-9a-f]{40}", head) and (run["head_branch"] or "").startswith("int-batch") and only_website(head, sha, cwd) and whole(run):
            return run["id"], head
    return None


def main() -> int:
    logging.basicConfig(level=logging.INFO, format="%(message)s", stream=sys.stdout)
    found, sha = None, os.environ.get("GITHUB_SHA", "")
    if sha and (os.environ.get("GITHUB_EVENT_NAME"), os.environ.get("GITHUB_REF")) == ("push", "refs/heads/main"):
        try:
            found = tested(sha)
        except Exception as e:  # whatever it is: without an answer everything runs
            log.info("the earlier runs cannot be read, everything runs: %s: %s", type(e).__name__, e)
    if found:
        log.info("run %s (integration batch) passed all its jobs on %s", found[0], found[1])
    else:
        log.info("no earlier run counts for %s", sha or "this commit")
    site = bool(found) and found[1] != sha
    if site:
        log.info("%s differs from it only in %s: the guard and the Python checks run again, builds and tests of the game do not", sha, SITE)
    if output := os.environ.get("GITHUB_OUTPUT"):
        with open(output, "a", encoding="utf-8") as f:
            f.write(f"dup={str(bool(found)).lower()}\nsite={str(site).lower()}\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
