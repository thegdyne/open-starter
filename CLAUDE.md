# CLAUDE.md

Instructions for coding agents. `AGENTS.md` is a symlink to this file, so Codex reads the same.
How work is done on this repo is in [CONTRIBUTING.md](CONTRIBUTING.md).

## Build, test, validate

macOS:

```bash
git submodule update --init --recursive
cmake -B Builds -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build Builds --config Release
ctest --test-dir Builds --output-on-failure
./Builds/Tests "[midi]"
pluginval --strictness-level 10 --validate "Builds/Pamplejuce_artefacts/Release/VST3/<PRODUCT_NAME>.vst3"
scripts/build-local.sh
```

`scripts/build-local.sh` builds the AU and VST3, installs them in `~/Library/Audio/Plug-Ins`
and runs `auval -strict` on the AU, reading its type, subtype and manufacturer from the
built bundle. By hand: `auval -strict -v aumf <PLUGIN_CODE> <PLUGIN_MANUFACTURER_CODE>`.

Linux, only through the build container (docs/LINUX.md):

```bash
scripts/quick-vst3.sh "[midi]"
scripts/run-in-container.sh ./build-linux/Tests
scripts/release.sh
```

Fix every compile warning. CI (`.github/workflows/build_and_test.yml`) runs the build, tests,
pluginval and auval on macOS for pull requests and pushes to `main`.

## Branches

One job, one branch, and every job has an end. Asked for on 31 December 2026, when 405 branches had built up.

1. **Look before starting.** `git fetch --prune`, then
   `git branch -r --no-merged origin/main --sort=-committerdate | head -5`. If a job there isn't finished, say so in one
   line and ask whether to finish it first. `*-next`, `results`, `test-results` and `linux-results` don't count.
2. **One branch for the whole job,** made from `main`. Each step is a commit on it, never a new branch. Never edit on
   `main` or a `-next` branch. Only a small fix or a change of wording can go straight to `main`.
3. **"It works" is the end of the job.** When the owner says so, finish it there and then: run the tests, merge to
   `main`, push, and delete the branch on GitHub and here. Don't start the next thing first.
4. **Not wanted? Close it too.** Write one line on what was tried and why it was dropped, then ask before deleting.
5. **Delete a branch only if all of it is in `main`:** `git merge-base --is-ancestor origin/<branch> origin/main`.
   Being inside another branch isn't enough. If it isn't in `main`, ask first.

New ideas in the middle of a job go in a note or an issue, not on a branch. An agent that isn't able to delete branches
on GitHub gives the owner the command, as part of finishing.

## Doc ownership

| File | Owner |
|---|---|
| `docs/SPEC.md`, `CLAUDE.md`, `AGENTS.md`, `CONTRIBUTING.md`, `.github/workflows/` | Humans. Agents don't edit them; propose the change in the PR description instead |
| `docs/ARCHITECTURE.md`, `docs/MIDI.md`, `docs/LINUX.md` | Agents. Describe the code and tools as they are; update them in the same PR as the change |
| `docs/CONTROLS.md` | Generated: `scripts/run-in-container.sh ./build-linux/Tests "[.write-controls-doc]"` |

History and decisions go in PRs and issues, not in docs.

Experiments on branches don't need SPEC changes. SPEC is updated in the PR that integrates the
behaviour, with human approval.

## Reviews

A review finding is either **blocking** (a bug, a test failure, a broken constraint) or a
**suggestion**. At most two AI review rounds on a PR, then escalate to a human.

Don't add process, rules or requirements unless a human asks for them.

## Panel check

Before a sketch is handed over, open it with `?check` and fix everything until it says all good.
