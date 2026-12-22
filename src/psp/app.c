#include "app.h"
#include "frequency.h"
#include "storage.h"
#include "font.h"
#include "theme.h"
#include <pspctrl.h>
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

App app;

static int open_selected(void)
{
    wait_for_close();
    Deck *deck = &app.decks[app.index];
    if (!store_open(&app.store, deck->path) || strcmp(deck->uuid, app.store.uuid)) {
        store_close(&app.store);
        message(1, "[DB] Media changed");
        return 0;
    }
    if (app.action == START_STUDY && deck->shuffle)
        app.store.shuffle_seed = (sceKernelGetSystemTimeLow() ^ (uint32_t)app.now) | 1u;
    return 1;
}

// Prepare storage only after a card was found, including on resume.
static int prepare_study(void)
{
    unsigned start = app.debug ? sceKernelGetSystemTimeLow() : 0;
    if (!store_begin_study(&app.store)) {
        if (app.store.answers.failed) {
            store_close(&app.store);
            message(1, "[DB] Cannot prepare answer log. Check storage");
            return 0;
        }
        message(1, "[DB] WAL unavailable. Using current journal");
    }
    if (app.debug) {
        char line[48];
        snprintf(line, sizeof(line), "[Study] Prepare %ums",
                 (sceKernelGetSystemTimeLow() - start + 500) / 1000);
        message(0, line);
    }
    return 1;
}

static void effect(enum Sound sound)
{
    if (app.sfx)
        audio_effect(sound);
}

static void load_card_fonts(void)
{
    // Older DBs mark every Han character as both Chinese and Japanese.
    fonts_load(font_flags(app.card.face[0]) | font_flags(app.card.face[1]));
    app.layout_dirty = 1;
}

void blink_notice(const char *text)
{
    snprintf(app.notice, sizeof(app.notice), "%s", text);
    app.dirty = 1;
    app.notice_next = 0;
}

static void fetch(int previous)
{
    Deck *d = &app.decks[app.index];
    int rc = next_card(&app.store, d->id, app.now, &d->counts, previous, &app.card);
    if (rc == 1) {
        if (!previous && !prepare_study())
            return;
        app.scene = STUDY;
        app.scroll = app.side = app.front_scroll = 0;
        app.rating = GOOD;
        load_card_fonts();
    } else {
        finish_study();
        app.scene = DETAIL;
        if (rc < 0)
            message(1, "[DB] Cannot read card");
        else if (previous)
            app.scene = COMPLETE;
        else
            blink_notice("No cards due now");
        fonts_load(app.list.fonts);
    }
}

static void preview_ratings(void)
{
    static const char *names[] = {"Again", "Hard", "Good", "Easy"};
    for (int i = 0; i < 4; ++i) {
        Memory next = schedule(app.card.memory, AGAIN + i, app.now, app.retention);
        char *label = app.rating_labels[i];
        size_t size = sizeof(app.rating_labels[i]);
        if (next.state == REVIEW) {
            // Day-based reviews are due at 04:00, not a multiple of 24 hours from now.
            int days = study_day(next.due) - study_day(app.now);
            if (days <= 30) {
                snprintf(label, size, "%s(%dd)", names[i], days);
            } else {
                // Round to tenths using 30.40 or 365.25 days per unit.
                int years = days > 365;
                int unit = years ? 36525 : 3040;
                int tenths = (days * 1000 + unit / 2) / unit;
                snprintf(label, size, "%s(%d.%d%s)", names[i], tenths / 10,
                         tenths % 10, years ? "y" : "mo");
            }
        } else {
            int seconds = (int)(next.due - app.now);
            int today = study_day(next.due) == study_day(app.now);
            int early = seconds <= LEARN_AHEAD &&
                        (today || app.index < 0 || !app.decks[app.index].shuffle);
            const char *prefix = early ? "<" : "";
            if (seconds % 60)
                snprintf(label, size, "%s(%s%dm%ds)", names[i], prefix, seconds / 60, seconds % 60);
            else
                snprintf(label, size, "%s(%s%dm)", names[i], prefix, seconds / 60);
        }
    }
}

void suspend_app(void)
{
    fonts_load(0);
    audio_stop();
    wait_for_close();
    if (!store_close(&app.store))
        message(1, "[DB] Check storage. Keep -answers file");
    message(0, "[Power] Suspended");
}

