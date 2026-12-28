# Building and testing Majime

[Getting started](../README.md) · [Design notes](design.md) · [Licenses and relinking](../THIRD_PARTY_NOTICES.md)

## Build for PSP

Extract [PSPDEV](https://github.com/pspdev/pspdev/releases) on Linux and run the following commands from the repository root. The build has been tested with the Debian v20261203 release. It uses SQLite, HarfBuzz, and FreeType from PSPDEV, plus Python 3 and FFmpeg for image conversion.

```sh
export PSPDEV=/path/to/pspdev
export PATH="$PSPDEV/bin:$PATH"
make psp
```

The result is `build/EBOOT.PBP`. Normal builds use the converted fonts in `assets/font/`. [Regenerate fonts](design.md#regenerate-fonts) only when updating them.

## Distribution and deck compatibility

`make package` creates `build/Majime-v<version>.zip` containing the app, fonts, themes, sound effects, license notices, relinking kit, and a fresh `assets/sample/Sample.db` without review history. Building and packaging the PSP app requires no importer, Node.js, or Rust.

`VERSION` applies to the PSP app alone. Increment the patch number when releasing changes. Run `make test-package` and attach the verified ZIP to GitHub Releases. The EBOOT alone lacks the relinking files. See [Verify the distribution](design.md#verify-the-distribution).

### Test with the importer

Check out [majime-import](https://github.com/mitsuaki-41/majime-import) beside this repository or extract its release ZIP and set `IMPORTER` to the executable path. The ordinary app tests run independently of the importer.

```sh
make test-compat
make test-compat IMPORTER=/path/to/majime-import/majime-import
```

The test converts a temporary CSV and compares the database tables and indexes with `tools/schema.sql`, the app's test schema. It uses the app's C code to start a session, save an answer, reopen the database, and verify counts. The current format uses `PRAGMA user_version=2`. Test compatibility and migration in both repositories when changing the format.

### Update the sample deck

The English questions, answers, and source links are in [cards.tsv](../assets/sample/cards.tsv). Keep 12 rows per topic and store each credited CC0 image in `assets/sample/images/`. The builder interleaves topics, preserving the order within each topic.

Run `make sample` with the [importer](https://github.com/mitsuaki-41/majime-import) and its image and math dependencies installed. Set `IMPORTER` as above if needed. The Linux x86_64 importer release includes the math runtime. The build reads local files and writes `build/Sample.db`. Check its contents, replace the distribution copy at `assets/sample/Sample.db`, and run `make test-package`. Never distribute a database with study history.

## Host tests

| Command | Requirements |
|---|---|
| `make test` | C compiler, SQLite3 and zlib development files, Python 3 |
| `make test-shaping` | pkg-config, HarfBuzz and FreeType development files |
| `make test-package` | Distribution build environment, tar, and xz. The test extracts the ZIP, checks that relinking produces an identical EBOOT, and verifies the sample deck. |

## Replace graphics and audio

Replace `assets/ICON0.PNG` and run `make psp` to generate a 144 × 80 px, 24-bit RGB image for the XMB. The build preserves the aspect ratio and pads the image with `#F5F5F5`. Both the EBOOT and relinking kit include `build/ICON0.PNG`.

The About logo comes from `assets/icons/about.png`. Use a transparent PNG up to 448 × 124 px. Majime draws it at native size, centered above the version. Use `#2B2B2B` for the outline, `#F5F5F5` for the circles, `#4481C2` for the area that tracks the theme accent, and `#F1C946` for the highlight. Keep the outline between different fills so the build can map antialiased edges to the correct colors. Dark panels swap the outline and circle colors and change the highlight to `#C34141`.

Footer icons live in `assets/icons/` as `circle.png`, `cross.png`, `square.png`, `triangle.png`, `vertical.png`, `horizontal.png`, `left.png`, and `right.png`. Use transparent PNGs up to 13 px on each side. The build preserves alpha and the renderer applies the theme accent color.

`make sfx-files` converts WAVs in `assets/sfx/` into distribution files in `build/sfx-theme/`. It matches each action's K-weighted energy to the corresponding Chemical clip and limits peaks to 90% of full scale. `make sfx-preview` creates a WAV in `build/sfx/` for each theme with its actions played in sequence.

When adjusting [sound synthesis](design.md#sound-synthesis), specify an output folder as below to hear the results without replacing the originals. Omitting `--output` overwrites the corresponding theme in `assets/sfx/`. The synthesis scripts stay outside the EBOOT.

After changing `src/core/frequency.h` or the shared `tools/sfx_tuning.py`, run `make sfx-generate` to regenerate the 20 source WAVs across all four themes. `make test` compares the synthesized audio with the checked-in WAVs. Use `make sfx-preview` to listen.

```sh
python3 tools/chiptune.py --output build/chiptune
python3 tools/glyphtone.py --output build/glyphtone
python3 tools/chemical.py --output build/chemical \
    --samples build/sfx/voices --palette build/sfx/chemical_A-N.wav \
    --phrase build/sfx/chemical_KLMNHKI.wav
```

## Investigate rendering and storage

Use PPSSPP to check Home, study, ratings, settings, and history after restarting. Follow the [hardware checklist](design.md#hardware-checklist) separately on a PSP.

The [display checker](../tests/check_display.py) uses Pillow. With the Dark theme, take three screenshots with Start selected, with Settings selected, and just after returning from the deck list. Supply the study date of the capture.

```sh
python3 tests/check_display.py start.png settings-selected.png back.png --date 2026-12-14
python3 tests/check_display.py --help
```

Add `--decks single.png full.png` for the deck list, `--debug off.png on.png` for the debug switch, `--logs logs.png` for a log with at least 12 entries, `--shuffle off.png on.png` for randomization, or `--pause active.png paused.png` for an expanded parent selected in the deck list before and after pressing □. For consecutive frames, follow the [input sequence](../tests/check_transitions.py) and run `python3 tests/check_transitions.py build/console/gl` on numbered PPM files.

Turn on **Settings → Debug mode** and press SELECT to see measurements. CPU and GU are estimates. RAM free combines unallocated memory with unused heap space. Disk(mem0) is Memory Stick usage. GIF Inflate measures decompression time per frame, excluding reads and rendering.

| Log entry | Meaning |
|---|---|
| `[Study] Prepare` | SQLite setup, transaction start, and answer log creation and sync before displaying the first card |
| `[IO] Write 1ms x1 / Sync 3ms x1` | Total write and sync times and counts. Write time includes seeking. |
| `[IO] DB writes x8` | Writes to the main database. Absent when only the answer log was written. |
| `[Answer] 64B @64 Seek 1ms Write 119ms` | The slowest write when a write takes at least 50 ms. Fields give the file type, byte count, starting offset, seek time, and write time. |
| `[Study] Save 7ms / Next 4ms` | Time to save and prepare the next card, excluding the wait for rendering |
| `[Decks] List`, `[Study] Back`, `[DB] Close` | Preparing the list, returning to deck details, and closing the database. Close appears for operations lasting at least 100 ms. |

Each answer produces a 64-byte log record that Majime syncs immediately. It normally commits the accumulated changes to the database at the end of study. The answer log and WAL are separate files. See [Data flow](design.md#data-flow).
