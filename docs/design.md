# Majime design notes

## Reference frequency

The PSP app and the generators for all four sound themes share the numerator and denominator in [frequency.h](../src/core/frequency.h). The reference period is 50/27 seconds and the frequency is 27/50 Hz (0.54 Hz). Notifications blink and resource readings refresh once per period.

A notification starts visible on its first frame, then alternates between visible and hidden every 25/27 seconds. The timer tracks elapsed time in units of 1/27 microsecond and rounds only the next transition up to a whole microsecond. A new notification starts a fresh visible phase. Log-only warnings leave the notification unchanged. Opening the debug screen takes an immediate resource reading. Later readings follow the original schedule even after a delay, so sampling delays do not accumulate.

## Sound synthesis

[tools/sfx_tuning.py](../tools/sfx_tuning.py) sets pitch, timing, and intensity for the four themes. Frequencies are integer multiples of 0.54 Hz. Durations and offsets are ratios of a 103 ms beat, with separate values for each theme. Synthesis runs on a computer. The PSP plays the selected theme's WAV files.

- [Pixel](../tools/chiptune.py) uses pitch and harmonic levels measured from earlier WAV files. It adds the second, third, fifth, and seventh harmonics to the fundamental, with a smooth attack and decay.
- [Arcade](../tools/chiptune.py) combines a pulse-wave melody, a stepped triangle-wave bass line, and short bursts of 15-bit pseudorandom noise.
- [Glyphtone](../tools/glyphtone.py) uses FM percussion, a click that drops rapidly in pitch, and 4-bit noise.

## Chemical synthesis

[tools/chemical.py](../tools/chemical.py) uses one synthesis process for all 14 sounds. A through N are working names from the reference material. Analysis of `chemical_nothing.ogg` from Nothing OS 5.0 on Phone (4a), build `Frogger_C5.0-261023-2145`, informed the pitch contours, dynamics, and repetition timing of K, L, M, N, H, and I. The other eight sounds are variations based on the reference descriptions. The generator never reads the original waveform and the distribution contains no copy of it.

`LANDMARKS` holds target times, frequencies, and intensities. Before synthesis, `Patch.tuned()` builds `PATCHES` using positive integers whose prime factors are all at most 137. The candidates include 1. Zero stays zero for silence and initial offsets.

- The onset interval is (50000/27) ms × (103 × 3³) / (2⁴ × 5⁵) = 103 ms, or 4542.3 samples at 44.1 kHz. Each onset is rounded once, relative to the start of the sequence.
- Enter times as percentages of a beat. The generator picks the nearest eligible value in units of 1/10,000 of a beat. Pitch, resonance frequencies, noise center frequencies, and bandwidths are integer multiples of the reference frequency.
- Amplitude, FM depth, and frequency ratios express a harmonic frequency as a fraction of 1,000 times the reference frequency. Level targets convert from dBFS to linear values before applying the same rule. These constraints apply to synthesis parameters. Interpolation, noise, and individual waveform samples use continuous values.

In `PATCHES`, `pitch` and `envelope` pair time in milliseconds with frequency in hertz or amplitude. Each entry in `taps` specifies an internal onset, relative volume, and frequency multiplier. `excite()` interpolates the curves for a phase-continuous oscillator and mixes in brief FM, inharmonic partials, clicks, and band-limited noise. `ripple` controls modulation depth from a one-dimensional Gray–Scott reaction–diffusion model. Each sound has a fixed noise seed.

`impact()` generates the strike independently of the body envelope. A high-frequency click and a metallic resonance rise together over 0.1648 ms. The click decays with a time constant of 0.9476 ms. The resonance uses the sound's `ring_ms` value. K uses 1.1845 ms and I uses 1.545 ms to damp the ringing while preserving the body. `contact` controls strike intensity and `metal_hz` sets the resonance center frequency.

K is a low kick, I a click that closes with a “khop” sound, L a short high strike, and H a faint repeated descent. M's clap drops and rebounds in pitch like B. `follow` controls how closely the noise center frequency tracks pitch. Higher values for B, E, and M keep the strike and noise moving together.

