# Contributing

Thanks for helping improve NULL_store. Bug reports, suggestions, documentation improvements and code contributions are welcome.

## Report an issue

Describe what happened, what you expected, and the steps needed to reproduce it. Include your PS4 firmware and HEN version when relevant.

## Submit a change

1. For a substantial change, open an issue to discuss your idea.
2. Create a branch and keep your changes focused.
3. Run the relevant checks in [BUILDING.md](BUILDING.md).
4. Open a pull request describing your changes and how you tested them.

## Contribute a translation

Fork the repository and create a branch in your fork. Add your translation in `src/ui/I18n.cpp` and update `src/ui/I18n.h`, the console language mapping and `tests/test_i18n.cpp`. Keep the numbered placeholders in each translated line. Check that the bundled fonts include the characters your translation needs.

Run `make test-i18n` and use the [preview tool](BUILDING.md) to check text layout. Open a pull request with your source changes and a screenshot of the menus. Leave compiled PKGs out of the pull request.
