# Majime changelog

These notes cover the main changes for users, based on each release and its bundled README. To get started, see the [README](README.md).

## v0.1.65

- Press □ in the deck list to pause or resume the selected deck. The footer shows the available action. Deck details now show the pause badge beside the name and contain only Study, New cards / day, and Randomize card order.

## v0.1.64

- Play original MP3 clips and ordered audio lists from majime-import v0.1.7. Existing PCM decks still work. Shared clips play without storing separate copies for each card or combination.

## v0.1.63

- Reduced the 32 glyphs in `font/extra.mjf` from 15 px to 13 px to match card text. Formula sizes are unchanged.

## v0.1.62

- Added 32 phonetic and mathematical symbols, punctuation marks, and checkboxes from STIX Two Math in `font/extra.mjf`.
- Updated the 26 formulas in the sample deck to STIX Two Math. Existing decks keep their original formula images.

## v0.1.61

- The embedded `‟` (U+201F) has a hand-drawn bitmap with clearer rightward strokes at PSP resolution.

## v0.1.60

- The embedded font now includes `‟` (U+201F). Cards show the original character in every context without changing the deck.

## v0.1.59

- Cards display the unsupported quote `‟` as `’` between English letters and as `“` elsewhere. Existing decks need no conversion.

## v0.1.58

- Cards now leave 3 px above and below images, animated GIFs, and formulas.

## v0.1.57

- The study screen now labels the ○ button `Show` on the question side. Press ○ again to save the rating.

## v0.1.56

- The XMB source icon is now 144 × 80 px. It needs no padding and looks identical to the icon in v0.1.55.

## v0.1.55

- The About logo now uses the theme accent for its body. Dark panels get a light outline, dark centers, and a red highlight. Light panels get a dark outline, light centers, and a yellow highlight.
- Updated the XMB icon.

## v0.1.54

- Updated the XMB icon and the logo in Settings → About.

## v0.1.53

- Settings → About now shows the Majime logo above the version in the current theme's accent color.

## v0.1.52

- Replaced the Hokusai print in the Art deck with a question about a buffalo mask from Burkina Faso. The other 107 cards are unchanged.

## v0.1.51

- Replaced the 13 demonstration cards with 108 English questions in nine topics. Study a single topic or cycle through them all. The ZIP includes a source list for the CC0 data and images.
- The new sample has its own study history. Back up your previous sample before replacing it.

## v0.1.50

- Restored `Dew` and `Wood` as ordinary external SFX themes. If you still have their folders, you can select them without renaming them. The release still ships four themes.

## v0.1.49

- Set header notifications and debug resource updates to 0.54 Hz. Notifications alternate between visible and hidden every 0.926 seconds. Resource readings refresh on opening the screen and about every 1.852 seconds afterward.
- Regenerated Pixel, Arcade, and Glyphtone with the same reference frequency and prime factor rules as Chemical. Update `EBOOT.PBP` and `sfx-theme/`.
- Stopped bundling Dew and Wood. This version also hid folders with those names from the list.

## v0.1.48

- Corrected the reference period to 50/27 seconds and the frequency to 0.54 Hz. Header notifications alternated every 5.556 seconds. Debug readings refreshed immediately and about every 11.111 seconds.
- Regenerated Chemical at the new reference frequency while retaining the 103 ms onset interval. Replace `EBOOT.PBP` and `sfx-theme/` when updating.

## v0.1.47

- Made all header notifications alternate between visible and hidden every 1.62 seconds. Debug readings refreshed on opening the screen and every 3.24 seconds.
- Retuned Chemical using a reference frequency of 50/27 Hz and primes up to 137. Set the onset interval to 103 ms. Back up custom sounds before updating `EBOOT.PBP` and `sfx-theme/`.
- Retained database format 2. No majime-import update was necessary.

## v0.1.46

