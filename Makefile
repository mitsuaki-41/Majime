.PHONY: psp test
psp: sfx-files
	@command -v psp-config >/dev/null || { echo "Add PSPDEV/bin to PATH (psp-config required)" >&2; exit 1; }
	@mkdir -p build
	$(MAKE) -C build -f ../Makefile.psp EBOOT.PBP

test: sfx-files build/test_pause build/test_picture build/test_storage build/test_study build/test_app build/test_audio build/test_wrap
	./build/test_pause
	./build/test_picture
	$(PYTHON) tests/test_audio_files.py
	$(PYTHON) tests/test_sfx.py
	$(PYTHON) tests/test_font.py
	./build/test_wrap
	@db=$$(mktemp build/test.XXXXXX); trap 'unlink "$$db"' EXIT; ./build/test_study "$$db"
	$(PYTHON) -c 'import subprocess,tempfile; d=tempfile.TemporaryDirectory(); subprocess.run(["./build/test_storage", d.name + "/study.db"], check=True)'
	$(PYTHON) tests/test_app.py

build/test_wrap: tests/test_wrap.c src/core/wrap.c src/core/wrap.h
	@mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror -Isrc/core tests/test_wrap.c src/core/wrap.c -o $@

build/test_pause: tests/test_pause.c src/core/pause.c src/core/pause.h
	@mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror -Isrc/core tests/test_pause.c src/core/pause.c -o $@

PYTHON ?= python3
SQLITE_CFLAGS ?= $(shell pkg-config --cflags sqlite3 2>/dev/null)
SQLITE_LIBS ?= -lsqlite3
CORE = src/core/store.c src/core/answers.c src/core/fsrs.c src/core/pause.c

build/test_storage: tests/test_storage.c src/psp/storage.c src/psp/storage.h $(CORE) $(wildcard src/core/*.h tests/host/*.h)
	@mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror -Itests/host -Isrc/core -Isrc/psp $(SQLITE_CFLAGS) tests/test_storage.c src/psp/storage.c $(CORE) $(SQLITE_LIBS) -lm -o $@

build/test_study: tests/test_study.c $(CORE) $(wildcard src/core/*.h)
	@mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror -Isrc/core $(SQLITE_CFLAGS) tests/test_study.c $(CORE) $(SQLITE_LIBS) -lm -o $@

ZLIB_CFLAGS ?= $(shell pkg-config --cflags zlib 2>/dev/null)
ZLIB_LIBS ?= -lz
build/test_picture: tests/test_picture.c src/core/picture.c src/core/picture.h
	@mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror -Isrc/core $(SQLITE_CFLAGS) $(ZLIB_CFLAGS) tests/test_picture.c src/core/picture.c $(SQLITE_LIBS) $(ZLIB_LIBS) -o $@

# Optional checks and sample regeneration can use a checkout or an extracted release.
IMPORTER ?= ../majime-import/majime-import
.PHONY: sample test-compat
sample:
	$(PYTHON) tools/sample.py --importer "$(IMPORTER)"

test-compat: build/test_compat
	$(PYTHON) tests/check_import.py "$(IMPORTER)"

build/test_compat: tests/test_compat.c $(CORE) $(wildcard src/core/*.h)
	@mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror -Isrc/core $(SQLITE_CFLAGS) tests/test_compat.c $(CORE) $(SQLITE_LIBS) -lm -o $@

FONT = src/core/font.c src/core/font_data.S
THEME = src/psp/theme.c src/psp/sfx.c

build/test_app: $(THEME) src/psp/theme.h $(FONT) assets/font/base.mjf assets/font/coverage.bin tests/test_app.c src/psp/app.c src/psp/diagnostics.c src/psp/catalog.c src/psp/deck_list.c src/psp/app.h src/psp/storage.h src/psp/marquee.h $(CORE) $(wildcard src/core/*.h tests/host/*.h)
	@mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror -Itests/host -Isrc/core -Isrc/psp $(SQLITE_CFLAGS) tests/test_app.c src/psp/app.c src/psp/diagnostics.c src/psp/catalog.c src/psp/deck_list.c $(THEME) $(FONT) $(CORE) $(SQLITE_LIBS) -lm -o $@

.PHONY: package
package: psp
	$(MAKE) -C build -f ../Makefile.psp relink-inputs.mk
	$(PYTHON) tools/package.py

.PHONY: sfx-generate
sfx-generate:
	$(PYTHON) tools/chiptune.py
	$(PYTHON) tools/glyphtone.py
	$(PYTHON) tools/chemical.py

.PHONY: sfx-files
sfx-files:
	$(PYTHON) tools/sfx.py --export build/sfx-theme

.PHONY: sfx-preview
sfx-preview:
	$(PYTHON) tools/sfx.py --preview build/sfx

build/test_audio: tests/test_audio.c src/psp/audio.c src/core/recording.c $(wildcard vendor/minimp3/*.h) src/psp/app.h $(wildcard src/core/*.h tests/host/*.h)
	@mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror -Itests/host -Isrc/core -Isrc/psp $(SQLITE_CFLAGS) -Ivendor/minimp3 tests/test_audio.c src/psp/audio.c src/core/recording.c $(SQLITE_LIBS) -lm -o $@

# Host verification of the same shaping code used on PSP.
TEXT_CFLAGS ?= $(shell pkg-config --cflags harfbuzz freetype2)
TEXT_LIBS ?= $(shell pkg-config --libs harfbuzz freetype2)
SHEEN_DIR = vendor/sheenbidi
build/sheen_host.o: Makefile $(wildcard $(SHEEN_DIR)/Source/*.c $(SHEEN_DIR)/Source/*/* $(SHEEN_DIR)/Headers/SheenBidi/*)
	@mkdir -p build
	$(CC) -std=c11 -O2 -DSB_CONFIG_UNITY -DSB_CONFIG_DISABLE_SCRATCH_MEMORY -I$(SHEEN_DIR)/Headers -I$(SHEEN_DIR)/Source -c $(SHEEN_DIR)/Source/SheenBidi.c -o $@

build/test_shaping: tests/test_shaping.c src/core/shaping.c src/core/shaping.h src/core/font.c src/core/font.h src/core/font_data.S src/core/wrap.h assets/font/base.mjf assets/font/coverage.bin build/sheen_host.o
	$(CC) -std=c11 -Wall -Wextra -Werror -Isrc/core -I$(SHEEN_DIR)/Headers $(TEXT_CFLAGS) tests/test_shaping.c src/core/shaping.c $(FONT) build/sheen_host.o $(TEXT_LIBS) -o $@

.PHONY: test-shaping
test-shaping: build/test_shaping
	./build/test_shaping

.PHONY: test-package
test-package: package
	$(PYTHON) tests/test_package.py