void resume_app(void)
{
    refresh();
    if (app.scene == STUDY && (!open_selected() || !still_current(&app.store, &app.card))) {
        store_close(&app.store);
        app.scene = DECKS;
        fonts_load(app.list.fonts);
        message(1, "[DB] Card changed on resume");
    }
    if (app.scene == STUDY && !prepare_study()) {
        app.scene = DECKS;
        fonts_load(app.list.fonts);
    }
    if (app.scene == STUDY) {
        load_card_fonts();
        if (app.side)
            preview_ratings();
    }
    message(0, "[Power] Resumed");
}

void start_app(void)
{
    app.retention = DEFAULT_RETENTION;
    char sfx[80] = DEFAULT_SFX;
    app.dirty = 1;
    sceIoMkdir("ms0:/PSP", 0777);
    sceIoMkdir("ms0:/PSP/GAME", 0777);
    sceIoMkdir("ms0:/PSP/GAME/Majime", 0777);
    sceIoMkdir(ROOT "db", 0777);
    int debug = 0, invalid = 0;
    char theme[80] = DEFAULT_THEME;
    FILE *f = fopen(ROOT "settings.ini", "r");
    if (f) {
        // Read debug mode before loading themes or touching the log file.
        char line[sizeof(theme)];
        while (fgets(line, sizeof(line), f)) {
            int value;
            char extra;
            line[strcspn(line, "\r\n")] = 0;
            if (!strncmp(line, "theme=", 6)) {
                strcpy(theme, line + 6);
            } else if (sscanf(line, "retention=%d %c", &value, &extra) == 1 &&
                       value >= MIN_RETENTION && value <= MAX_RETENTION)
                app.retention = value;
            else if (!strncmp(line, "sfx=", 4)) {
                strcpy(sfx, line + 4);
            } else if (sscanf(line, "debug=%d %c", &value, &extra) == 1 && (value == 0 || value == 1))
                debug = value;
            else if (strncmp(line, "new=", 4))
                invalid = 1;
        }
        fclose(f);
    }
    set_debug_mode(debug);
    if (invalid)
        message(LOG_ONLY_WARNING, "[Settings] Invalid config");
    themes_load();
    sfx_init(sfx);
    // v0.1.3 and earlier stored a built-in theme index.
    static const char *const legacy[] = {"Dark", "Light", "Anki", "Ambience"};
    const char *name = theme;
    if (theme[0] >= '0' && theme[0] <= '3' && !theme[1])
        name = legacy[theme[0] - '0'];
    int index = theme_by_name(name);
    if (index < 0 && !strcasecmp(name, "classical"))
        index = theme_by_name("Classic");
    if (index < 0 && (!strcasecmp(name, "Classic") || !strcasecmp(name, "classical")))
        index = theme_by_name("Hal");
    if (index < 0)
        message(LOG_ONLY_WARNING, "[Theme] Missing theme. Using " DEFAULT_THEME);
    app.theme = index < 0 ? 0 : index;
    refresh();
    message(0, "[App] Ready");
}

static void settings(int delta)
{
    if (app.setting == RETENTION) {
        int target = app.retention + delta;
        if (target < MIN_RETENTION || target > MAX_RETENTION)
            return;
        app.retention = target;
    } else if (app.setting == THEME) {
        app.theme = (app.theme + delta + theme_count) % theme_count;
    } else if (app.setting == DEBUG_MODE) {
        set_debug_mode(delta < 0);
    } else {
        sfx_select((app.sfx + delta + sfx_count) % sfx_count);
        effect(OPEN);
    }
    FILE *f = fopen(ROOT "settings.ini", "w");
    if (!f) {
        message(1, "[Settings] Cannot save");
        return;
    }
    int ok = fprintf(f, "theme=%s\nretention=%d\nsfx=%s\ndebug=%d\n",
                     themes[app.theme].name, app.retention, sfx_names[app.sfx], app.debug);
    if (fclose(f) || ok < 0)
        message(1, "[Settings] Write failed");
}

static void change_limit(Deck *d, int delta)
{
    int limit = d->counts.limit + delta * NEW_STEP;
    if (limit < 0 || limit > MAX_NEW || !open_selected())
        return;
    if (set_new_limit(&app.store, d->id, limit)) {
        d->counts.limit = limit;
        effect(MOVE);
    } else {
        message(1, "[DB] Cannot save deck limit");
    }
    close_deck_edit(1);
}