- Released the PSP app as `Majime-v0.1.46.zip` and the deck converter separately as [majime-import](https://github.com/mitsuaki-41/majime-import) v0.1.0. Database format 2 stayed the same. Existing decks need no reconversion.

## v0.1.45

- Built the Linux importer's math renderer from source with pinned dependencies. Bundled the corresponding sources, `Cargo.lock`, and generated license notices. Users need no Rust installation.

## v0.1.44

- Updated the Linux importer's notices, including the copyright notice and full MIT License for fontconfig-parser, a math renderer dependency. Conversion and the database format stayed the same.

## v0.1.43

- Bundled a math runtime in the Linux x86_64 (glibc) importer ZIP. Math and chemical formulas can be converted offline without installing Node.js or npm separately.

## v0.1.42

- Fixed clipping at the end of the header message “Check paused subdecks or storage” when pausing a deck failed.

## v0.1.41

- Reorganized the README to walk through installation and the first rating. Added screenshots of the study screen.
- Separated conversion, usage, and development instructions. The Linux ZIP included the conversion guide as `README.md`.
- Kept PSP study behavior and the database format unchanged from v0.1.40.

## v0.1.40

- Embedded the default Majime theme in the EBOOT so it works without external themes.
- Moved Ambience to an external file. Copy `theme/Ambience.theme` to continue using it. Rename a customized `Majime.theme` from an older version to make it selectable.

## v0.1.39

- Set the defaults to 85% target retention, Majime colors, Chemical SFX, and Debug mode Off. Valid saved settings take precedence.
- Matched the levels of Dew, Wood, Pixel, Arcade, and Glyphtone to Chemical for each action. Update the WAV files of all five sets in `sfx-theme/` to hear the change.
- Moved warnings about invalid settings, themes, and audio to the debug log only.

## v0.1.38

- Fixed randomized study from a parent deck favoring the first child for new cards. Allocation now accounts for cards already introduced in each child that day.
- Reduced the margins above and below formulas from 5 px to 4 px each.

## v0.1.37

- Added MathJax conversion of math and chemical formulas. The PSP displays them in the theme's text color.
- Added the Scientific Discoveries 2026 TSV and source index. For formulas previously imported as text, convert the original material to a new database under a different name.

## v0.1.36

- Switched the display to RGBA8888, disabled dithering, and enabled 256 levels of text opacity. Update `font/` along with the app.
- Introduced a GIF format with up to 256 palette colors per frame. Older GIFs still play.

## v0.1.33 – v0.1.35

- Added remaining New, Learn, and Due counts to deck details, aligned with the study header. `Paused` blinks when you try to study a paused deck.
- Standardized the XMB icon format and adjusted tonal gradation on screen.

## v0.1.32

- Moved sound effects into `sfx-theme/` so users can replace the WAV files. Renamed Glyphtone-2 to Chemical.
- **When upgrading from v0.1.31 or earlier, copy the entire `sfx-theme/` folder.** Legacy numeric settings still work.

## v0.1.23 – v0.1.31

- Added Glyphtone and Glyphtone-2. Refined strikes, clicks, decay, and the sequence of sounds for each action.

## v0.1.20 – v0.1.22

- Improved handling of relative image paths in APKG files. Missing images no longer prevent card import.
- Added animated GIF support and expanded the sample to 13 cards in v0.1.21. To restore animation in previously imported still images, convert the original material again.
- From v0.1.22, conversion uses the output volume for working files to reduce failures caused by limited temporary space.

## v0.1.17 – v0.1.19

- Separated card content and scheduling state into different tables in v0.1.17. **Old databases migrate automatically on first open. After migration, v0.1.16 and earlier cannot open them.** Back up all of `db/` and allow free space for migration before updating.
- Added a compact answer log in v0.1.18. Each answer is logged immediately and the accumulated changes are committed to the database at the end of the session.
- In v0.1.19, moved log creation ahead of the first card display to reduce the wait when saving the first rating.

## v0.1.11 – v0.1.16

- Added rendering for Hebrew, Hindi, and Arabic. Bundled license notices and relinking files with the PSP release.
- Added Debug mode, expanded the deck list to six rows, and adjusted remaining counts and rating button navigation.
- Standardized the PSP ZIP's top-level folder as `Majime/` and stopped producing a separate update ZIP.

## v0.1.1 – v0.1.10

- Introduced deck creation from APKG, CSV, and TSV files and offline study on PSP.
- Added APKG study history import, interval previews for ratings, editable themes, and per-deck randomization.
- Reused deck list counts to reduce the wait when returning from study.
