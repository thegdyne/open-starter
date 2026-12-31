# Working on this repo

A solo repo: `thegdyne` works on it with Claude Code and Codex. It is my own copy of the
[Peculiar Instruments plugin starter](https://github.com/peculiar-instruments/plugin-starter), kept separate so solo work needs no approvals. GitHub is the memory: anything said only in
a chat with an agent is lost to the next one, so if it matters it goes in an issue, a commit or a PR.

## Where things go

| Kind of thing | Goes in |
|---|---|
| A task or a bug | An issue (Task template) |
| A question for me to decide | An issue, labelled `needs-thegdyne` |
| A change | A branch, merged to `main` (below) |
| What the plugin does | `docs/SPEC.md` |
| How the code does it | `docs/ARCHITECTURE.md` |
| History and decisions | Issues, commits and PRs, not docs |

## Who edits what

`docs/SPEC.md`, `CLAUDE.md`, `AGENTS.md`, `CONTRIBUTING.md` and `.github/workflows/` are mine: I edit
them, and an agent proposes changes in its handoff or PR description. `docs/ARCHITECTURE.md`,
`docs/MIDI.md` and `docs/LINUX.md` are kept up to date by the agents. `docs/CONTROLS.md` is generated.

Try ideas on a branch freely; SPEC changes only when a behaviour is merged, in the same change.

## Changes

1. One branch for the whole job, off `main`, named for the plugin and the job (`<plugin>-<job>`). Its steps are
   commits, not more branches. The full rules are under Branches in [CLAUDE.md](CLAUDE.md).
2. Merge it to `main` when it builds, the tests pass and it has been tried in a host, then delete it. No PR or approval
   is needed; open one only if a CI run on the branch is wanted first.
3. A small fix can go straight to `main`.
4. Say in the commit or PR what changed and how it was tested.
5. A push to `main` runs the macOS build and tests. If it goes red, fixing it comes first.

## Reviews

Each finding is either blocking (a bug, a failing test, a broken constraint) or a suggestion.
After two rounds of AI review, I decide.

## Stopping partway

Leave a short handoff (done, next, open questions, how to test) in the issue or PR, and add
`needs-thegdyne` if something waits on me.

No new process, rules or requirements unless I ask for them.

## Starter releases

A starter release is a tag on `main`, `starter-<version>`, with a `CHANGELOG.md` heading of the same
version. `VERSION` is the plugin's own version, for whatever plugin is built from the starter: starter
changes leave it alone, so taking a starter release never changes a plugin's version.

No new process, rules or requirements unless I ask for them.
