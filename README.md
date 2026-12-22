# Majime

Majime is an offline flashcard app for the PSP (Playstation Portable). It uses FSRS-6 to schedule reviews based on each answer rating. Cards can include images, animated GIFs, audio, and formulas. Tested on PSP-1000 and PPSSPP.

<p align="center">
  <img src="docs/images/sample.png" width="49%" alt="Front of the first sample card asking which fish looks like drifting seaweed">
  <img src="docs/images/answer.png" width="49%" alt="Back of the same card showing the leafy seadragon answer and four rating buttons">
</p>

## Start studying

Use a homebrew-enabled PSP with a Memory Stick.

1. Download the Majime ZIP from [Releases](https://github.com/mitsuaki-41/Majime/releases).
2. Extract it and copy the entire `Majime` folder to `PSP/GAME/` on the Memory Stick.
3. Launch **Majime** from **Game → Memory Stick** and select **Start → Majime Sample → Study**.

The sample includes [108 English questions across nine topics](assets/sample/cards.tsv). Press → on **Majime Sample** in the deck list to choose a single topic.

## Controls

| Action | Buttons |
|---|---|
| Navigate menus | ↑↓ to select, ○ to open, × to go back |
| Reveal an answer | ○ |
| Rate recall | ←→ to choose **Again**, **Hard**, **Good**, or **Easy**, then ○ to save |
| Scroll or play audio | ↑↓ to scroll, △ to play |
| Quit | HOME |

## Add decks

Use [majime-import](https://github.com/mitsuaki-41/majime-import) on Linux to convert Anki APKG, CSV, or TSV files. Quit Majime before copying the resulting `.db` files to `PSP/GAME/Majime/db/`.

**Each deck stores its study history.** Back up the entire `db/` folder before replacing any files.

[User guide](docs/guide.md) · [Build and test](docs/development.md) · [MIT License](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md)
