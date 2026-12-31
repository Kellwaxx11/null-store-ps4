# Working on NULL_store

Instructions for AI coding agents (Claude Code, Codex and others) and for the people using them. Read this file before changing anything. [CONTRIBUTING.md](CONTRIBUTING.md) describes the same process for people.

NULL_store is a homebrew store for PS4 consoles running HEN, written in C++17 and C11. One package holds the store (`NULL00001`) and an optional background (BG) worker (`NULL00003`) that keeps downloads running after the store closes.

## Rules that always apply

- **Pull requests go to `dev`.** `main` holds releases, and only the maintainer merges into it. GitHub preselects `main`, so set the base yourself.
- Start each change on a new branch from an up-to-date `dev`. Never commit directly to `dev` or `main`.
- Commit, push and open pull requests only when the person you work for asks for it. Show them the pull request title and description first.
- Keep one topic per pull request. Leave unrelated formatting, renames and refactors out.
- Say what you tested and how. Never state that something works on a console unless a person ran it on one. Host tests do not prove console behaviour.
- Never commit compiled packages (`.pkg`), `eboot.bin`, `build/`, `dist/`, the toolchain, API keys, console identifiers or logs with private data.
- Leave version numbers, `RELEASE_NOTES.md` and `SHA256SUMS.txt` alone unless the maintainer asked for a release.

## Where things are

| Path | Contents |
| --- | --- |
| `src/app/Application.cpp` | Main loop and controller input |
| `src/ui/` | Screens (`StoreView`), state (`StoreState`), translations (`I18n`) |
| `src/download_manager.*` | The queue and its worker threads. It runs inside the store or inside the BG worker |
| `src/download_queue.h`, `src/queue_store.h` | Saved queue format and safe file writes |
| `src/torrent/`, `src/torrent.h` | Torrent engine in C, independent of the rest of the app |
| `src/debrid.*` | Debrid services |
| `src/service_*` | BG worker: server, client, protocol, log |
| `src/installer*` | Package installation |
| `tests/`, `tests/tests.mk` | Host tests and how they are built |

[BUILDING.md](BUILDING.md) has the full source layout, requirements and build commands.

## Make the change

1. Read the code around the problem and find the cause before editing.
2. For a bug, write a test that fails without the fix. For a feature, write a test for its behaviour. C++ and C tests are added to `tests/tests.mk`. Python tests named `tests/test_*.py` are found automatically.
3. Match the style of the file you are in. Prefer a small fix to a rewrite.
4. Update the documents the change affects: `docs/CHANGELOG.md` under `[Unreleased]` for anything a user notices, `README.md` for controls and instructions, `TESTING.md` for new console checks.

### Compatibility to keep

- **Worker protocol.** The store and the worker can be different builds. In `src/service_protocol.h`, only add command numbers. Never reuse or renumber one. An older worker must be able to refuse a new command without breaking the queue.
- **Saved queue.** `downloads.tsv` has 13 fields per row and a checksum line. Existing files must still load. Extra data for one download goes into its own file under `torrents/`.
- **Finished downloads stay installable.** Once every piece has passed its hash, pausing, resuming, seeding or stopping a check must not take that state away. Only damage that was really found may.
- **The torrent engine** in `src/torrent` must not depend on the rest of the app or on PS4 SDK headers outside its platform files. The only shared headers it includes are `src/torrent.h`, `src/path_info.h` and `src/net_compat.h`.

### Background worker safety

The worker runs for hours with little memory, and a crash there can take the console down.

- A loop that waits for sockets or files must also wait or stop when the call fails. Never retry an error without a delay.
- Do not write to disk or call `fsync` on every pass of a loop or for every log line.
- Check the result of every allocation, thread start and system call. Keep exceptions inside the thread that raised them.
- Hold a mutex only briefly, never during network or disk work.

### Text on screen

Every new text needs a line in `src/ui/I18n.cpp` for each language, with the same numbered placeholders, and must fit its place on screen. If you are not sure of a translation, say so in the pull request.

## Check the change

| Command | Use |
| --- | --- |
| `make test` | The full host suite. Required before a pull request. Takes several minutes and needs the OpenOrbis headers (`OO_PS4_TOOLCHAIN`) |
| `make test-i18n` | Translations |
| `make test-debrid`, `make test-network`, `make test-queue-handoff` | One area at a time while you work |
| `cd tests && python3 -m unittest test_service` | One Python test file, after building its programs: `make build/portal-service-host build/service-client-driver build/controller-driver build/test_queue_handoff build/torrent_driver` |
| `make preview` | Draws the screens to `build/preview/` as PNG files. Use it for layout changes |
| `make validate` | Builds and checks the PS4 package. Needs the OpenOrbis toolchain |

Without the toolchain, run the single-area commands that work, and say in the pull request that the full suite and the PS4 package were not run locally. GitHub Actions runs both for every pull request.

Run the suite once at a time: some tests use the worker's fixed port 17941 and disturb each other when run in parallel.

## Commits

- First line: what the commit does, in the imperative, starting with a capital, at most 72 characters, no full stop and no prefix such as `fix:`. Example: `Keep finished downloads installable after a pause`.
- Leave a blank line, then explain why when the first line does not. Describe the problem and its cause, not every edited line.
- Each commit should build and pass its tests. Do not mix a fix with a cleanup.
- Reference an issue in the body with `Refs #19`. Use `Fixes #19` in the pull request only when the problem was reproduced and confirmed fixed.

## Pull request

```sh
git fetch upstream
git rebase upstream/dev
git push -u origin my-change
gh pr create --repo lastrowcritic/null-store-ps4 --base dev
```

Here `upstream` is `lastrowcritic/null-store-ps4` and `origin` is the contributor's fork. [CONTRIBUTING.md](CONTRIBUTING.md) shows the setup.

Write the title like a commit's first line. Fill in every part of [the template](.github/PULL_REQUEST_TEMPLATE.md):

- **What changes**: what a user notices, then the cause of the bug or the reason for the feature.
- **How it was tested**: the commands you ran and their result, then the console tests with firmware and HEN version, or "Not tested on a console".
- **Risks and limits**: what could break, what you could not check, and what is left to do.

Add screenshots for screen changes. If an agent wrote the change, say so; the person who opens the pull request has read it and answers for it.
