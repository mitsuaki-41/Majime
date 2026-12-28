# Majime licenses and relinking instructions

The MIT License (`LICENSE`) covers Majime's original code, documentation, icons, sound effects, themes, and original sample questions and answers. Third-party code, fonts, and data are subject to the terms below. Rights to decks and media imported by users remain with their respective owners.

## Sample deck

The English questions and answers were written for Majime using [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) data and images. See `assets/sample/cards.tsv` in the repository or `Majime/Sample-sources.tsv` in the PSP ZIP for source links, image credits, and accession numbers for each question.

- [Wikidata](https://www.wikidata.org/wiki/Wikidata:Licensing) provides the structured item data used for facts, names, and formulas.
- The 11 nature photographs and their observation records were each marked CC0 on [iNaturalist](https://help.inaturalist.org/en/support/solutions/articles/151000173511-how-do-licenses-work-on-inaturalist-should-i-change-my-licenses-). Each row links to both records and credits the contributor.
- The 12 artwork images and collection records come from [The Cleveland Museum of Art, Open Access](https://www.clevelandart.org/open-access). Each selected record has a CC0 share license.

## pthread-embedded and relinking

The PSP build statically links [pthread-embedded](https://github.com/pspdev/pthread-embedded/tree/47a5f4d2504810f5f61750e06abcc0e5c28b7962). The GNU LGPL 2.1 applies to this library and its use. See `pthread-embedded-COPYING.LIB` for the full license and `pthread-embedded-COPYING.vita` for the MIT License covering Vita-specific changes. You may modify the work for your own use and reverse engineer it to debug those modifications.

The PSP ZIP includes `Majime/font/licenses/relink.tar.xz`. It contains the complete source for the library version used, Majime's unlinked object files, additional libraries, the icon, metadata, and a Makefile. You can study cards without extracting this archive.

On Linux, install [PSPDEV v20261203](https://github.com/pspdev/pspdev/releases/tag/v20261203), GNU Make, tar, and xz. Run these commands from `font/licenses/`, substituting your PSPDEV installation path.

```sh
export PSPDEV=/path/to/pspdev
export PATH="$PSPDEV/bin:$PATH"
tar -xJf relink.tar.xz
cd relink
# Modify the sources under pthread-embedded/ if needed.
make
```

`make` rebuilds the local `pthread-embedded/platform/psp/libpthread.a` and gives it priority when linking `EBOOT.PBP`. Check `Majime.map` for the files used by the linker. The build leaves your PSPDEV installation unchanged. If you redistribute a modified build, update the corresponding sources, relinking files, and notices to reflect your changes.

## Included components and sources

The PSP ZIP places the following documents in `font/licenses/`. In the source tree, see `assets/font/licenses/` for most notices, `vendor/sheenbidi/` for the original SheenBidi documents, and the repository root for Majime's LICENSE and this file.

| Component | Terms and included documents |
|---|---|
| [minimp3](https://github.com/lieff/minimp3/tree/928adbca79502dbeb4cd6dc8194c31c36228e221) | CC0 1.0, `minimp3-LICENSE`. The original headers are in `vendor/minimp3/`. |
| [STIX Two Math](https://github.com/google/fonts/tree/main/ofl/stixtwomath) | SIL OFL 1.1, `STIX-OFL.txt` |
| [IBM Plex](https://github.com/IBM/plex/tree/ba3013d72a8419a22c758cc51c44e04ac7ea565b/packages) | SIL OFL 1.1, `OFL.txt` and `Credits.txt` |
| [FreeType 2.11.0](https://github.com/freetype/freetype/tree/VER-2-11-0) | Distributed under the FreeType License, `freetype2-FTL.TXT`. See `freetype2-extra.txt` for BDF, PCF, hashing, and gzip notices. |
| [HarfBuzz 8.5.0](https://github.com/harfbuzz/harfbuzz/tree/8.5.0) | Old MIT, `harfbuzz-COPYING`. Microsoft's USE data is covered by `harfbuzz-ms-use-COPYING`. |
| [SheenBidi 3.1.0](https://github.com/Tehreer/SheenBidi/tree/v3.1.0) | Apache 2.0, `SheenBidi-LICENSE` and `SheenBidi-NOTICE`. The source is unmodified. |
| [Unicode data](https://www.unicode.org/license.txt) | Unicode License v3, `Unicode-LICENSE` |
| libpng, zlib, bzip2 | `libpng-LICENSE`, `zlib-README`, `bzip2-COPYING` |
| [PSPSDK](https://github.com/pspdev/pspsdk/tree/6958d673dc3f52e90c52e8f45ab079ec2941a04a), newlib | `PSPSDK-LICENSE`, `newlib-COPYING.NEWLIB`. The original newlib document includes terms for other platforms. |
| GCC runtime | GPLv3 with the [GCC Runtime Library Exception 3.1](https://gcc.gnu.org/onlinedocs/libstdc++/manual/license.html) |
| [SQLite](https://www.sqlite.org/copyright.html) | Public domain |

`extra.mjf` contains 32 rasterized glyphs from STIX Two Math 2.12. The converted font remains under the SIL OFL 1.1.

Majime's bitmap fonts (base, jp, kr, sc, tc) are conversions of IBM Plex Sans and its regional variants. The OFL continues to cover the converted fonts, including the embedded font, and their coverage data. Plex is a Reserved Font Name of the original authors. The Hebrew, Devanagari, and Arabic TTF files are unmodified originals.

Portions of this software are copyright © 2021 The FreeType Project (www.freetype.org). All rights reserved.

This product includes software developed by Muhammad Tayyab Akram.
