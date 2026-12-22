# Majime

Majime is an offline flashcard app for the PSP (PlayStation Portable). It uses FSRS-6 to schedule reviews based on each answer rating. Cards can include images, animated GIFs, audio, and formulas. Tested on PSP-1000 and PPSSPP.

<p align="center">
  <img src="docs/images/sample.png" width="49%" alt="Front of the first sample card asking which fish looks like drifting seaweed">
  <img src="docs/images/answer.png" width="49%" alt="Back of the same card showing the leafy seadragon answer and four rating buttons">
</p>

## Start studying

Use a homebrew-enabled PSP with a Memory Stick.

1. Download the Majime ZIP from [Releases](https://github.com/mitsuaki-41/Majime/releases).
2. Extract it and copy the entire `Majime` folder to `PSP/GAME/` on the Memory Stick.
3. Launch **Majime** from **Game → Memory Stick** and select **Start → Majime Sample → Study**.
4. Press ○ to show the answer, choose a rating with ← or →, then press ○ to save.

The sample includes [108 English questions across nine topics](assets/sample/cards.tsv). Press → on **Majime Sample** in the deck list to choose a single topic.

## Add decks

Use [majime-import](https://github.com/mitsuaki-41/majime-import) on Linux to convert Anki APKG, CSV, or TSV files. Quit Majime before copying the resulting `.db` files to `PSP/GAME/Majime/db/`.

Imported decks default to [six new cards per day](docs/guide.md#set-the-daily-limit-and-card-order). A new study day begins at 4 a.m. by the PSP clock.

**Each deck stores its study history.** Back up the entire `db/` folder before replacing any files.

## Languages

Menus are in English. Majime selects fonts automatically, even when a card mixes languages.

Supported card languages include English, French, German, Portuguese, Spanish, Greek, Russian, Ukrainian, Japanese, Korean, Chinese (Simplified and Traditional), Hindi, Arabic, and Hebrew. Arabic and Hebrew display right to left.

## Custom themes

Choose colors and sound effects independently in **Settings**.

- [Color themes](docs/guide.md#create-a-color-theme) define ten colors in a `.theme` file, including the activity calendar palette. Select one under **Theme**.
- [Sound themes](docs/guide.md#create-a-sound-theme) use five WAV files for navigation, showing answers, and saving ratings. Select one under **SFX**.

[Controls and user guide](docs/guide.md#controls) · [Build and test](docs/development.md) · [MIT License](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md)
