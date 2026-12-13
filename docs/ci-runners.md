# CI runners

The owner's self-hosted runner VMs (set up for the a4 project, OpenA4) **may be reused for this repo** (owner,
2026-12-13): as extra runner instances that register with `kejoat/open-moo2`, switched on by repository variables.
Until a variable is set, every job runs on GitHub-hosted runners (free for public repositories).

Source of truth for the kit: `ci/runner/README.md` (Linux) and `ci/runner/windows/README.md` (Windows) in the a4
repository (<https://github.com/kejoat/open-atrain4>), installed on the VMs under `/opt/open-atrain4/ci/runner` and
`C:\opena4-ci`.

## What exists

| VM (on the owner's TrueNAS) | OS | Runs |
|---|---|---|
| Linux runner VM | Ubuntu Server LTS, 16 vCPU, 32 GB | Linux jobs; ephemeral runners in fresh Docker containers (image has Python 3) |
| Windows runner VM | Windows Server (evaluation), 12 vCPU, 24 GB | Windows jobs; fresh runner folder per job, standard users |

- **Never for pull requests** (also not from forks): only pushes to `main`, nightly and manual runs of the repository
  itself. Fork PR workflows additionally need the owner's approval.
- **Safety design:** one job per runner (ephemeral, just-in-time registration); jobs run unprivileged; the
  registration token stays on the VM (readable only by root/SYSTEM), never in a repo, a secret store, a chat or a job;
  a firewall blocks the home network except router and DNS.
- **Maintenance:** daily unattended updates with a drain and a reboot in the early morning; on Linux the drain covers
  every `opena4-runner@*` instance, including the ones added for this repo.
- **The VMs stay until the owner says otherwise.** Agents never remove or reconfigure them; the owner does the VM steps.

## Reuse for open-moo2: steps for the owner

Prerequisite (done, issue #19): `.github/workflows/ci.yml` runs its `guard` and `tests` jobs on
`[self-hosted, linux, x64, openmoo2]` when the repository variable `USE_SELF_HOSTED` is `true` and on `ubuntu-latest`
otherwise; it has no `pull_request` trigger.

### 1. GitHub settings (once, in the browser)

1. `open-moo2` → **Settings** → **Actions** → **General** → *Approval for running fork pull request workflows from
   contributors* → **Require approval for all external contributors** → Save.
2. Give the existing Linux runner token access to this repo as well: your account → **Settings** → **Developer
   settings** → **Personal access tokens** → **Fine-grained tokens** → `opena4linux runner` → **Edit** → *Repository
   access* → add **`open-moo2`** → **Update**. Permissions stay *Administration: Read and write*. The token value does
   not change, so nothing has to be re-entered on the VM. (If GitHub asks you to regenerate it instead, store the new
   value on the VM exactly as in step 8 of the a4 Linux README; the a4 instances use the same file.)

### 2. Linux VM (SSH, as your admin user)

1. Add a third runner instance that serves this repo with a small memory share (the two a4 instances keep 14 GB each):

   The minimized Ubuntu Server has no text editor, so `systemctl edit` fails ("no editor available"); write the
   drop-in file directly instead (paste the whole block):

   ```bash
   sudo mkdir -p /etc/systemd/system/opena4-runner@3.service.d
   sudo tee /etc/systemd/system/opena4-runner@3.service.d/override.conf >/dev/null <<'EOF'
   [Service]
   Environment=OPENA4_REPO=kejoat/open-moo2
   Environment=OPENA4_LABELS=self-hosted,linux,x64,openmoo2
   Environment=OPENA4_MEMORY=3g
   Environment=OPENA4_JOBS=4
   EOF
   sudo systemctl daemon-reload
   systemctl cat opena4-runner@3 | tail -n 6
   ```

   The last command shows the four `Environment=` lines.
2. Start it and make it start at every boot:

   ```bash
   sudo systemctl enable --now opena4-runner@3
   journalctl -u opena4-runner@3 -n 20 --no-pager
   ```

   The log should end with `registered <host>-3-... waiting for a job`.
3. Check in GitHub: `open-moo2` → **Settings** → **Actions** → **Runners** shows one runner `<host>-3-…` as **Idle**.

### 3. Switch it on

`open-moo2` → **Settings** → **Secrets and variables** → **Actions** → tab **Variables** → **New repository
variable**: name `USE_SELF_HOSTED`, value `true`. Do this only when the runner shows *Idle* and the CI workflow exists.

**To switch off:** delete the variable `USE_SELF_HOSTED` **first** (otherwise new runs wait for a runner that is not
there), then `sudo systemctl disable --now opena4-runner@3`.

### Windows VM: later

The Windows kit (`setup.ps1`) creates every instance for `kejoat/open-atrain4`; `runner-loop.ps1` already has a
`-Repo` parameter, but `setup.ps1` cannot yet assign another repository per instance. That small kit change belongs
to the a4 project. It is only needed once this repo has Windows jobs (e.g. a Windows build of the remake); until then
Windows jobs run on GitHub-hosted runners.

## The CI workflow

`.github/workflows/ci.yml` runs on pushes to `main` and manual runs only (feature branches are verified locally).
Superseded runs on the same ref are cancelled. Jobs:

| Job | What |
|---|---|
| `changes` | docs-only change set (`*.md`, `docs/**`)? Then `tests` is skipped. Manual runs always count as code. |
| `guard (no game data)` | `scripts/ci/check_no_game_data.py` over the tracked files: game file extensions, `original/{cd,editions,install,image,capture}/`, `local/`, AI files (`CLAUDE.md`, `STATUS.md`, `.claude/`, `.mcp.json`), provenance words. Always runs. |
| `tests (python)` | `py_compile` of all `.py` files, then `unittest discover original/tools/tests` (Python 3.12). |
| `gate (required jobs)` | the **single required check**: green only if every other job succeeded or was skipped (docs-only `tests`). Failed or cancelled jobs are listed in the step summary. |

Read a run from the gate: its log lists `job=result` per job and the summary says `FAILED: guard` etc.; then open that
job. Actions are pinned to commit SHAs with the version in a comment. Run the guard locally with
`py -3 -I scripts/ci/check_no_game_data.py --verbose` (it checks what git tracks).

## CI design to carry over from a4

A `changes` job that lets docs-only change sets skip the heavy jobs, a single required **gate** job as the merge
verdict, integration batches with one CI run each, one merger at a time, reruns of failed jobs only, and a guard job
that rejects known game files.