In the first three cycles of the reference, a component descends from about 3 kHz roughly 90 ms after I starts. The model treats this as the end of “khop.” The body stops at 70.04 ms. The same oscillator changes frequency during the silence, sounds briefly from 92.7 to 100.94 ms, and leaves 2.06 ms of silence before the next onset.

The reference repeats K L M N H K I at intervals of about 100 ms. Spacing between sounds is independent of repetitions within a sound. M has three bursts at 0, 41.2, and 86.52 ms. N rises continuously from about 710 Hz to 1,470 Hz, peaking in strength around 60–70 ms with no intervening click. Separate sounds start at least 103 ms apart. Repeated strikes within a sound also have distinct onsets. Tails decay naturally, so M overlaps the next sound by 37.08 ms and N by 61.8 ms. If the clip ends during a tail, the last 6.18 ms fade out.

`SCORES` specifies the sounds and levels for each action. `sequence()` places them 103 ms apart. For example, I starts 103 ms after G's short click in the move sound. The PSP uses five prerendered clips. Synthesis raises each clip to its target RMS and applies gentle hyperbolic tangent compression above 68% of the peak limit. The limit keeps peaks below 90% of full scale after the 2.5× gain used to prepare PSP audio.

| Action | Sequence | Duration |
|---|---|---|
| Move | G I | 206 ms |
| Confirm | K I | 206 ms |
| Back | I | 103 ms |
| Show answer | C I | 206 ms |
| Save rating | N H K I | 412 ms |

## Data flow