static void change_shuffle(Deck *d, int enabled)
{
    if (d->shuffle == enabled || !open_selected())
        return;
    int changed = set_shuffle(&app.store, d->id, enabled);
    close_deck_edit(changed && study_day(app.now + LEARN_AHEAD) != app.day);
    if (changed) {
        d->shuffle = enabled;
        effect(MOVE);
    } else {
        message(1, "[DB] Cannot save card order");
    }
}

static void change_pause(Deck *d, int pause)
{
    if (pause == !!d->owner)
        return;
    if (d->owner && d->owner != d->id) {
        blink_notice("Unpause a parent deck");
        return;
    }
    if (!open_selected())
        return;
    int changed = set_pause(&app.store, d->id, pause, app.now);
    store_close(&app.store);
    refresh();
    if (changed)
        effect(MOVE);
    else {
        message(1, "[Pause] Check paused subdecks or storage");
        blink_notice("Check paused subdecks or storage");
    }
}

static void rate_card(void)
{
    unsigned start = 0, saved = 0;
    StorageStats io = {0};
    if (app.debug) {
        storage_begin_stats();
        start = sceKernelGetSystemTimeLow();
    }
    int ok = save_rating(&app.store, &app.card, app.rating, app.now, app.retention);
    if (app.debug) {
        saved = sceKernelGetSystemTimeLow();
        io = storage_end_stats();
    }
    if (!ok) {
        if (app.store.answers.failed) {
            store_close(&app.store);
            app.scene = DECKS;
            refresh();
            message(1, "[DB] Save interrupted. Check storage and counts");
        } else {
            message(1, "[DB] Not saved. Retry or go back");
        }
        return;
    }
    calendar_add(&app.calendar, app.calendar.today, 1);
    fetch(app.card.id);
    if (app.debug) {
        unsigned loaded = sceKernelGetSystemTimeLow();
        char line[72];
        snprintf(line, sizeof(line), "[IO] Write %ums x%u / Sync %ums x%u",
                 (io.write_us + 500) / 1000, io.writes, (io.sync_us + 500) / 1000, io.syncs);
        message(0, line);
        if (io.peak_us >= 50000) {
            snprintf(line, sizeof(line), "[%s] %uB @%llu Seek %ums Write %ums",
                     io.peak_file, io.peak_bytes, io.peak_offset,
                     (io.seek_us + 500) / 1000, (io.transfer_us + 500) / 1000);
            message(0, line);
        }
        if (io.db_writes) {
            snprintf(line, sizeof(line), "[IO] DB writes x%u", io.db_writes);
            message(0, line);
        }
        snprintf(line, sizeof(line), "[Study] Save %ums / Next %ums",
                 (saved - start + 500) / 1000, (loaded - saved + 500) / 1000);
        message(0, line);
    }
    effect(SAVED);
}

static void study(unsigned keys, int dx, int dy)
{
    if (keys & PSP_CTRL_TRIANGLE) {
        audio_play(app.card.audio[app.side]);
    } else if (keys & PSP_CTRL_CIRCLE) {
        audio_stop();
        if (!app.side) {
            app.front_scroll = app.scroll;
            app.side = 1;
            app.layout_dirty = 1;
            app.scroll = 0;
            preview_ratings();
            effect(FLIP);
        } else {
            rate_card();
        }
    } else if (dx && app.side) {
        if (app.rating + dx < AGAIN || app.rating + dx > EASY)
            return;
        app.rating += dx;
        effect(MOVE);
    } else if ((dy > 0 && !app.bottom) || (dy < 0 && app.scroll)) {
        app.scroll += dy;
    }
}

int notice_visible(uint64_t now)
{
    enum { HALF_TICKS = UI_PERIOD_TICKS / 2 };
    if (app.logs || !app.notice[0]) {
        app.notice_next = 0;
        return 0;
    }
    // Anchor both phases to the first frame so late frames never accumulate drift.
    if (!app.notice_next)
        app.notice_start = now;
    unsigned phase = ui_phase(now - app.notice_start);
    int visible = phase < HALF_TICKS;
    app.notice_next = now + delay_us((visible ? HALF_TICKS : UI_PERIOD_TICKS) - phase);
    return visible;
}

