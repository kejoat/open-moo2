# CI runners

This repo shares the owner's self-hosted runner VMs with the a4 project (OpenA4) (owner, 2026-12-13). The a4 runner
kit serves **several repositories on demand** (a4 issue #470): every instance polls both repositories for queued jobs
and registers a just-in-time runner for the one that has demand, one job per runner. Switched on for this repo by the
repository variable `USE_SELF_HOSTED`; without it every job runs on GitHub-hosted runners (free for public
repositories).

Source of truth for the kit: `ci/runner/README.md` (Linux) and `ci/runner/windows/README.md` (Windows) in the a4
repository (<https://github.com/kejoat/open-atrain4>), installed on the VMs under `/opt/open-atrain4/ci/runner` and
`C:\opena4-ci`.

## What exists

| VM (on the owner's TrueNAS) | OS | Serves |
|---|---|---|
| Linux runner VM | Ubuntu Server LTS, 16 vCPU, 32 GB | instances 1 and 2 (14 GB each), **both repositories on demand** (`OPENA4_REPOS` in the template drop-in `/etc/systemd/system/opena4-runner@.service.d/multi-repo.conf`) |
| Windows runner VM | Windows Server (evaluation), 18 vCPU, 32 GB | instances 1-3, **both repositories on demand** (`setup.ps1 -Repos`, since 2026-12-13); open-moo2 Windows jobs use them since 2026-12-15 (`USE_SELF_HOSTED_WINDOWS=true`; the owner freed all runners while a4 is idle) |

- Labels: a4 jobs use `self-hosted,linux,x64,opena4` / `self-hosted,windows,x64,opena4`; this repo uses
  `self-hosted,linux,x64,openmoo2` / `self-hosted,windows,x64,openmoo2`.
- Changing a running loop: drain first (drain flag, remove idle registrations, change, restart the loops, remove the
  flag); a plain stop/start can kill a runner that is just receiving a job.
- Pick-up time: nothing is registered between jobs, so a job starts 10-70 s after it is queued (measured 2026-12-13).
  A registration that gets no job within 300 s is removed again; busy runners are never touched.
- **Never for pull requests** (also not from forks): only pushes to `main` and manual runs. Fork PR workflows need the
  owner's approval (repository setting).
- **Safety design:** one job per runner (ephemeral, just-in-time registration); jobs run unprivileged; the
  registration token stays on the VM (readable only by root/SYSTEM), never in a repo, a secret store, a chat or a job;
  a firewall blocks the home network except router and DNS. The token must include every served repository with
  *Administration: Read and write*.
- **Maintenance:** daily unattended updates with a drain and a reboot in the early morning.
- **Game data never runs on the VMs** (owner, 2026-12-13): tests that need the original game run on the owner's PC.
- The VMs stay until the owner says otherwise. Changes on a VM only when the owner asks; every change is reported.

## Which job runs where

Owner, 2026-12-27: what holds up a run goes to the owner's machines, everything else to GitHub, so that the machines are free for the
builds of the branches (they stand still while a CI job runs there).

| Job | Machine | Why |
|---|---|---|
| `linux-clang-sanitize` | Linux VM | the slowest: 25 to 62 min there, 81 to 132 on GitHub in one job; in three parts when `USE_SELF_HOSTED` is off ([below](#sanitizer-tests-in-three-parts)) |
| `windows-debug` | Windows VM | 41 to 66 min there, 50 to 86 on GitHub |
| `linux-gcc-debug`, `linux-gcc-release` | GitHub | 37 and 45 min there, beside the two above |
| light jobs, macOS, packages, branch builds, filling the cache | GitHub | nobody waits for them, or many run side by side |

Times of the CI runs of 2026-12-27 and 28, rounded; other builds ran beside them on our machines. The first landing run with this split
(2026-12-28) took 68 minutes: `linux-clang-sanitize` 62, `windows-debug` 66, `linux-gcc-debug` 37,
`linux-gcc-release` 45. Before, one run took 63 to 83 minutes with all four jobs on the VMs. Look at the times again when a job grows:
the longest one decides.

## Long tests first

ctest starts tests in the order of their numbers unless it knows their cost, and a fresh checkout knows none: the long ones then
start late, and at the end a few run while most cores wait (#2050). `tests/test_costs.cmake` lists the tests of 30 s and more with
their seconds; `tests/CMakeLists.txt` gives them the ctest property `COST`, so they start first, on every machine. No test is left
out or changed by it. A test without a line starts after the listed ones; a line of a test that is gone or renamed does nothing.

Renew the list when the times have changed (a few long tests are new, or a run ends with few tests at a time again):

```
py -3 -I scripts/ci/test_costs.py --run NUMBER     # a CI run; times of the two jobs on the owner's machines, three questions to GitHub
```

It takes the longer of the two times for each name. In a calculation with the times of the runs 52221489381 and 52255270431 (tests
side by side: 18 on Windows, 16 on Linux, no slowing down of each other counted) the tests take 25 to 26 min instead of 31 to 32 on
Windows and 31 to 33 min instead of 41 to 44 on Linux.

A test that takes many minutes by itself is split into cases that ctest runs side by side (`TEMPLATE_TEST_CASE_SIG` with the
number of the part, #2337): the end of a run then does not wait for one core. The parts walk exactly what the one case walked.
Done for eight long ones of the run 52431470487 (#2337, #2397: wrong clocks, the tall colony screen, mods switched on, the rules
windows, wide galaxies, many empires, the two walks of the kept games; up to 46 min in one case under the sanitizers).

The list goes stale with every new long test: it starts last. In that run the sanitizer job took 98 min, 8 of them to build
(99.9 % from the compiler cache) and 89.5 to test, 16 side by side, 1073 min of test time; at most two tests ran in the last
23 min, because three long new tests had no line and started 51 to 64 min late. Longest first, the same tests take 67 min, and
about 61 with the split cases. Then the sum counts: 19 tests of 10 min and more are two fifths of it.

No test may depend on how fast the machine is: up to 18 run side by side, and a test can stand still for seconds (#2435). So a test

- waits **until** something is there, with a limit far beyond it (`test::wait_until`, 60 s), and never looks after a fixed time;
- counts work by the processor's time of the program (`tests/work_time.hpp`), not by the clock;
- lets another program let go of a file at the first wait (`test::LetGoAtFirstWait`, `InsteadOfWaiting`), not after so many milliseconds;
- gives a time limit of ctest only to end a program that hangs. A debug build takes ten seconds to its first picture and a minute for a crash
  report on a machine that is full: the system reads its symbols (some hundred MB) for that. Players have no symbol file; their report is there in 0.2 s.

The Windows job builds with 16 compilers (`CMAKE_BUILD_PARALLEL_LEVEL`, was 10): one job of ours runs there at a time, and one compiler
takes 0.25 GB, the largest seen 0.53 GB, with 24 GB free during a run. The Linux machine has its own setting.

## Sanitizer tests in three parts

On GitHub's machines (4 cores) the tests of `linux-clang-sanitize` take about 100 minutes in one job. There they run in three jobs side
by side (#2496): part k takes every third test by its number (`ctest -I k,,3`). It holds for `build-branch.yml` and, when
`USE_SELF_HOSTED` is off, for `ci.yml`. On our own machine it stays one job, because parts would share its cores.

- **None is left out and none runs twice.** Every part writes down the names in the result file of ctest and the whole list of tests of
  its build (`scripts/ci/test_parts.py record`). The job "every test once" (`compare`) is red when a part or its list is missing or
  empty, when the parts differ in their commit or their list, or when the names of all parts together are not that list. The gate
  of `ci.yml` needs it.
- **Every part builds for itself.** Handing on one build would save machine time, which costs nothing, but nobody would be done sooner.
- **Every third is even enough.** With the times of three runs of 2026-12-29 and 30 the slowest part takes 38 to 48 minutes; a choice by the listed
  costs would take 38 to 42. The first run (2026-12-30): 33, 36 and 48 minutes instead of 99, the slowest on a machine that needed 1.7 times
  as long for the same tests; with the building, which found nothing in the cache, 108 minutes. No test needs another one before it (no `DEPENDS`, no fixtures); keep it so.
- One job, as before, when only some tests are wanted (`tests`) or none.

## Switch on / off

- **On:** `open-moo2` → Settings → Secrets and variables → Actions → Variables: `USE_SELF_HOSTED` = `true` (set
  2026-12-13).
- **Off:** delete the variable `USE_SELF_HOSTED` first (otherwise new runs wait for a self-hosted runner); the jobs
  then run on GitHub-hosted runners. Removing this repo from the kit: drop it from `OPENA4_REPOS` (see the a4 kit
  README).

## The CI workflow

`.github/workflows/ci.yml` (issues #19, #28): pushes to `main` that change only `**/*.md`, `docs/**` or `website/**`
start **no run at all** (owner rule 2026-12-16 as in a4 #381; run the game-data and game-text checks and the Python tests
locally before such a push). Documents that tests of the game read are the exception (#2508): the examples and pages in
`scripts/ci/tested_documents.txt` count as code, go to `main` with a batch and start a run. `scripts/ci/test_documents_list.py` finds
in the tests which documents they read and is red when the list misses one or holds an old one (a line with `!` takes out one file that no test reads); the paths at the top of `ci.yml` repeat it.
The jobs: `changes` (a push that changes only documents skips the tests and builds), `guard` (rejects
game files, the owner's original media folders, `local/`, AI/workflow files, provenance words and, in every commit up to the pushed one, files whose names say passwords or keys (the first part of `.gitignore`);
`scripts/ci/check_no_game_data.py`), `tests` (`py_compile`, `unittest discover original/tools/tests`, the layer check
`scripts/ci/check_layers.py` and the other rule checks in `scripts/ci`), `format` (clang-format 21), `linux` (build + ctest of `linux-gcc-debug`, `linux-gcc-release` (the build of the packages) and the ASan/UBSan preset
`linux-clang-sanitize`; [which job runs where](#which-job-runs-where)), `windows` (`windows-debug`, then
`openmoo2_reader_tests` alone from `windows-checked`: core, the readers of files and pictures with the optimiser on,
#1401), and the single required check **`gate (required jobs)`**: it
passes only if every other job succeeded or was skipped on purpose. Triggers: push to `main` and manual runs only.

Runner switches (repository variables): `USE_SELF_HOSTED=true` puts only `linux-clang-sanitize` on the shared Linux
runners (the light jobs `changes`, `guard`, `tests`, `format` and `gate` always run on GitHub-hosted `ubuntu-latest`, so they never
wait behind a C++ build, #60) (image with toolchain, cmake, ninja, sccache); `USE_SELF_HOSTED_WINDOWS=true` puts `windows` on the Windows VM
(labels `self-hosted,windows,x64,openmoo2`). Unset = GitHub-hosted runners (`ubuntu-24.04` / `windows-latest`). On
self-hosted runners sccache and the vcpkg caches stay on the runner's disk: the jobs point `local/cache` (Linux, a
symlink) or `OPENMOO2_LOCAL_DIR` (Windows) at the kit's per-repository cache volume or folder (`OPENA4_LOCAL_DIR`;
before 2026-12-15 the Linux job missed it and built every port from source); on hosted runners sccache uses the Actions
cache, and the finished libraries of vcpkg come from the cache that `build-branch.yml` saves after a push to `main`: one for each
system, because its presets use the same libraries, about 0.8 GB together. CI and the builds of branches only read it, under the same name
and in the same folder: what the run of a batch saves, no other branch can see (#2384). The name has the image of the machine in
it, because another compiler makes vcpkg build everything anew. `package.yml` keeps caches of its own.

## Building a branch on GitHub

`.github/workflows/build-branch.yml` builds and tests one branch on GitHub's own machines, started by hand or by a script:
`gh workflow run build-branch.yml --ref NAME -f branch=NAME -f presets=windows-checked,linux-gcc-debug`. Every preset gets a machine of its
own (4 cores, 16 GB), and many branches build side by side: the build machines above take one branch after the other. It is no part
of CI, holds nothing up and does not replace the run of an integration batch.

- **Start it on the branch itself** (`--ref NAME`), as above. A run can only write into the cache of the branch it was started on, and it
  reads that of `main` all the same. Started on `main`, only a setting would keep the built code from `main`'s cache. **Never enter a pull
  request** (`refs/pull/N/head` or its commit): strangers' code is not built here.
- **What is built is what is pushed.** The programs of `windows-checked` are kept for one day. That preset is built in a folder with
  a long name, so that the path of the sources inside the programs can be replaced by that of a worktree.
- **Compiler cache:** after a push to `main` that changes code the same workflow builds all presets of `main` without tests and
  fills the cache; branches only read it. GitHub keeps 10 GB for the whole repository. A branch whose headers are those of `main`
  compiles about 50 of 1400 files, one that changes a header of the rules (`sim/economy_rules.hpp` stands in 790 of them) more than 1100.
- **Branches that stand on a joined branch** (`join-*`, several branches put together before a batch) all have such changed headers (#2396).
  Build the joined branch once, started on itself (`--ref join-NAME -f branch=join-NAME -f presets=windows-checked,linux-gcc-debug`); it
  keeps its results of these two presets. Start the others on it, too (`--ref join-NAME -f branch=OTHER`), and they read them.
  GitHub shows them to no other branch, so neither `main` nor a package can get them. How much it saves depends on the branch (measured on
  2026-12-29, `windows-checked`, the time to compile): one small change took 6 minutes instead of 54, a changed header of one screen 39 and
  another branch 49, where 54 to 85 are usual; one that changes headers of the rules itself took 68 minutes with and without.
  One joined branch takes about 2 GB of the 10, so have one at a time, and remove its results when it is on `main` or dropped, or they
  push out those of `main`: `gh cache delete --all --ref refs/heads/join-NAME`.
- **Times and hits of `windows-checked`** (#1815, measured 2026-12-28): a branch build whose files were nearly all in the cache
  (1287 of 1327) took 16 minutes; two with 707 and 239 from the cache took 39 and 56 minutes. The caches of all presets do not fit
  together: 11.3 GB were in use on 2026-12-29, above the 10 GB that are kept, so GitHub removes entries.
- **Costs:** standard runners are
  [free of charge in public repositories](https://docs.github.com/en/billing/concepts/product-billing/github-actions) (read
  2026-12-27); larger ones are billed, never use them. The jobs are skipped in forks and when the repository is private.
- **Limits:** 20 jobs at the same time for the whole account, CI included; 6 hours for a job. `linux-clang-sanitize` with all its tests
  takes three of them.

## macOS: only whether it compiles

`.github/workflows/macos.yml` (#1371, ADR 0010) compiles everything with the preset `macos-clang-debug` on a hosted
machine, once a week, when started by hand, and when a push to `main` changes `vcpkg.json`, a recipe in
`cmake/vcpkg-ports` or the workflow itself (#2925); other pushes start nothing. Network play is left out there
([`building.md`](building.md)). It runs no test, keeps nothing (no cache, no artifact), has read rights
only and is not part of the gate: a red run holds nothing up. Its machine `macos-26` is a standard runner, which GitHub
gives to public repositories
[free of charge](https://docs.github.com/en/billing/concepts/product-billing/github-actions) (read 2026-12-26). The
larger ones (labels with `-large` or `-xlarge`) are billed for public repositories, too: never use them. The job is
skipped in forks, and when GitHub says that the repository is private.

## CI design carried over from a4

A `changes` job that lets docs-only change sets skip the heavy jobs, a single required **gate** job as the merge
verdict, integration batches with one CI run each, one merger at a time, reruns of failed jobs only, and a guard job
that rejects known game files.

## Integration batches and duplicate runs (#52)

Feature branches never run CI. Tested branches are merged into a side branch `int-batchNN` and checked with one run:

1. `git push origin int-batchNN`, then `gh workflow run ci.yml --ref int-batchNN` (the workflow also runs on a manual
   dispatch; there is no push trigger for side branches).
2. When the run is green (job `gate (required jobs)`), fast-forward `main` to exactly that SHA
   (`git push origin <green-sha>:main`); never push another commit to `main` without a green run on it. One exception (#2507): a commit
   that differs from the tested one in nothing but files below `website/`. So a change of the website may go to `main` at any time, and
   the batch is put on top of it without a second run. The checks that read the website (guard, the scripts in `scripts/ci`) are run
   again before that push. `docs/` is no part of this: many tests of the game read files there.
3. The push to `main` starts a run, too. Its `changes` job calls `scripts/ci/tested_before.py`, which asks the GitHub API (default
   `GITHUB_TOKEN`, permissions `contents: read` and `actions: read`) for an earlier run of `ci.yml` that came from
   `workflow_dispatch` on a branch named `int-batch*` and in which **every** job concluded `success`.
   - It tested the same commit: `format`, `linux`, `linux-parts`, `windows` and `tests` are skipped; `guard` still runs (it is cheap).
   - It tested a commit that differs from this one only below `website/` (every file compared, a renamed one under both names): the builds
     are skipped, `guard` and `tests` run. That no file of the build and no test of the game names anything below `website/` is itself a
     test (`scripts/ci/test_tested_before.py`).
   - Anything else (another file differs, other branch or event, a failed or skipped job, an API error) runs the full matrix.

   The gate says in its summary which of these it was.
   Manual runs never skip.