1. Majime opens a SQLite database created on Linux by [majime-import](https://github.com/mitsuaki-41/majime-import).
2. The [schema](../tools/schema.sql) uses `user_version` 2 for the base format and 3 when MP3 or ordered audio lists are present. `package.uuid` identifies duplicate copies for counting and detects media changes. `decks` and `tree` describe the hierarchy. `cards` stores both sides and audio IDs. `card_state` holds the deck ID, FSRS state, due time, and revision. `media` holds images, audio, and formulas. Display joins the two card tables by ID. Rating and resuming leave `cards` unchanged.
3. `src/core/store.c` manages SQLite. Only the current card's two sides stay in memory. A shared 512 × 256 buffer holds the visible image. `src/core/recording.c` reads a single `pcm` or `mp3` clip, or follows an `audio_list` of little-endian 32-bit media IDs. Lists can repeat clips and mix formats. Nested lists are invalid. Each clip fills the remaining space in the current audio block before the next block starts.

   PCM uses 44.1 kHz signed 16-bit mono. For MP3, minimp3 decodes one frame at a time. The player reads compressed files up to 128 KiB once and uses a 128 KiB callback buffer for longer recordings. Linear interpolation converts the source rate to 44.1 kHz while preserving stereo. The player duplicates mono into both channels. It alternates two 2,048-frame output buffers, writes back the cache, and calls `sceAudioOutputBlocking`. It waits for the last block to finish. On a side change or suspend, playback stops before database closure.

   `tools/sfx.py` produces 20 distribution WAVs in four sets. At startup Majime lists the folders in `sfx-theme/`. At startup and whenever SFX changes, it loads only the five sounds in the selected set. `settings.ini` stores the folder name. PCM starts on 64-byte boundaries with zero padding to multiples of 64 samples. The five fixed buffers use about 216 KiB. Each action submits the whole sound at once without storage access. Effects wait until the last block of card audio has finished playing.
4. `src/core/fsrs.c` takes time as an argument. It converts the device's local clock to seconds and subtracts four hours to determine the study day number. Reviews scheduled in days are due at 4 a.m. on the target day. Learning steps scheduled in minutes use elapsed seconds since the rating.
5. Majime runs `BEGIN IMMEDIATE` after fetching the first card and after validating the card on wake. If the revision still matches, it updates FSRS state, inserts into `reviews`, and increments `daily`. Only the first rating counts as a new card. Majime syncs the answer log before advancing and commits the session's changes together at the end.

### Migration and SQLite compatibility

The first time Majime opens a format 1 database, a single transaction creates `card_state`, moves the `queue` index, copies scheduling state, and sets `user_version` to 2. To avoid copying card text, the migration leaves the old state columns in `cards`. Majime never reads or updates those columns again. Fresh conversions omit them. SQLite's write-ahead log (WAL) records pages for `card_state`, history, daily totals, and their indexes.

For compatibility with SQLite 3.7.4 in PSPDEV, Majime reads the version with `PRAGMA user_version` and updates daily totals with `INSERT OR IGNORE` followed by `UPDATE` in the same transaction. This version lacks [table-valued PRAGMAs](https://www.sqlite.org/pragma.html) and [UPSERT](https://www.sqlite.org/lang_upsert.html). The standard `xSync` reopens files with access flags set to zero. To avoid that issue, `src/psp/storage.c` calls `sceIoSync` on `ms0:`. SQLite uses `synchronous=FULL`. Connections close when study ends or is interrupted and before suspend.

Following SQLite's [WAL without shared memory](https://www.sqlite.org/wal.html#use_of_wal_without_shared_memory) procedure, each connection sets `locking_mode=EXCLUSIVE` before its first database access. For existing databases, Majime tries `journal_mode=WAL` only when study begins. If unavailable, it issues a warning and commits each answer using the current journal mode.

### Answer log and recovery

In normal study, `src/core/answers.c` creates `<database>-answers` beside the database before displaying the first card. It writes one `M` byte at the start and syncs through the PSP virtual file system (VFS) to encourage initial allocation. The logical write offset stays at zero. The first answer overwrites the marker with a 64-byte record starting at zero. Each subsequent answer appends 64 bytes. Every record is synced. If power fails before the first rating, the lone marker counts as an incomplete final record.

| Field, in storage order | Bytes |
|---|---:|
| Marker `M`, format 1, rating, target retention | 1 each |
| Database UUID | 32 |
| `reviews.id`, answer timestamp | 8 each |
| Card ID, revision before update, CRC-32 of the first 60 bytes | 4 each |

Integers use little-endian order. The answer log is independent of the on-screen debug log. If syncing fails, Majime stops accepting answers, rolls back pending changes, and reopens the database. A complete record remains eligible for recovery even when the sync result is uncertain.

After SQLite's own recovery, Majime reads any remaining answer log from the beginning and applies it in one transaction. It verifies the UUID, format, checksum, and sequence of review IDs. For an existing review ID it verifies the card, time, and rating before skipping the record. For pending records it checks the original revision and recalculates FSRS-6 with the recorded time and retention target. Format 1 replay must retain this calculation. A final fragment shorter than 64 bytes counts as an incomplete append. A corrupt or mismatched complete record or a failed commit leaves the log in place. Both normal shutdown and recovery remove it only after a successful commit.

### Storage and connection lifetime

The PSP VFS combines consecutive WAL headers and pages into writes of up to 64 KiB. It flushes before a noncontiguous write, read, size query or change, sync, or close. Write and sync failures propagate to SQLite. When a checkpoint requests the existing file length, the VFS skips PSPDEV's `truncate`, which would copy the entire database onto the stack and rewrite it. For actual length changes it permits truncation to zero only. Other requests return `SQLITE_IOERR_TRUNCATE`. Ordinary writes add pages as needed.

At the end of study, `src/psp/catalog.c` takes ownership of the connection. After drawing the next screen, it closes the connection on a low-priority thread with a 64 KiB stack. SQLite and the VFS always have a single owner. The main thread waits for completion before the next database access, suspend, or exit. If thread creation or startup fails, the main thread handles the close. During study the page cache target rises from 128 pages to the equivalent of 3 MiB, allocated on demand. If dirty pages outgrow the cache, SQLite can spill some to the WAL before commit.

## Scheduling and postponement

FSRS-6 stability S uses a 90% retention reference. Convert target retention R (85% by default) to a value from 0.70 to 0.99. The review interval in days is `S × (R^(-1/w20) − 1) / (0.9^(-1/w20) − 1)` rounded to the nearest integer. This does not affect minute-based learning steps.

The standard order is due learning and relearning cards, reviews, then new cards. When all three queues are empty, Majime can bring learning and relearning cards forward by up to 20 minutes in due-time order. When alternatives exist, the previous card moves behind them. Early selection leaves the saved due time unchanged.

### Counts and the calendar

The New, Learn, and Due counts use `tree` to include descendants and the `queue` index to count cards in decks where `owner` is NULL. Each database stores per-deck limits in `deck_limits`, created on first open if missing. The default is six. Majime groups today's `reviews` rows with `first=1` by `card_state.deck`. It processes the selected subtree from children to parents, capping new cards at each deck's remaining allowance. This cap does not apply to learning or review counts.

Home sums `daily.total` across all databases. Majime reloads the totals at 4 a.m., startup, wake, pause, and resume. Saving an answer also increments today's in-memory count. The calendar covers the 365 or 366 days of the calendar year containing the study day. Each column runs Sunday to Saturday. The weekday of January 1 determines whether there are 53 or 54 evenly spaced columns. Cells measure 6 × 6 px with 2 px gaps in both directions.

Inspired by [GitHub's ContributionLevel](https://docs.github.com/en/graphql/reference/users#contributionlevel), the calendar distinguishes days with no answers from four ranks of activity. Majime sums each day's answers across databases for the current year, then sorts only days through today with at least one answer. For N active days, the three thresholds are the values at zero-based indices N/4, 2N/4, and 3N/4, rounded down. Ties at a threshold go into the higher rank. A single active day or a set of equal counts gets the strongest color. After loading history or saving an answer, Home sorts at most 366 values when first drawing an active cell. It reuses the thresholds until the next update.

### Deck list cache

For each database, a single read transaction fetches history, deck names, and counts. One grouped query finds how many cards each deck introduced today. New, Learn, and Due start with cards directly in each deck. Majime adds counts from children to parents. Because `tree` includes all descendants, each child's contribution must reach higher ancestors only once. At every level, the new card limit applies after adding direct and child counts. Pausing preserves the number of new slots already used today.

Each database's cache records when counts were calculated and when they expire. Expiry is the earliest future event among 4 a.m., a new or review card's due time, and 20 minutes before a learning or relearning card is due. Opening the list recounts a database only if its cache expired or the clock moved behind the calculation time. Opening from Home also compares database paths, sizes, and modification times. A change triggers a full scan. For pending writes, Majime checks size and modification time after completion.

A single-deck database reuses remaining counts and expiry from the session. After an answer in a multi-deck database or a limit change, Majime recalculates parent and child counts on the same connection. The cache exists only in memory.

### Randomized order

`deck_shuffle` stores only the IDs of decks with randomization enabled. An old database without this table opens with all decks set to Off. The first time a user enables the option, one transaction creates the table and inserts the row. Starting from a parent applies its setting to all candidates including children. Only randomized order excludes early cards across the 4 a.m. boundary. Because parents and children can have different settings, the deck list adjusts eligibility for each deck after aggregating child counts.

With randomization on, Majime selects new candidates from the bottom up. Direct cards form one group and each child deck forms another. The next slot goes to the group with the lowest sum of today's newly started cards and slots assigned in this selection. Tied groups have equal chances. A group takes its own cards in ID order and child cards in the order chosen by the child. Paused groups and groups without slots or candidates drop out.

Each draw includes the selected deck's eligible new IDs, due reviews, and learning and relearning IDs within 20 minutes. If the draw repeats the previous ID and alternatives exist, Majime draws again with that ID excluded. After a successful save, a card remains a candidate if it still qualifies for early study. Otherwise Majime removes it by swapping in the last ID. Cache rebuilds after time passes or the PSP wakes use history and current card state to recompute eligibility. The database stores no shuffled order.

The mixed candidate array uses up to 64 KiB (16,384 IDs). Beyond that size, Majime keeps only new IDs in memory and uses a SQL query to fetch the review or learning ID at the randomly chosen position. Both modes fetch text, images, and audio only for the card being shown.

### Standard order and saving answers

Counts, selection, and text retrieval for the next card use the same transaction so they see the session's pending changes. The initial search uses a read transaction. If there is no card, Majime creates no answer log.

In standard order, the `queue` index yields the first review candidate in each active deck. Due time and then card ID determine the first overall. The initial count uses the deck list algorithm. Each connection caches the selected deck's New, Learn, and Due counts, today's introductions, the limit, and up to the first 12 new candidate IDs. Each aggregation step from child to parent caps candidates at that deck's remaining allowance. Ordinary new cards have `due=0`. If custom due times are mixed in, the cache keeps just the first candidate and searches again on the next turn.

Only after the answer log sync or individual commit succeeds does Majime update counts from the displayed card's previous and next FSRS states. When new IDs run out, it fetches just the new candidates again. The cache expires at the earliest of a learning card entering the early window, a new or review card becoming due, and the next 4 a.m. Learning priority always uses the current time. Moving the clock backward, changing decks, or writing changes such as limits or postponements on that connection also triggers a recount. Suspend discards the cache with the connection.

### Pause and resume

Following [Pause Deck](https://github.com/mitsuaki-41/pause-deck_anki_add-on), pausing a parent pauses its descendants and excludes the whole branch from selection. On resume, Majime subtracts the pause study day from the resume study day, with a minimum of zero. Zero skips card updates. Otherwise, reviews move forward by that many days, so a review three days overdue at pause remains three days overdue at resume. Learning and relearning cards move forward by the exact elapsed seconds. New cards, last answer times, and review history stay unchanged.

For decks paused by older versions, Majime uses `paused` and ignores the legacy `shift` derived from the oldest due date. A new pause stores `shift=1` for backward compatibility.

## PSP display and power

### Themes, images, and animation

`src/psp/theme.c` validates colors in `theme/` at startup. The EBOOT embeds only the default Majime theme. External themes, including Ambience, ship from `assets/theme/`. Both packaging and loading skip `Majime.theme`. Startup leaves external themes untouched. Settings store the theme name and still accept legacy numeric values.

The PC composites GIF frames and stores the first still in `media` and the animation under the same ID in `animations`. Only databases with animations need that table. The stream starts with `MJG2`, a frame count, and a play count (zero loops forever). Each frame stores its duration in milliseconds, compressed length, and zlib data. Numeric fields are 32-bit little-endian values. Missing or zero durations default to 100 ms.

`src/core/picture.c` reads up to 512 KiB of compressed data at a time and decodes one frame into the shared texture at its scheduled display time. The visible area is 448 × 160 with a stride of 512 pixels. An MJG2 frame starts with a 256-entry RGBA8888 palette (1 KiB), followed by T8 indices (80 KiB). After compositing and resizing, frames with at most 256 visible colors keep their exact colors. For larger palettes the converter separates transparent, translucent, and opaque pixels and uses median cut. The hidden 64 columns on the right do not count.

MJG1 and still images use RGBA4444 (160 KiB). All formats share 256 KiB of RAM. The player falls back to `media` for older still-only databases, low memory, or damaged animations. Changing cards or sides frees the cache.

### Rendering and layout

`src/psp/main.c` handles the graphics unit (GU), input, and power callbacks. It redraws only on changes. Two RGBA8888 framebuffers of 512 × 272 × 4 bytes use 1,088 KiB. `GU_DITHER` is disabled. `GU_ALPHA_TEST` skips pixels with zero alpha. Majime queries the visible VRAM address and draws into the other buffer. It builds one frame of commands with `GU_SEND`, writes back the cache, executes the list, and switches displays at the next vertical sync after completion. The next frame updates the other buffer. The loop waits while the image is static. The CPU decodes glyphs, lays out text, generates GU commands, and runs database operations.

`src/psp/deck_list.c` manages visible decks, selection, and expansion. Within each database, sorting temporarily replaces `::` with a control character to keep parents and children adjacent. The display uses the part after the last separator. Study counts still use `tree`. A rescan matches UUID and deck ID pairs to restore selection and expanded parents. Majime checks all display names, including collapsed children, for required scripts and loads the indexes before playing the sound for opening the list. Scrolling and expansion keep those fonts loaded. Returning to Home resets the list and releases auxiliary fonts.

- **Shared layout.** The top and bottom bars are 32 px each. The main area is 208 px high. Rows are 26 px high with 5 px gaps. The deck list centers up to six rows vertically. With six rows the top edges are at y = 45, 76, 107, 138, 169, and 200, leaving 13 px above and 14 px below. Scrolling begins with the seventh entry. New, Learn, and Due sit directly above their counts, with notifications to the left.
- **Home and Settings.** Start and Settings use the top two rows of Home. The calendar occupies the remaining four. The five Settings items align with rows 1–5 of the deck list. Descriptions use 16 px lines in the 45 px between About and the footer. A single line leaves 14 px above and 15 px below.
- **Deck details and ratings.** The three items align with rows 4–6. The deck name starts at x = 28 and sits midway between the header and Study at y = 85. Rating buttons run horizontally at y = 209–234, with 5 px gaps and a 5 px bottom margin above the footer. With 5 px above and below, the 167 px viewport at y = 37–203 can center a 160 px image or 10 standard text lines. Rating selection stops at either end.
- **Deck rows.** A 5 px dot in the left margin marks a row with cards available. Each child level indents the left edge and dot by 18 px, up to 90 px. The right edge and count columns align with the parent. Each count column fits the wider of `999+` and `Learn` plus 5 px on each side. The list and study screen share all three columns and show `999+` for 1,000 or more cards.
- **Long names.** Only names wider than the available space scroll in the list and details. They pause for one second at the start, then move left at 25 px/s. Right-to-left names reverse the starting position and direction. A 24 px gap separates the end from the next copy. Scissoring in `GU_SEND` clips the text. The list and details reserve the pause badge and 16 px of space first. The marquee requests no redraw until the next movement.

### Header, cards, and text

`src/psp/app.c` holds screen state. `src/psp/ui.c` shows Majime and any notification in the shared header. Deck details and study screens show the remaining New, Learn, and Due counts on the right. Count centers are at x = 349, 393, and 437. The `+` separators at x = 371 and 415 use the normal `text` color. The trailing `+` in `999+` uses the same accent as its digits. The current card counts until its rating is saved.

When showing the answer or resuming, Majime calculates the intervals on the rating buttons with the same `schedule` function used for saving. The Latin zero glyph sets the baseline. The study screen centers all visible rows, including their margins. Images and animated GIFs occupy 166 px each, with 3 px above and below the 160 px frame. Standard card text advances 16 px per line. Text-only cards fit up to 12 lines on the front and 10 on the back. Ordinary long text wraps at UTF-8 character boundaries. Only the visible side is indexed, so line numbers always refer to that side. If an older database repeats the front at the start of the back, Majime omits the duplicate.

UI and card text use IBM Plex Sans Medium (500) at 13 px. For 32 characters missing from Plex, `extra.mjf` uses STIX Two Math at the same size. All 16 × 16 cells share a baseline 12 px from the top. The GU maps T8 coverage to 256 alpha levels and draws at native size in the theme color. Within a frame the palette is uploaded again only when switching between GIFs and text.

The EBOOT embeds the base font (about 240 KiB) and a 64 KiB per-character coverage table. Majime finds a minimal font set separately for each side and opens the union of both sets. It ignores the old `decks.fonts` column because it does not reliably distinguish Chinese and Japanese. Kana favor Japanese. Certain traditional characters help break ties between equally sized sets. When multiple indexes contain the same character, the lookup order is base, JP, KR, SC, TC. The extra pack has no overlap with these fonts and opens only when needed. Its 8-byte header and 128-byte index use the same format as the CJK packs.

For Japanese, Korean, and Chinese fonts, initial loading reads only an 8-byte header and the full index of 4 bytes per glyph. Index sizes are about 57 KiB for Japanese, 47 KiB for Korean, 112 KiB for Simplified Chinese, and 66 KiB for Traditional Chinese. On a cache miss Majime seeks directly to the glyph and reads its 256 bytes with standard I/O read-ahead disabled. A 512 × 512 `GU_PSM_T8` texture (256 KiB) caches up to 1,024 glyphs. Cache hits draw directly from the texture. Majime recycles the cache when switching indexes and on the frame after occupancy exceeds half. Suspend releases the files and indexes. Wake reloads them.

At build time `tools/ui_icons.py` encodes UI icons as power-of-two T8 textures. The About logo sits 5 px above the version, centered horizontally within the panel. Its 1 KiB palette has four 64-step gradients from the outline to transparency, the circle fill, the theme accent, and the highlight. The renderer updates the palette when the panel or accent changes. Panels with weighted brightness `(299R + 587G + 114B) / 1000` below 128 use the dark-panel colors.

The eight footer icons share the font opacity palette. The GU draws the original width and height at native size, multiplies by the theme accent, and composites onto the RGBA8888 screen. Footer icons and labels are 6 px apart, with 14 px between actions. The shared `label` function lowers footer and body text 1 px from center without moving the icons.

### Debug mode and power

Debug mode defaults to Off and has the same description in either state. Reading `debug=1` from `settings.ini` or pressing left in Settings enables it. Pressing the direction for the current state leaves settings untouched and plays no sound. Pressing right to disable debugging resets the log view and measurements and leaves the log file untouched. Answers are written and synced and databases are closed regardless of this setting. Write and sync timing runs only during answer saves with debugging enabled.

The SELECT overlay blocks study input. `src/psp/diagnostics.c` keeps 256 log entries in memory. The log area starts below the resource divider at y = 58 and spans 181 px from y = 59 through 239, just above the footer. It holds 11 lines at 15 px with 8 px above and below. Longer logs show a scrollbar on the right. Warnings about invalid settings, themes, or audio go only to the debug log and leave notifications intact. Warnings and errors go to `ms0:/PSP/GAME/Majime/log.txt`.

- **RAM free** adds `sceKernelTotalFreeMemSize()` to the startup newlib heap allocation minus `mallinfo().uordblks`. Majime records the heap size when `sceKernelAllocPartitionMemory` succeeds. If unavailable, the display shows `--`. The figure excludes VRAM. Fragmentation can make the largest single allocation smaller than the total.
- **Storage and GU.** Majime measures Memory Stick usage on opening the log and about every 1.852 seconds while it is open. The GU estimate includes the time from command generation through completion.
- **GIF playback.** Majime records up to 21 vertical sync timestamps immediately after successfully presenting new frames. Elapsed time between the first and last gives the measured frame rate. Inflate is the average zlib decompression time per frame over the same period. Measurement restarts when the log closes and excludes time spent viewing the log and redraws of the same frame.

Power callbacks set flags only. The main loop stops audio and releases the database. On wake it checks the UUID and revision. If the original card is missing, Majime returns to the deck list. Press △ to restart audio.

## Math

majime-import renders formulas as alpha masks up to 428 × 148 pixels, one byte per pixel, stored as `math8` in `media`. A separate line in the card text holds control byte `0x1E`, media ID, width, and height. Images and GIFs use `0x1F`.

majime-import v0.1.5 renders TeX with MathJax 4 and STIX Two Math during conversion. Formula images in existing databases retain their original appearance. The PSP leaves 3 px above and below each formula and includes these margins in scroll calculations. Visible formulas stack from the top of a single 512 × 256 T8 texture (128 KiB) and share the font palette. Changing the card side or first visible line reloads them. GIF updates alone reuse the existing formula data.

## Right-to-left text and combining marks

For Hebrew, Devanagari, and Arabic, use `plex-sans-hebrew`, `plex-sans-devanagari`, and `plex-sans-arabic` from [the same IBM Plex revision](https://github.com/IBM/plex/tree/ba3013d72a8419a22c758cc51c44e04ac7ea565b/packages). Copy the unmodified Medium TTFs from their respective `fonts/complete/ttf/` directories into `assets/font/`. MJF3 assigns one image to each code point and lacks the OpenType tables needed for contextual forms, ligatures, and mark positioning. These scripts therefore use TTF files. Majime loads only the necessary fonts and releases them when no longer needed or before suspend.

[SheenBidi 3.1.0](https://github.com/Tehreer/SheenBidi/tree/v3.1.0) determines paragraph direction and visual order within each line. HarfBuzz selects and positions glyphs by script and direction. FreeType rasterizes them at 13 px. Other text continues to use the base and East Asian fonts. The additional cache identifies glyphs by font and glyph ID and holds up to 512 cells of 32 × 32 pixels. Its rendering textures total 512 KiB.

On cards, each newline ends a paragraph. Paragraphs containing these scripts use 24 px line spacing. Majime measures candidate line breaks at HarfBuzz cluster boundaries. The existing 250-byte limit per line still applies.

## Hardware checklist

1. Record the PSP-1000 custom firmware and installed fonts. Check mixed Japanese, Korean, and Chinese, numbers within Hebrew and Arabic, Hindi ligatures, missing glyphs, red and blue image channels, and translucency.
2. Check history after repeated ratings and restart, the 04:00 rollover, and preservation of the card side, scroll position, and proposed ratings through suspend and resume.
3. Use a backed-up test database. During playback, press △ again, flip the card, and suspend. Test recovery after low storage and a Memory Stick swap.
4. Measure peak heap use, the largest contiguous free block, and power consumption with 10,000- and 100,000-card decks. The RAM budget is 16 MiB. The actual peak remains unconfirmed.

## Verify the distribution

`make package` includes the [distribution notices](../THIRD_PARTY_NOTICES.md) and relinking files in the PSP ZIP. It checks the pthread-embedded commit in PSPDEV's `build.txt` against the source archive for that commit in `vendor/`. The archive is an unmodified download from `https://codeload.github.com/pspdev/pthread-embedded/tar.gz/<commit>`. Its SHA-256 is recorded in `tools/relink.py`.

When updating PSPDEV, check the library and license versions and update the bundled notices, sources, and hashes as needed. `make test-package` extracts the relinking kit into a temporary directory and verifies the library build and regenerated EBOOT. Use GNU Make, tar, xz, and the same PSPDEV version on Linux as for the original build.

## Regenerate fonts

From the [pinned IBM Plex revision](https://github.com/IBM/plex/tree/ba3013d72a8419a22c758cc51c44e04ac7ea565b/packages), collect the Medium TTFs under `fonts/complete/ttf/` in `plex-sans`, `plex-sans-jp`, `plex-sans-kr`, `plex-sans-sc`, and `plex-sans-tc` into `build/plex-source/`. For the East Asian fonts use the files under `hinted/`. Place [STIXTwoMath-Regular.ttf](https://raw.githubusercontent.com/google/fonts/main/ofl/stixtwomath/STIXTwoMath-Regular.ttf) in the same directory. The release uses version 2.12 with SHA-256 `562551b15b836e6e01d1b7350909baf3c8c8d83260c1190fbf4544333e6936de`. Conversion requires Python 3, Pillow with FreeType support, and Fontconfig's `fc-query`.

```sh
python3 tools/plex_pack.py build/plex-source assets/font
make package
```

MJF3 uses little-endian fields. Its header contains the magic identifier `MJF3` followed by a 16-bit language mask and 16-bit glyph count. The index follows in ascending Unicode order. Each entry holds a 16-bit code point, 8-bit advance, and signed 8-bit left bearing. Glyphs follow in the same order. Each glyph is a 16 × 16 bitmap stored row by row from the upper left at one byte per pixel.

The pinned base font lacks U+201F (`‟`). The generator adds a hand-drawn 6 × 4 px bitmap with two strokes that taper to the lower right. The 7 px advance matches the other double quotes. Card text stays unchanged.

For older MJF2 external fonts, Majime reads 128 bytes per glyph and multiplies each 4-bit coverage value by 17 before caching. Coverage is limited to the Unicode Basic Multilingual Plane. The first glyph of the base font is □ for missing characters. During generation, some wide ligature symbols and long dashes are compressed horizontally to fit the 16 px cell. When updating, distribute the EBOOT, all language files, and the entire `font/licenses/` directory including `font/licenses/OFL.txt` together.
