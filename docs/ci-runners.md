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
| Windows runner VM | Windows Server (evaluation), 12 vCPU, 24 GB | instances 1-3, **both repositories on demand** (`setup.ps1 -Repos`, since 2026-12-13); open-moo2 Windows jobs use them once a `USE_SELF_HOSTED_WINDOWS` switch exists in the workflow |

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

## Switch on / off

- **On:** `open-moo2` → Settings → Secrets and variables → Actions → Variables: `USE_SELF_HOSTED` = `true` (set
  2026-12-13).
- **Off:** delete the variable `USE_SELF_HOSTED` first (otherwise new runs wait for a self-hosted runner); the jobs
  then run on GitHub-hosted runners. Removing this repo from the kit: drop it from `OPENA4_REPOS` (see the a4 kit
  README).

## The CI workflow

`.github/workflows/ci.yml` (issues #19, #28): `changes` (docs-only pushes skip the tests and builds), `guard` (rejects
game files, the owner's original media folders, `local/`, AI/workflow files and provenance words;
`scripts/ci/check_no_game_data.py`), `tests` (`py_compile`, `unittest discover original/tools/tests`, the layer check
`scripts/ci/check_layers.py`), `linux` (build + ctest of `linux-gcc-debug` and the ASan/UBSan preset
`linux-clang-sanitize`), `windows` (`windows-debug`), and the single required check **`gate (required jobs)`**: it
passes only if every other job succeeded or was skipped on purpose. Triggers: push to `main` and manual runs only.

Runner switches (repository variables): `USE_SELF_HOSTED=true` puts `guard`, `tests` and `linux` on the shared Linux
runners (image with toolchain, cmake, ninja, sccache); `USE_SELF_HOSTED_WINDOWS=true` puts `windows` on the Windows VM
(labels `self-hosted,windows,x64,openmoo2`). Unset = GitHub-hosted runners (`ubuntu-24.04` / `windows-latest`). On
self-hosted runners sccache and the vcpkg caches stay on the runner's disk; on hosted runners sccache uses the Actions
cache and the vcpkg binary cache is restored/saved with `actions/cache`.

## CI design carried over from a4

A `changes` job that lets docs-only change sets skip the heavy jobs, a single required **gate** job as the merge
verdict, integration batches with one CI run each, one merger at a time, reruns of failed jobs only, and a guard job
that rejects known game files.
