# Majime user guide

[Try the sample deck](../README.md#start-studying) · [Convert decks](https://github.com/mitsuaki-41/majime-import) · [Changelog](../CHANGELOG.md)

## Controls

| Action | Buttons |
|---|---|
| Navigate menus | ↑↓ to select, ○ to open, × to go back |
| Pause or resume the selected deck | □ in the deck list |
| Show the answer | ○ |
| Rate recall | ←→ to choose **Again**, **Hard**, **Good**, or **Easy**, then ○ to save |
| Scroll through a card | ↑↓ |
| Play audio | △ |
| Leave a study session | × on the answer returns to the question. × on the question opens deck details. |
| Quit Majime | HOME |

## Choose a deck

Select **Start** to open the list. Press → to expand a parent marked `+`. Press ← to collapse it or return from a child to its parent. Press ○ for deck details, then select **Study**. Majime remembers the selection and expanded decks when returning to the list.

![Deck list with Scientific Discoveries 2026 expanded](images/decks.png)

Each row counts the cards available if you start from that deck. If a parent allows six new cards, its New count stays at six even when several children each have six left. Counts exclude paused decks. Values of 1,000 or more appear as `999+`.

| Column | Cards included |
|---|---|
| New | Unseen cards you can start within today's remaining allowance |
| Learn | Learning and relearning cards available now or within 20 minutes |
| Due | Review cards whose due time has arrived |

The study screen shows these counts in the same order. For example, `108 + 0 + 0` on the first sample card means 108 new cards, no learning cards, and no reviews due. The current card stays in the count until its rating is saved.

If `No cards due now` appears, check the daily limit and the next review time. When `Done.` appears, press ○ to return to deck details.

## Set the daily limit and card order

In deck details, select a setting with ↑↓ and change it with ←→. Majime saves each deck's settings separately.

**New cards / day** normally starts at six. Adjust it from 0 to 996 in steps of six. At zero, Learn and Due cards are still available. **Majime Sample** starts at 108, with a limit of 12 in each child deck. Study the parent to cycle through all nine topics or choose a child to focus on one. You can lower either limit at any time.

For **Randomize card order**, press → for On or ← for Off. Starting from a parent uses the parent's setting. Starting directly from a child uses that child's setting.

- **Off** shows due learning and relearning cards first, then reviews, then new cards. If nothing else is available, Majime can bring learning and relearning cards forward by up to 20 minutes.
- **On** assigns new cards one at a time to the child with the fewest new cards started today, breaking ties randomly. Cards directly in the parent form their own group. Within each group Majime picks candidates in ascending ID order, then mixes them with Learn and Due cards. It never brings cards forward across the 4 a.m. boundary.
- On your first day with Scientific Discoveries 2026, set the parent limit to six and turn randomization on to get one card from each of the six subjects.
- Starting from a parent respects child limits. Starting directly from a child applies only limits within that branch. Cards you start there also count against the parent's remaining allowance.

## Pause and resume

In the deck list, select a deck and press □ to pause it. Press □ again to resume. The footer shows **Pause** or **Unpause**. The pause badge shows the number of study days since the pause. Selecting Study while paused makes `Paused` blink. If you paused a parent, resume it from the parent. The message `Unpause a parent deck` tells you to go back up the tree.

Resuming on the same study day leaves due times unchanged. If the pause crosses 4 a.m., Majime postpones reviews by the number of study days that passed. It shifts learning and relearning by the actual duration of the pause. If you pause with five minutes left and resume the next day, the card is due five minutes after you resume. It may appear sooner if it qualifies for early study.

## Intervals and the calendar

The first rating of a new card normally gives an interval of one minute for Again, five minutes and 30 seconds for Hard, or ten minutes for Good. Good on the last learning step or Easy at any step moves the card to reviews scheduled in days. A missed review starts a ten-minute relearning step. The `<` in `Good(<10m)` means the card may appear early. Reviews never appear early.

**Reviewed today** on the home screen counts ratings saved across all decks since 4 a.m. Answering a card twice counts twice. Calendar rows run from Sunday at the top to Saturday at the bottom. An outline marks today. Four shades show how active each study day was relative to other days this year.

## Settings

| Setting | Default | How it works |
|---|---|---|
| Target retention | 85% | Choose 70–99%. Higher values shorten review intervals. Changes apply from the next rating and leave existing due dates intact. |
| Theme | Majime | Press ←→ to change colors. Majime is built in. |
| SFX | Chemical | Press ←→ to choose a set and preview its confirmation sound. △ still plays card audio when SFX is Off. |
| Debug mode | Off | Press ← for On or → for Off. SELECT opens the log only when enabled. |
| About | — | Press ○ to see the version, authors, and scheduling method. Press × to return. |

## Create a color theme

Copy `theme/myTheme.theme` in the same folder and rename the copy, for example to `Mist.theme`. Set all ten colors, one `#RRGGBB` value per line. Lines beginning with `;` are comments. Save, restart, and select the theme under **Settings → Theme**.

| Key | Used for |
|---|---|
| `background` | Screen background and future calendar dates |
| `panel` | Menu items, header, and footer backgrounds |
| `accent` | Selected row background, button icons, highlights, and today's outline |
| `text` | Normal text |
| `selected` | Selected row text |
| `activity0` | Days with no study |
| `activity1` through `activity4` | Study days from least to most active |

Choose distinct colors for `text` against both `background` and `panel`, and for `accent` against both `panel` and `selected`. Identical colors in any of those pairs prevent the theme from loading.

Majime supports up to 17 external themes including the bundled ones. Names are case-insensitive and can contain 1–12 ASCII letters, digits, hyphens, or underscores. Single digits and `Majime` are reserved. If a legacy Classic or classical theme is missing, Majime tries Hal. The fallback for an unavailable theme is Majime.

## Create a sound theme

Copy `sfx-theme/Chemical/` alongside the original, rename it to something like `MySound`, and replace the WAV files below. Restart and choose the folder under **Settings → SFX**.

| Move | Confirm | Back | Show answer | Save rating |
|---|---|---|---|---|
| `move.wav` | `open.wav` | `back.wav` | `flip.wav` | `saved.wav` |

Use 44.1 kHz, 16-bit mono PCM files up to 500 ms long. Majime plays each file at its recorded level. Missing or invalid files fall back to the corresponding Chemical sound. If that is also unavailable, the action is silent.

The limit is 32 sets including Pixel, Arcade, Glyphtone, and Chemical. Folder names are case-insensitive and can contain 1–16 ASCII letters, digits, hyphens, or underscores. `Off` and the single digits `0` through `6` are reserved.

## Troubleshooting

- **Characters appear as □.** Copy the entire `font/` folder from the PSP release next to `EBOOT.PBP`. Japanese, Korean, Chinese, Hebrew, Hindi, and Arabic need no language setting. `font/extra.mjf` adds symbols such as ɝ, ℝ, ⟹, and ☑ to card text. Some ideographs and emoji fall outside the fonts' coverage.
- **No card audio.** Press △ to play it. Playback is manual. Majime v0.1.64 and later can play MP3 and PCM clips in the order they appear on the card. If the answer has no audio, Majime uses the question's audio.
- **Settings or assets have no effect.** Turn on Debug mode, restart, and press SELECT. Check `[Theme]`, `[SFX]`, `[Audio]`, and `[Font]`. Scroll one line with ↑↓ or 11 lines with ←→. Majime resets `log.txt` when you enable debugging and when you start with debugging enabled.
- **Save error or power loss.** Check free space. Back up all of `db/`, including files such as `.db-answers` and `.db-wal`, then restart with the files in their original locations. If recovery fails, keep the files intact and check the log.
