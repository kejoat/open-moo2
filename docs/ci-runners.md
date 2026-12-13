# CI runners

This repo has no CI yet. This page records the owner's existing runner setup so a later CI design can reuse what
worked. **The self-hosted runners below are registered to the a4 repository (OpenA4) only. Using them for this repo is
an owner decision** (it needs its own registration token, repo variables and a workflow written for it).

Source of truth for the kit: `C:\Repository\game-a4networks\ci\runner\README.md` (Linux) and
`ci\runner\windows\README.md` (Windows), plus a4's `docs/building.md`, section "Continuous integration".

## What exists (a4 project, as of 2026-12-13)

| VM (on the owner's TrueNAS) | OS | Runs |
|---|---|---|
| Linux runner VM | Ubuntu Server LTS, 16 vCPU, 32 GB | Linux jobs; ephemeral runners in fresh Docker containers |
| Windows runner VM | Windows Server (evaluation), 12 vCPU, 24 GB | Windows jobs; fresh runner folder per job, standard users |

- **Switched on per OS** by repository variables (a4: `USE_SELF_HOSTED` for Linux, `USE_SELF_HOSTED_WINDOWS` for
  Windows). Without the variable every job runs on GitHub-hosted runners. To switch a VM off, delete the variable
  **first**, otherwise new runs wait for a runner that is not there.
- **Hybrid split:** only the slowest jobs (the sanitizer builds, about 40-50 min on the VMs vs 55-85 min hosted) run
  self-hosted; debug builds, packaging and the small jobs (guard, format, website) stay on GitHub-hosted runners and
  run in parallel. The slowest job sets the run time.
- **Never for pull requests** (also not from forks): only pushes to `main`, nightly and manual runs of the repository
  itself. Fork PR workflows additionally need the owner's approval.
- **Safety design:** one job per runner (ephemeral, just-in-time registration); jobs run unprivileged; the
  registration token stays on the VM (readable only by root/SYSTEM), never in a repo, a secret store, a chat or a job;
  a firewall blocks the home network except router and DNS; caches (compiler, package manager) are the remaining
  risk and can be cleared.
- **Maintenance:** daily unattended updates with a drain (no new jobs, running jobs finish) and a reboot in the early
  morning.
- **The VMs stay until the owner says otherwise.** Agents never remove or reconfigure them on their own.

## If this repo gets CI

Carry over the a4 lessons (skill `dos-game-re`, `references/agent-workflow.md`): a `changes` job that lets docs-only
change sets skip the heavy jobs, a single required **gate** job as the merge verdict, integration batches with one CI
run each, one merger at a time, reruns of failed jobs only, and a guard job that rejects known game files.
