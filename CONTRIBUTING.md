# Contributing

Thanks for helping improve NULL_store. Bug reports, suggestions, documentation improvements and code contributions are welcome.

## Report an issue

Describe what happened, what you expected, and the steps needed to reproduce it. Include your PS4 firmware and HEN version when relevant.

## Submit a change

Pull requests go to the **`dev`** branch. `main` holds releases, and the maintainer merges `dev` into it.

1. For a substantial change, open an issue to discuss your idea.
2. Fork the repository on GitHub, then get your copy and create a branch from `dev`:

   ```sh
   git clone https://github.com/<your-name>/null-store-ps4.git
   cd null-store-ps4
   git remote add upstream https://github.com/lastrowcritic/null-store-ps4.git
   git fetch upstream
   git switch -c my-change --no-track upstream/dev
   ```

3. Make the change and keep it to one topic. Add a test for a fixed bug or a new behaviour, and a line in [docs/CHANGELOG.md](docs/CHANGELOG.md) under `[Unreleased]` for anything a user notices.
4. Run `make test` and the other relevant checks in [BUILDING.md](BUILDING.md).
5. Commit, then push the branch to your fork:

   ```sh
   git push -u origin my-change
   ```

6. Open a pull request and set the base to **`dev`**. GitHub preselects `main`. With the GitHub CLI, use `gh pr create --repo lastrowcritic/null-store-ps4 --base dev`.
7. Fill in the template. GitHub Actions builds the PS4 package and runs the host tests on your pull request. Fix what fails and push to the same branch.

### Commit messages

Start with a short line that says what the commit does, such as `Keep finished downloads installable after a pause`. Use the imperative, a capital letter, at most 72 characters and no prefix or full stop. If the reason is not obvious, add a blank line and explain the problem and its cause. Keep unrelated changes in separate commits.

### Pull request description

- **What changes:** what a user notices, and why the change is needed.
- **How it was tested:** the commands you ran and their results. For a console test, give the firmware and HEN version. If you did not test on a console, say so.
- **Risks and limits:** what could break and what you could not check.

Add a screenshot when a screen changes.

## Work with Claude, Codex or another agent

[AGENTS.md](AGENTS.md) tells coding agents how this project works: where things are, what must stay compatible, which checks to run, and how to write commits and pull requests. Codex reads it by itself and Claude Code loads it through `CLAUDE.md`. For other tools, ask the agent to read `AGENTS.md` first.

Start from a branch made from `dev`, as above, and describe the problem or the feature. For example:

> Read AGENTS.md. When I pause a finished download I can no longer install it. Find the cause, fix it with a test, run `make test`, then show me a commit message and a pull request description for `dev`.

Read the whole change before you open the pull request, and test it on a console if you can. You answer for the code you submit, whoever wrote it.

## Contribute a translation

Create a branch from `dev` in your fork, as described above. Add your translation in `src/ui/I18n.cpp` and update `src/ui/I18n.h`, the console language mapping and `tests/test_i18n.cpp`. Keep the numbered placeholders in each translated line. Check that the bundled fonts include the characters your translation needs.

Run `make test-i18n` and use the [preview tool](BUILDING.md) to check text layout. Open a pull request against `dev` with your source changes and a screenshot of the menus. Leave compiled PKGs out of the pull request.