void input(unsigned keys)
{
    if (!app.debug)
        keys &= ~PSP_CTRL_SELECT;
    if (!keys)
        return;
    int dy = !!(keys & PSP_CTRL_DOWN) - !!(keys & PSP_CTRL_UP);
    int dx = !!(keys & PSP_CTRL_RIGHT) - !!(keys & PSP_CTRL_LEFT);
    app.dirty = 1;
    if (keys & PSP_CTRL_SELECT) {
        app.logs ^= 1;
        if (app.logs)
            app.stats_next = 0;  // Include disk usage on the first log frame.
        else
            reset_gif_stats();
        app.notice_next = 0;
        app.offset = 0;
        return;
    }
    if (app.logs) {
        int size = logged < LINES ? logged : LINES;
        app.offset -= dy + dx * LOG_ROWS;
        if (app.offset > size - LOG_ROWS)
            app.offset = size - LOG_ROWS;
        if (app.offset < 0)
            app.offset = 0;
        return;
    }
    if ((app.scene == HOME || app.scene == COMPLETE) &&
        (keys & PSP_CTRL_CROSS))
        return;
    app.notice[0] = 0;
    app.notice_next = 0;
    if (keys & PSP_CTRL_CROSS) {
        audio_stop();
        if (app.scene == STUDY && app.side) {
            app.side = 0;
            app.layout_dirty = 1;
            app.scroll = app.front_scroll;
            effect(BACK);
            return;
        }
        if (app.scene == STUDY) {
            unsigned start = app.debug ? sceKernelGetSystemTimeLow() : 0;
            finish_study();
            app.scene = DETAIL;
            fonts_load(app.list.fonts);
            if (app.debug) {
                char line[48];
                snprintf(line, sizeof(line), "[Study] Back %ums",
                         (sceKernelGetSystemTimeLow() - start + 500) / 1000);
                message(0, line);
            }
        } else if (app.scene == ABOUT) {
            app.scene = SETTINGS;
        } else if (app.scene == DETAIL) {
            show_decks();
        } else {
            app.scene = HOME;
            deck_list_reset();
            fonts_load(0);
        }
        effect(BACK);
        return;
    }
    int ok = keys & PSP_CTRL_CIRCLE;
    enum Scene scene = app.scene;
    switch (scene) {
    case HOME:
        if (dy)
            app.home ^= 1;
        if (ok) {
            if (app.home)
                app.scene = SETTINGS;
            else
                show_decks();
        }
        break;
    case SETTINGS:
        if (dy)
            app.setting = (app.setting + dy + SETTING_COUNT) % SETTING_COUNT;
        if (app.setting == ABOUT_ITEM) {
            if (ok) {
                app.scene = ABOUT;
                effect(OPEN);
            } else if (dy) {
                effect(MOVE);
            }
            return;
        }
        // Ignore redundant directions before both the settings write and MOVE sound.
        if (app.setting == DEBUG_MODE && app.debug == (dx < 0))
            dx = 0;
        if (dx) {
            settings(dx);
            if (app.setting == SFX)
                return;
        }
        break;
    case ABOUT:
        return;
    case DECKS:
        app.marquee_next = 0;
        if (app.index >= 0 && ok) {
            app.scene = DETAIL;
            app.action = app.decks[app.index].owner ? PAUSE_DECK : START_STUDY;
        } else {
            if (deck_list_move(dx, dy))
                effect(MOVE);
            return;
        }
        break;
    case DETAIL:
        if (dy)
            app.action = (app.action + dy + ACTION_COUNT) % ACTION_COUNT;
        if (app.action != START_STUDY) {
            if (dx && app.action == PAUSE_DECK)
                change_pause(&app.decks[app.index], dx < 0);
            else if (dx && app.action == RANDOMIZE)
                change_shuffle(&app.decks[app.index], dx > 0);
            else if (dx)
                change_limit(&app.decks[app.index], dx);
            else if (dy)
                effect(MOVE);
            return;
        }
        if (ok) {
            if (app.decks[app.index].owner)
                blink_notice("Paused");
            else if (open_selected())
                fetch(0);
        }
        break;
    case STUDY:
        study(keys, dx, dy);
        return;
    case COMPLETE:
        if (ok) {
            app.scene = DETAIL;
            fonts_load(app.list.fonts);
            effect(BACK);
        }
        return;
    }
    if (ok && scene != SETTINGS)
        effect(OPEN);
    else if (dy || (dx && scene == SETTINGS))
        effect(MOVE);
}
