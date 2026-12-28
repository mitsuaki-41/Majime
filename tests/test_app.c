#define _POSIX_C_SOURCE 200809L
#include <pspkernel.h>
#include <pspiofilemgr_devctl.h>
#include <malloc.h>
#include "app.h"
#include "storage.h"
#include "font.h"
#include "theme.h"
#include <dirent.h>
#include "marquee.h"
#include <pspctrl.h>
#include <pspiofilemgr.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Hold the close job until explicitly run or joined, without timing races.
static int (*job)(SceSize, void *);
static int running, fail_start, opens;
int sceKernelCreateThread(const char *name, int (*run)(SceSize, void *), int priority,
                          unsigned stack, unsigned attr, void *options)
{
    (void)name; (void)priority; (void)stack; (void)attr; (void)options;
    assert(!job);
    job = run;
    return 42;
}
int sceKernelStartThread(int thread, SceSize size, void *args)
{
    assert(thread == 42 && job && !size && !args);
    if (fail_start)
        return -1;
    running = 1;
    return 0;
}
int sceKernelWaitThreadEnd(int thread, unsigned *timeout)
{
    assert(thread == 42 && job && !timeout);
    if (running)
        assert(job(0, NULL) == 0);
    running = 0;
    return 0;
}
int sceKernelDeleteThread(int thread)
{
    assert(thread == 42 && job && !running);
    job = NULL;
    return 0;
}
int sceKernelReferThreadStatus(int thread, SceKernelThreadInfo *info)
{
    assert(thread == 42 && job);
    info->status = running ? 1 : PSP_THREAD_STOPPED;
    return 0;
}

struct sqlite3_api_routines;
static int on_open(sqlite3 *db, char **error, const struct sqlite3_api_routines *api)
{
    (void)db; (void)error; (void)api;
    assert(!job);
    ++opens;
    return SQLITE_OK;
}

static int cpu_reads, ram_reads, disk_reads, measuring;

SceUID __wrap_sceKernelAllocPartitionMemory(SceUID, const char *, int, SceSize, void *);
SceUID __real_sceKernelAllocPartitionMemory(SceUID part, const char *name, int type,
                                            SceSize size, void *addr)
{
    (void)part; (void)name; (void)type; (void)size; (void)addr;
    return 42;
}
SceSize sceKernelTotalFreeMemSize(void) { return 512 * 1024; }

int sceKernelReferSystemStatus(SceKernelSystemStatus *status)
{
    ++cpu_reads;
    status->idleClocks.low = cpu_reads * 100;
    return 0;
}
struct mallinfo mallinfo(void)
{
    ++ram_reads;
    return (struct mallinfo){8 * 1024 * 1024};
}
int sceIoDevctl(const char *device, unsigned cmd, void *in, int in_size, void *out, int out_size)
{
    assert(!strcmp(device, "ms0:") && cmd == SCE_PR_GETDEV && in_size == sizeof(SceDevctlCmd));
    assert(!out && !out_size);
    ++disk_reads;
    *((SceDevctlCmd *)in)->dev_inf = (SceDevInf){100, 25};
    return 0;
}
static StorageStats simulated_io;

void storage_begin_stats(void)
{
    assert(app.debug && !measuring);
    measuring = 1;
}
StorageStats storage_end_stats(void)
{
    assert(app.debug && measuring);
    measuring = 0;
    return simulated_io;
}
unsigned sceKernelGetSystemTimeLow(void)
{
    static unsigned ticks;
    return ticks += 1000;
}
// Expected menu positions with all four preset folders installed.
enum { SFX_PIXEL = 1, SFX_ARCADE, SFX_GLYPHTONE, SFX_CHEMICAL };
static int clip;
void audio_load_effects(const char *folder, const char *fallback)
{
    if (fallback)
        assert(folder && strcmp(folder, fallback) && !strcmp(fallback, ROOT "sfx-theme/Chemical"));
    if (folder)
        assert(!strcmp(strrchr(folder, '/') + 1, sfx_names[app.sfx]));
    else
        assert(!app.sfx);
}
static int sounds;
static int active_fonts, fonts_at_sound, font_calls;
static enum Sound last_sound;
void audio_effect(enum Sound sound)
{
    fonts_at_sound = active_fonts;
    last_sound = sound;
    ++sounds;
}
void audio_stop(void) { clip = 0; }
void audio_play(int id) { clip = id; }
void fonts_load(int flags) { active_fonts = flags; ++font_calls; }
int sceIoMkdir(const char *path, int mode) { return mkdir(path, mode); }
int sceIoGetstat(const char *path, SceIoStat *info)
{
    struct stat st;
    if (stat(path, &st))
        return -1;
    info->st_size = st.st_size;
    info->sce_st_mtime = (ScePspDateTime){st.st_mtim.tv_sec, st.st_mtim.tv_nsec};
    return 0;
}
static DIR *theme_dir;
static int index_db;
int sceIoDopen(const char *path)
{
    if (!strcmp(path, ROOT "theme") || !strcmp(path, ROOT "sfx-theme")) {
        theme_dir = opendir(path);
        return theme_dir ? 2 : -1;
    }
    index_db = 0;
    return strcmp(path, ROOT "db") ? -1 : 1;
}
int sceIoDclose(int fd) { return fd == 2 ? closedir(theme_dir) : 0; }
int sceIoDread(int fd, SceIoDirent *item)
{
    if (fd == 2) {
        struct dirent *entry = readdir(theme_dir);
        if (!entry)
            return 0;
        struct stat st;
        assert(!fstatat(dirfd(theme_dir), entry->d_name, &st, 0));
        item->d_stat.st_mode = S_ISDIR(st.st_mode) ? 0x1000 : 0;
        strcpy(item->d_name, entry->d_name);
        return 1;
    }
    if (index_db == 2)
        return 0;
    const char *path = index_db++ ? ROOT "db/other.db" : ROOT "db/test.db";
    if (sceIoGetstat(path, &item->d_stat) < 0)
        return 0;
    strcpy(item->d_name, strrchr(path, '/') + 1);
    return 1;
}

static void test_font_selection(void)
{
    assert(!font_flags("English café Ελληνικά Русский"));
    assert(font_flags("ɝ ℝ ☑") == FONT_EXTRA);
    assert(font_flags("あ 한 语 ⟹") == (FONT_JP | FONT_KR | FONT_SC | FONT_EXTRA));
    assert(font_flags("ℤ א ह ب") == (FONT_EXTRA | FONT_COMPLEX));
    assert(font_flags("日本語") == FONT_JP);
    assert(font_flags("あいう カタカナ") == FONT_JP);
    assert(font_flags("한국어。") == FONT_KR);
    assert(font_flags("简体中文") == FONT_SC);
    assert(font_flags("繁體中文") == FONT_TC);
    assert(font_flags("あ 한 语") == (FONT_JP | FONT_KR | FONT_SC));
    const char *text = "🙂あ\xe3";
    assert(!font_next(&text) && font_next(&text) == 0x3042);
    assert(!font_next(&text) && !*text);
}

static void test_marquee(void)
{
    assert(!marquee_frame(235, 235, 0).delay);
    assert(!marquee_frame(90, 235, 5000000).delay);
    // At the last letter the next copy enters from the right after a gap.
    for (int width = 250; width <= 500; width += 250) {
        int viewport = width == 250 ? 235 : 424;
        uint64_t cycle = 1000000 + (width + 24) * 40000;
        for (int pass = 0; pass < 3; ++pass) {
            uint64_t t = cycle * pass;
            Marquee head = marquee_frame(width, viewport, t);
            assert(!head.offset && head.delay == 1040000);
            Marquee tail = marquee_frame(width, viewport, t + 1000000 + (width - viewport) * 40000);
            assert(tail.offset == width - viewport && tail.repeat == viewport + 24);
            Marquee both = marquee_frame(width, viewport, t + cycle - 80 * 40000);
            assert(both.offset < width && both.repeat == 80);
            Marquee last = marquee_frame(width, viewport, t + cycle - 1);
            assert(last.repeat == 1 && last.delay == 1);
        }
    }
}

static void test_deck_scrolling(void)
{
    app.scene = DECKS;
    app.count = 7;
    for (int i = 0; i < app.count; ++i)
        app.decks[i].id = i + 1;
    deck_list_restore();
    for (int i = 1; i < 6; ++i) {
        assert(deck_list_move(0, 1));
        assert(app.list.cursor == i && app.list.top == 0);
    }
    assert(deck_list_move(0, 1));
    assert(app.list.cursor == 6 && app.list.top == 1);
    assert(deck_list_move(0, 1));
    assert(app.list.cursor == 0 && app.list.top == 0);
    memset(&app, 0, sizeof(app));
}

static void test_deck_list(void)
{
    sqlite3 *db;
    assert(sqlite3_open(ROOT "db/test.db", &db) == SQLITE_OK);
    assert(sqlite3_exec(db,
        "INSERT INTO decks(id,name) VALUES(3,'A::First');"
        "INSERT INTO decks(id,name) VALUES(4,'A::First::日本語');"
        "INSERT INTO decks(id,name) VALUES(5,'A::Second');"
        "INSERT INTO decks(id,name) VALUES(6,'A::Third');"
        "INSERT INTO decks(id,name) VALUES(7,'A-Other');"
        "INSERT INTO tree SELECT id,id FROM decks WHERE id>=3;"
        "INSERT INTO tree VALUES(1,3);INSERT INTO tree VALUES(1,4);"
        "INSERT INTO tree VALUES(3,4);INSERT INTO tree VALUES(1,5);"
        "INSERT INTO tree VALUES(1,6);"
        "INSERT INTO cards(front,back) VALUES('Nested','한국어 简体中文 worker‟s ‟quoted”');"
        "INSERT INTO card_state(id,deck) VALUES(last_insert_rowid(),4)",
        NULL, NULL, NULL) == SQLITE_OK);
    sqlite3_close(db);
    // This package also has a deck named A with id 1.
    assert(sqlite3_open(ROOT "db/other.db", &db) == SQLITE_OK);
    assert(sqlite3_exec(db, "INSERT INTO decks(id,name) VALUES(2,'A::Other');"
                        "INSERT INTO tree VALUES(2,2);INSERT INTO tree VALUES(1,2);",
                        NULL, NULL, NULL) == SQLITE_OK);
    sqlite3_close(db);
    input(PSP_CTRL_CROSS);
    assert(app.scene == HOME && app.index == -1);
    app.sfx = SFX_PIXEL;
    int before_open = sounds;
    input(PSP_CTRL_CIRCLE);
    DeckList *list = &app.list;
    assert(app.scene == DECKS && app.count == 9 && list->size == 4);
    // A collapsed Japanese title must be ready before the first audio block.
    assert(sounds == before_open + 1 && last_sound == OPEN && fonts_at_sound == FONT_JP);
    int after_load = font_calls;
    assert(app.index == 0 && app.decks[0].branch && !app.decks[0].expanded);
    input(PSP_CTRL_DOWN);
    assert(!strcmp(app.decks[app.index].name, "A-Other"));
    input(PSP_CTRL_UP);
    input(PSP_CTRL_RIGHT);
    assert(list->size == 7 && app.decks[0].expanded);
    input(PSP_CTRL_DOWN);
    assert(!strcmp(app.decks[app.index].name, "First"));
    assert(app.decks[app.index].depth == 1 && app.decks[app.index].branch);
    input(PSP_CTRL_UP);
    assert(!strcmp(app.decks[app.index].name, "Third"));
    input(PSP_CTRL_DOWN);
    assert(!strcmp(app.decks[app.index].name, "First"));
    input(PSP_CTRL_RIGHT);
    input(PSP_CTRL_DOWN);
    assert(list->size == 8 && app.decks[app.index].depth == 2);
    assert(!strcmp(app.decks[app.index].name, "日本語"));
    int before_move = sounds;
    input(PSP_CTRL_DOWN);
    input(PSP_CTRL_UP);
    assert(list->cursor == 2 && sounds == before_move);
    assert(font_calls == after_load);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == DETAIL && app.decks[app.index].id == 4);
    int before_study = sounds;
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == STUDY && !strcmp(app.card.face[0], "Nested"));
    assert(!strcmp(app.card.face[1], "한국어 简体中文 worker‟s ‟quoted”"));
    assert(sounds == before_study + 1 && last_sound == OPEN);
    assert(active_fonts == (FONT_KR | FONT_SC));
    suspend_app();
    assert(!active_fonts);
    resume_app();
    assert(active_fonts == (FONT_KR | FONT_SC));
    assert(app.scene == STUDY && app.decks[app.index].id == 4);
    input(PSP_CTRL_CIRCLE);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == STUDY && app.card.memory.state == LEARN_TWO);
    input(PSP_CTRL_CIRCLE);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == COMPLETE && !app.store.db);
    assert(app.decks[0].counts.introduced == 1 && app.decks[1].counts.introduced == 1);
    service_close();
    assert(running);
    assert(app.decks[app.index].counts.introduced == 1);
    int before_cross = sounds;
    input(PSP_CTRL_CROSS);
    assert(app.scene == COMPLETE && sounds == before_cross);
    input(PSP_CTRL_SELECT);
    input(PSP_CTRL_CIRCLE);
    assert(app.logs && app.scene == COMPLETE);
    input(PSP_CTRL_SELECT);
    suspend_app();
    assert(!job);
    resume_app();
    assert(app.scene == COMPLETE && app.decks[app.index].id == 4);
    input(PSP_CTRL_CROSS);
    assert(app.scene == COMPLETE);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == DETAIL);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == DETAIL && !strcmp(app.notice, "No cards due now"));
    assert(access(ROOT "db/test.db-answers", F_OK) != 0);
    fail_start = 1;
    service_close();
    fail_start = 0;
    assert(!job && !strcmp(app.notice, "[DB] Closing on main thread"));
    // The close warning replaced the blinking notice. Retry with a normal close.
    input(PSP_CTRL_CIRCLE);
    wait_for_close();
    assert(!strcmp(app.notice, "No cards due now"));
    uint64_t start = 5000000000ULL;
    assert(notice_visible(start) && app.notice_next == start + 925926);
    assert(notice_visible(start + 925925));
    assert(!notice_visible(start + 925926) && app.notice_next == start + 1851852);
    assert(!notice_visible(start + 1851851));
    assert(notice_visible(start + 1851852));
    // A skipped frame must not move the next edge.
    assert(!notice_visible(start + 6700000));
    assert(app.notice_next == start + 7407408);
    // No accumulated rounding error after 54 complete cycles.
    assert(!notice_visible(start + 99999999) && app.notice_next == start + 100000000);
    assert(notice_visible(start + 100000000));
    input(PSP_CTRL_SELECT);
    assert(!app.notice_next && !notice_visible(start + 101000000));
    input(PSP_CTRL_SELECT);
    assert(notice_visible(start + 102000000) && app.notice_next == start + 102925926);
    input(PSP_CTRL_CROSS);
    assert(!app.notice_next && !notice_visible(start + 103000000));
    assert(app.scene == DECKS && list->size == 8 && list->cursor == 2);
    input(PSP_CTRL_LEFT);
    assert(list->cursor == 1);
    input(PSP_CTRL_UP);
    assert(!strcmp(app.decks[app.index].name, "Third"));
    input(PSP_CTRL_DOWN);
    assert(list->cursor == 1);
    input(PSP_CTRL_LEFT);
    assert(list->size == 7 && !app.decks[app.index].expanded);
    input(PSP_CTRL_DOWN);
    assert(!strcmp(app.decks[app.index].name, "Second"));
    for (int i = 0; i < 3; ++i)
        input(PSP_CTRL_DOWN);
    assert(!strcmp(app.decks[app.index].name, "Second"));
    input(PSP_CTRL_LEFT);
    assert(list->cursor == 0);
    input(PSP_CTRL_UP);
    assert(list->cursor == 6 && list->top == 1);
    assert(app.decks[app.index].branch && !app.decks[app.index].expanded);
    input(PSP_CTRL_RIGHT);
    assert(list->size == 8 && list->top == 2);
    input(PSP_CTRL_DOWN);
    assert(!strcmp(app.decks[app.index].name, "Other"));
    input(PSP_CTRL_UP);
    input(PSP_CTRL_DOWN);
    assert(list->cursor == 7 && list->top == 2);
    input(PSP_CTRL_LEFT);
    input(PSP_CTRL_CIRCLE);
    input(PSP_CTRL_UP);
    input(PSP_CTRL_LEFT);
    assert(app.decks[app.index].owner == 1);
    input(PSP_CTRL_CROSS);
    input(PSP_CTRL_DOWN);
    input(PSP_CTRL_CIRCLE);
    assert(app.action == PAUSE_DECK && app.decks[app.index].id == 2);
    input(PSP_CTRL_RIGHT);
    assert(!strcmp(app.notice, "Unpause a parent deck"));
    assert(notice_visible(start) && app.notice_next == start + 925926);
    assert(!notice_visible(start + 925926) && notice_visible(start + 1851852));
    assert(app.decks[app.index].owner == 1);
    input(PSP_CTRL_CROSS);
    assert(!notice_visible(start + 12000000) && app.decks[app.index].owner == 1);
    input(PSP_CTRL_LEFT);
    input(PSP_CTRL_CIRCLE);
    input(PSP_CTRL_RIGHT);
    assert(!app.decks[app.index].owner);
    // Pause just the child, then try to pause its parent.
    input(PSP_CTRL_CROSS);
    input(PSP_CTRL_DOWN);
    input(PSP_CTRL_CIRCLE);
    input(PSP_CTRL_UP);
    input(PSP_CTRL_LEFT);
    assert(app.decks[app.index].owner == 2);
    input(PSP_CTRL_CROSS);
    input(PSP_CTRL_LEFT);
    input(PSP_CTRL_CIRCLE);
    input(PSP_CTRL_UP);
    input(PSP_CTRL_LEFT);
    assert(!strcmp(app.notice, "Check paused subdecks or storage"));
    assert(notice_visible(start) && !notice_visible(start + 925926));
    assert(notice_visible(start + 1851852) && !app.decks[app.index].owner);
    input(PSP_CTRL_CROSS);
    assert(!notice_visible(start + 12000000));
    input(PSP_CTRL_CROSS);
    assert(app.scene == HOME && app.index == -1 && !list->top && !list->size);
    assert(!active_fonts);
    input(PSP_CTRL_CIRCLE);
    assert(app.index == 0 && !list->cursor && !list->top && list->size == 4);
    input(PSP_CTRL_UP);
    assert(list->cursor == 3 && !app.decks[app.index].expanded);
}

static void test_list_deadlines(void)
{
    // Install three boundaries in one DB. The other DB must stay closed.
    suspend_app();
    sqlite3 *db;
    assert(sqlite3_open(ROOT "db/test.db", &db) == SQLITE_OK);
    char sql[512];
    snprintf(sql, sizeof(sql),
             "INSERT INTO cards(front,back) VALUES('q','a');"
             "INSERT INTO card_state(id,deck,state,due) VALUES(last_insert_rowid(),2,4,%lld);"
             "INSERT INTO cards(front,back) VALUES('q','a');"
             "INSERT INTO card_state(id,deck,state,due) VALUES(last_insert_rowid(),2,3,%lld);"
             "INSERT INTO cards(front,back) VALUES('q','a');"
             "INSERT INTO card_state(id,deck,state,due) VALUES(last_insert_rowid(),2,0,%lld);",
             (long long)app.now + LEARN_AHEAD + 2, (long long)app.now + 3,
             (long long)app.now + 4);
    assert(sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK);
    sqlite3_close(db);
    resume_app();
    Counts *b = &app.decks[6].counts;
    assert(app.decks[6].id == 2 && !strcmp(app.decks[6].name, "B"));
    Counts base = *b;
    int before = opens;
    for (int i = 1; i <= 4; ++i) {
        input(PSP_CTRL_CROSS);
        ++app.now;
        input(PSP_CTRL_CIRCLE);
        assert(app.scene == DECKS && opens == before + i - 1);
        assert(b->learning == base.learning + (i >= 2));
        assert(b->due == base.due + (i >= 3));
    }
    input(PSP_CTRL_CROSS);
    app.now -= 4;
    input(PSP_CTRL_CIRCLE);
    assert(opens == before + 4 && b->learning == base.learning && b->due == base.due);
}

static void test_debug_mode(void)
{
    assert(app.scene == SETTINGS && app.setting == DEBUG_MODE && !app.debug);
    app.dirty = 0;
    input(PSP_CTRL_SELECT);
    assert(!app.logs && !app.dirty);
    app.sfx = SFX_PIXEL;
    int before = sounds;
    input(PSP_CTRL_RIGHT);
    assert(!app.debug && !logged && access(ROOT "log.txt", F_OK) != 0);
    assert(sounds == before);
    input(PSP_CTRL_LEFT);
    assert(app.debug && !app.logs && logged == 1);
    assert(sounds == before + 1 && last_sound == MOVE);
    message(LOG_ONLY_WARNING, "[Theme] Invalid sample.theme");
    assert(!*app.notice && logged == 2 && strstr(entries[1], "WARN [Theme] Invalid"));
    message(1, "recorded");
    input(PSP_CTRL_LEFT);
    assert(logged == 3 && strstr(entries[2], "WARN recorded"));
    assert(sounds == before + 1);
    assert(__wrap_sceKernelAllocPartitionMemory(2, "heap_block", 0, 17 * 1024 * 1024, NULL) == 42);
    assert(__wrap_sceKernelAllocPartitionMemory(2, "other", 0, 1024, NULL) == 42);
    sample_stats(1000);
    assert(cpu_reads == 1 && ram_reads == 1 && !disk_reads);
    input(PSP_CTRL_SELECT);
    assert(app.logs);
    char gif[64];
    assert(!gif_stats(gif, sizeof(gif)));
    record_gif_frame(1000, 1000);
    assert(gif_stats(gif, sizeof(gif)) && strstr(gif, "-- FPS"));
    for (unsigned i = 0; i < 21; ++i)
        record_gif_frame(200000 + i * 50000, 3450);
    assert(gif_stats(gif, sizeof(gif)) && !strcmp(gif, "GIF 20.0 FPS   Inflate 3.5 ms"));
    app.busy = 200;
    sample_stats(2000);
    assert(cpu_reads == 2 && ram_reads == 2 && disk_reads == 1);
    assert(strstr(metrics, "GU: 20%, RAM free: 9.5 MiB, Disk(mem0): 75%"));
    assert(app.stats_next == 1853852);
    sample_stats(1853851);
    assert(cpu_reads == 2 && ram_reads == 2 && disk_reads == 1);
    sample_stats(1853852);
    assert(cpu_reads == 3 && ram_reads == 3 && disk_reads == 2);
    sample_stats(6700000);  // A late frame skips a missed update, preserving phase.
    assert(cpu_reads == 4 && ram_reads == 4 && disk_reads == 3);
    assert(app.stats_next == 2000 + 7407408);
    sample_stats(2000 + 99999999);
    assert(app.stats_next == 2000 + 100000000);
    input(PSP_CTRL_SELECT);
    input(PSP_CTRL_RIGHT);
    assert(!app.debug && !app.logs && !logged && !app.sampled && !app.busy && !app.stats_next);
    assert(!gif_stats(gif, sizeof(gif)));
    assert(sounds == before + 2 && last_sound == MOVE);
    input(PSP_CTRL_RIGHT);
    assert(sounds == before + 2);
    sample_stats(120000000);
    assert(cpu_reads == 5 && ram_reads == 5 && disk_reads == 4 && !app.sampled);
    message(1, "warning without logging");
    assert(!strcmp(app.notice, "warning without logging") && !logged);
    assert(notice_visible(120000000) && !notice_visible(120925926));
    message(1, "replacement");
    assert(notice_visible(120925927) && app.notice_next == 121851853);
    message(LOG_ONLY_WARNING, "hidden");
    assert(!strcmp(app.notice, "replacement") && app.notice_next == 121851853);
    start_app();
    assert(!app.debug && !logged && app.retention == 98);
    FILE *f = fopen(ROOT "log.txt", "r");
    char line[128];
    assert(f && fgets(line, sizeof(line), f) && strstr(line, "WARN [Theme] Invalid"));
    assert(fgets(line, sizeof(line), f) && strstr(line, "WARN recorded"));
    assert(!fgets(line, sizeof(line), f));
    fclose(f);
    app.sfx = SFX_OFF;
    input(PSP_CTRL_LEFT);
    assert(sounds == before + 2);
    start_app();
    assert(app.debug && !app.logs && app.retention == 98 && !app.sfx);
    assert(logged >= 2 && strstr(entries[logged - 1], "[App] Ready"));
}

static void test_about_palette(void)
{
    // The PSP uses AABBGGRR. Check both sides of the brightness threshold.
    Palette p = {.panel = 0xff7f7f7f, .accent = 0xff332211};
    const unsigned *colors = theme_about_palette(&p);
    assert(colors[0] == 0xfff5f5f5 && colors[63] >> 24 == 0);
    assert(colors[127] == 0xff2b2b2b && colors[191] == p.accent);
    assert(colors[255] == 0xff4141c3);
    p.panel = 0xff808080;
    colors = theme_about_palette(&p);
    assert(colors[0] == 0xff2b2b2b && colors[127] == 0xfff5f5f5);
    assert(colors[191] == p.accent && colors[255] == 0xff46c9f1);
    p.accent = 0xff998877;
    assert(theme_about_palette(&p)[191] == p.accent);
}

static void test_custom_themes(void)
{
    int custom = theme_by_name("myTheme");
    int presets = theme_count;
    assert(custom > 0);
    assert(themes[custom].colors.accent == 0xff88ccff && themes[custom].colors.levels[4] == 0xff99ddff);
    assert(app.theme == theme_by_name("Anki"));
    int steps = (custom - app.theme + presets) % presets;
    for (int i = 0; i < steps; ++i)
        input(PSP_CTRL_RIGHT);
    assert(app.theme == custom);
    FILE *f = fopen(ROOT "theme/myTheme.theme", "w");
    assert(f);
    fputs("; test\r\nbackground=#111111\r\npanel=#222222\r\naccent = #abcdef\r\n"
          "text=#ffffff\nselected=#000000\nactivity0=#111111\nactivity1=#222222\n"
          "activity2=#333333\nactivity3=#444444\nactivity4=#555555\n", f);
    assert(!fclose(f));
    assert(!link(ROOT "theme/myTheme.theme", ROOT "theme/Amber.THEME"));
    start_app();
    assert(theme_count == presets + 1 && theme_by_name("amber") > 0);
    assert(app.theme == theme_by_name("myTheme") && app.theme != custom);
    assert(themes[app.theme].colors.accent == 0xffefcdab);
    assert(!unlink(ROOT "theme/Amber.THEME"));
    f = fopen(ROOT "theme/myTheme.theme", "a");
    assert(f);
    fputs("accent=#ff00zz\n", f);
    assert(!fclose(f));
    start_app();
    assert(theme_count == presets - 1 && app.theme == theme_by_name("Majime") && !*app.notice);
    assert(!unlink(ROOT "theme/myTheme.theme"));
    start_app();
    assert(theme_count == presets - 1 && app.theme == theme_by_name("Majime") && !*app.notice);
    assert(access(ROOT "theme/myTheme.theme", F_OK) != 0);
    int last = theme_count - 1;
    char name[THEME_NAME + 1];
    strcpy(name, themes[last].name);
    input(PSP_CTRL_LEFT);
    assert(app.theme == last);
    start_app();
    assert(!strcmp(themes[app.theme].name, name));
    input(PSP_CTRL_RIGHT);
    assert(app.theme == 0);
}

static void test_rating_bounds(void)
{
    app.scene = STUDY;
    app.side = 1;
    app.sfx = SFX_PIXEL;
    app.rating = GOOD;
    int before = sounds;
    input(PSP_CTRL_LEFT);
    assert(app.rating == HARD);
    input(PSP_CTRL_LEFT);
    input(PSP_CTRL_LEFT);
    assert(app.rating == AGAIN && sounds == before + 2);
    for (int rating = HARD; rating <= EASY; ++rating) {
        input(PSP_CTRL_RIGHT);
        assert(app.rating == rating);
    }
    input(PSP_CTRL_RIGHT);
    assert(app.rating == EASY && sounds == before + 5);
    input(PSP_CTRL_LEFT);
    assert(app.rating == GOOD && sounds == before + 6);
    memset(&app, 0, sizeof(app));
}

static void test_rating_intervals(void)
{
    // Same-day Good keeps these stabilities unchanged at 90% retention.
    const struct { int days; const char *label; } cases[] = {
        {30, "Good(30d)"}, {31, "Good(1.0mo)"}, {42, "Good(1.4mo)"},
        {365, "Good(12.0mo)"}, {366, "Good(1.0y)"}, {1126, "Good(3.1y)"},
        {36500, "Good(99.9y)"}
    };
    app.scene = STUDY;
    app.now = day_start(20000) + 60;
    app.retention = 90;
    app.card.memory = (Memory){.state = REVIEW, .last = app.now, .difficulty = 5};
    for (size_t i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
        app.card.memory.stability = cases[i].days;
        input(PSP_CTRL_CIRCLE);
        assert(!strcmp(app.rating_labels[0], "Again(<10m)"));
        assert(!strcmp(app.rating_labels[2], cases[i].label));
        input(PSP_CTRL_CROSS);
    }
    memset(&app, 0, sizeof(app));
}

int main(int argc, char **argv)
{
    assert(argc >= 2);
    assert(sqlite3_auto_extension((void (*)(void))on_open) == SQLITE_OK);
    test_about_palette();
    test_font_selection();
    test_marquee();
    test_deck_scrolling();
    test_rating_bounds();
    test_rating_intervals();
    FILE *f = fopen("tools/schema.sql", "r");
    char schema[8192] = {0};
    assert(f && fread(schema, 1, sizeof(schema) - 1, f) > 0);
    fclose(f);
    assert(chdir(argv[1]) == 0 && mkdir("ms0:", 0700) == 0);
    app.now = day_start(20000) + 120;
    start_app();
    assert(app.sfx == SFX_OFF && sfx_count == 1);
    const char *sets[] = {"Chemical", "Glyphtone", "Pixel", "Arcade"};
    for (size_t i = 0; i < sizeof(sets) / sizeof(*sets); ++i) {
        char path[80];
        snprintf(path, sizeof(path), ROOT "sfx-theme/%s", sets[i]);
        assert(!mkdir(path, 0700));
    }
    start_app();
    assert(sfx_count == 5 && app.sfx == SFX_CHEMICAL && app.retention == 85);
    assert(!strcmp(sfx_names[app.sfx], "Chemical"));
    // All user folders, including former presets, sort together after Chemical.
    assert(!mkdir(ROOT "sfx-theme/Wood", 0700));
    assert(!mkdir(ROOT "sfx-theme/Dew", 0700));
    assert(!mkdir(ROOT "sfx-theme/Custom", 0700));
    const char *old_sfx[] = {"0", "1", "2", "3", "4", "5", "6", "Dew", "wood"};
    const char *resolved[] = {"Off", "Dew", "Wood", "Pixel", "Arcade", "Glyphtone",
                              "Chemical", "Dew", "Wood"};
    for (size_t i = 0; i < sizeof(old_sfx) / sizeof(*old_sfx); ++i) {
        sfx_init(old_sfx[i]);
        assert(sfx_count == 8 && !strcmp(sfx_names[app.sfx], resolved[i]) && !*app.notice);
    }
    assert(!strcmp(sfx_names[SFX_CHEMICAL + 1], "Custom"));
    assert(!strcmp(sfx_names[SFX_CHEMICAL + 2], "Dew"));
    assert(!strcmp(sfx_names[SFX_CHEMICAL + 3], "Wood"));
    assert(!rmdir(ROOT "sfx-theme/Custom"));
    assert(!rmdir(ROOT "sfx-theme/Dew"));
    assert(!rmdir(ROOT "sfx-theme/Wood"));
    for (size_t i = 0; i < sizeof(old_sfx) / sizeof(*old_sfx); ++i) {
        sfx_init(old_sfx[i]);
        const char *expected = !strcmp(resolved[i], "Dew") || !strcmp(resolved[i], "Wood")
                             ? "Chemical" : resolved[i];
        assert(sfx_count == 5 && !strcmp(sfx_names[app.sfx], expected) && !*app.notice);
    }
    assert(!app.debug && !app.logs && !logged && access(ROOT "log.txt", F_OK) != 0);
    // With no external files, Majime must be complete and selectable.
    assert(theme_count == 1 && app.theme == 0 && !strcmp(themes[0].name, "Majime"));
    assert(themes[0].colors.bg == 0xff2b2b2b && themes[0].colors.panel == 0xff404040);
    assert(themes[0].colors.accent == 0xffc28144 && themes[0].colors.text == 0xfff5f5f5);
    assert(themes[0].colors.selected == 0xff2b2b2b && themes[0].colors.levels[4] == 0xffccff66);
    assert(theme_by_name("Ambience") < 0);
    assert(access("ms0:/GAME", F_OK) != 0);
    // Every distributed theme must load in case-insensitive name order.
    assert(!rename("packaged", ROOT "theme"));
    start_app();
    assert(theme_count == 1 + (argc - 2) && app.theme == 0);
    for (int i = 1; i < theme_count; ++i)
        assert(!strcmp(themes[i].name, argv[i + 1]));
    assert(!rename(ROOT "theme", "packaged"));

    assert(!rename("presets", ROOT "theme"));
    start_app();
    assert(app.retention == 85 && !app.debug && app.sfx == SFX_CHEMICAL);
    assert(app.theme == 0 && theme_by_name("Majime") == 0);
    // An old external copy must neither replace the palette nor add a menu entry.
    int count_before = theme_count;
    assert(!link(ROOT "theme/Ambience.theme", ROOT "theme/MAJIME.THEME"));
    start_app();
    assert(theme_count == count_before && app.theme == 0 && themes[0].colors.accent == 0xffc28144);
    assert(!unlink(ROOT "theme/MAJIME.THEME"));
    assert(!mkdir(ROOT "sfx-theme/Bad name", 0700));
    f = fopen(ROOT "settings.ini", "w");
    assert(f);
    fputs("theme=Unknown\nsfx=Unknown\nretention=90bad\ndebug=1bad\n", f);
    assert(!fclose(f));
    strcpy(app.notice, "existing warning");
    start_app();
    assert(app.retention == 85 && !app.debug && app.sfx == SFX_CHEMICAL);
    assert(app.theme == theme_by_name("Majime") && !strcmp(app.notice, "existing warning"));
    app.notice[0] = 0;
    assert(!rmdir(ROOT "sfx-theme/Bad name"));
    int preset_count = theme_count;
    const char *saved[] = {"0", "1", "2", "3", "classical", "Classic", "nifty"};
    const char *legacy[] = {"Dark", "Light", "Anki", "Ambience", "Hal", "Hal", "Nifty"};
    for (size_t i = 0; i < sizeof(saved) / sizeof(*saved); ++i) {
        f = fopen(ROOT "settings.ini", "w");
        assert(f);
        fprintf(f, "theme=%s\nretention=90\n", saved[i]);
        assert(!fclose(f));
        start_app();
        assert(theme_count == preset_count && app.retention == 90);
        assert(!strcmp(themes[app.theme].name, legacy[i]));
    }
    f = fopen(ROOT "settings.ini", "w");
    assert(f);
    fputs("new=18\ntheme=2\nsfx=3\n", f);
    fclose(f);
    start_app();
    assert(app.theme == theme_by_name("Anki") && app.retention == 85 && app.sfx == SFX_PIXEL);
    input(PSP_CTRL_CROSS);
    assert(app.scene == HOME);
    sqlite3 *db;
    assert(sqlite3_open(ROOT "db/test.db", &db) == SQLITE_OK);
    assert(sqlite3_exec(db, schema, NULL, NULL, NULL) == SQLITE_OK);
    assert(sqlite3_exec(db,
        "INSERT INTO package VALUES('0123456789abcdef0123456789abcdef');"
        "INSERT INTO decks(id,name) VALUES(1,'A');INSERT INTO tree VALUES(1,1);", NULL, NULL, NULL) == SQLITE_OK);
    for (int i = 0; i < 8; ++i)
        assert(sqlite3_exec(db, "INSERT INTO cards(front,back,question_audio,answer_audio)"
                            " VALUES('Q','A',4,5);"
                            "INSERT INTO card_state(id,deck) VALUES(last_insert_rowid(),1)", NULL, NULL, NULL) == SQLITE_OK);
    assert(sqlite3_exec(db, "INSERT INTO decks(id,name) VALUES(2,'B');"
                        "INSERT INTO tree VALUES(2,2);", NULL, NULL, NULL) == SQLITE_OK);
    for (int i = 0; i < 15; ++i)
        assert(sqlite3_exec(db, "INSERT INTO cards(front,back) VALUES('B','b');"
                            "INSERT INTO card_state(id,deck) VALUES(last_insert_rowid(),2)",
                            NULL, NULL, NULL) == SQLITE_OK);
    // A legacy package already has an introduction today, with no limit table.
    sqlite3_close(db);
    assert(sqlite3_open(ROOT "db/other.db", &db) == SQLITE_OK);
    assert(sqlite3_exec(db, schema, NULL, NULL, NULL) == SQLITE_OK);
    assert(sqlite3_exec(db,
        "DROP TABLE deck_limits;DROP TABLE deck_shuffle;DROP TABLE card_state;"
        "PRAGMA user_version=1;"
        "ALTER TABLE cards ADD COLUMN deck INTEGER;"
        "ALTER TABLE cards ADD COLUMN state INTEGER DEFAULT 0;"
        "ALTER TABLE cards ADD COLUMN stability REAL DEFAULT 0;"
        "ALTER TABLE cards ADD COLUMN difficulty REAL DEFAULT 0;"
        "ALTER TABLE cards ADD COLUMN last INTEGER DEFAULT 0;"
        "ALTER TABLE cards ADD COLUMN due INTEGER DEFAULT 0;"
        "ALTER TABLE cards ADD COLUMN revision INTEGER DEFAULT 0;"
        "CREATE INDEX queue ON cards(deck,state,due,id);"
        "INSERT INTO package VALUES('abcdef0123456789abcdef0123456789');"
        "INSERT INTO decks(id,name) VALUES(1,'A');INSERT INTO tree VALUES(1,1);"
        "INSERT INTO cards(deck,front,back,state,due) VALUES(1,'Q','A',3,0);"
        "INSERT INTO reviews(card,day,first) VALUES(1,20000,1);"
        "INSERT INTO daily VALUES(20000,1,1);", NULL, NULL, NULL) == SQLITE_OK);
    for (int i = 0; i < 8; ++i)
        assert(sqlite3_exec(db, "INSERT INTO cards(deck,front,back) VALUES(1,'Q','A')",
                            NULL, NULL, NULL) == SQLITE_OK);
    sqlite3_close(db);
    input(PSP_CTRL_DOWN);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == SETTINGS);
    assert(app.setting == RETENTION);
    input(PSP_CTRL_CIRCLE);
    assert(app.retention == 85);
    for (int i = 0; i < 30; ++i)
        input(PSP_CTRL_LEFT);
    assert(app.retention == 70);
    for (int i = 0; i < 32; ++i)
        input(PSP_CTRL_RIGHT);
    assert(app.retention == 99);
    input(PSP_CTRL_LEFT);
    app.retention = 90;
    start_app();
    assert(app.retention == 98);
    input(PSP_CTRL_DOWN);
    assert(app.setting == THEME);
    test_custom_themes();
    input(PSP_CTRL_DOWN);
    assert(app.setting == SFX && sounds > 0);
    int previous = sounds;
    input(PSP_CTRL_CIRCLE);
    assert(app.sfx == SFX_PIXEL && sounds == previous);
    input(PSP_CTRL_LEFT);
    assert(app.sfx == SFX_OFF && sounds == previous);
    for (int i = SFX_PIXEL; i <= SFX_CHEMICAL; ++i) {
        input(PSP_CTRL_RIGHT);
        assert(app.sfx == i && sounds == previous + i && last_sound == OPEN);
        app.sfx = SFX_OFF;
        start_app();
        assert(app.sfx == i);
    }
    input(PSP_CTRL_RIGHT);
    assert(app.sfx == SFX_OFF && sounds == previous + 4);
    input(PSP_CTRL_LEFT);
    assert(app.sfx == SFX_CHEMICAL && sounds == previous + 5 && last_sound == OPEN);
    assert(!strcmp(sfx_names[app.sfx], "Chemical"));
    assert(!mkdir(ROOT "sfx-theme/Z_Test", 0700));
    start_app();
    input(PSP_CTRL_RIGHT);
    assert(!strcmp(sfx_names[app.sfx], "Z_Test") && last_sound == OPEN);
    assert(!mkdir(ROOT "sfx-theme/A_Test", 0700));
    start_app();
    assert(!strcmp(sfx_names[app.sfx], "Z_Test"));
    assert(!rmdir(ROOT "sfx-theme/Z_Test"));
    start_app();
    assert(app.sfx == SFX_CHEMICAL && !*app.notice);
    assert(!rmdir(ROOT "sfx-theme/A_Test"));
    f = fopen(ROOT "settings.ini", "w");
    assert(f);
    fputs("sfx=6\nretention=98\n", f);
    assert(!fclose(f));
    start_app();
    assert(!strcmp(sfx_names[app.sfx], "Chemical"));
    input(PSP_CTRL_RIGHT);
    assert(!app.sfx);
    app.sfx = SFX_PIXEL;
    start_app();
    assert(!app.sfx && app.retention == 98);
    f = fopen(ROOT "settings.ini", "r");
    char config[128] = {0};
    assert(f && fread(config, 1, sizeof(config) - 1, f) > 0);
    fclose(f);
    assert(!strstr(config, "new=") && strstr(config, "debug=0"));
    input(PSP_CTRL_DOWN);
    test_debug_mode();
    int muted = sounds;
    input(PSP_CTRL_DOWN);
    assert(app.scene == SETTINGS && app.setting == ABOUT_ITEM);
    input(PSP_CTRL_RIGHT);
    assert(!app.sfx && app.scene == SETTINGS && app.setting == ABOUT_ITEM);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == ABOUT);
    input(PSP_CTRL_SELECT);
    input(PSP_CTRL_CIRCLE);
    assert(app.logs && app.scene == ABOUT);
    input(PSP_CTRL_SELECT);
    assert(!app.logs && app.scene == ABOUT);
    suspend_app();
    resume_app();
    assert(app.scene == ABOUT && app.index == -1 && !active_fonts);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == ABOUT);
    input(PSP_CTRL_CROSS);
    assert(app.scene == SETTINGS && app.setting == ABOUT_ITEM);
    input(PSP_CTRL_DOWN);
    assert(app.setting == RETENTION);
    input(PSP_CTRL_CROSS);
    input(PSP_CTRL_UP);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == DECKS && app.decks[0].counts.fresh == 6);
    assert(app.count == 3 && app.decks[1].counts.fresh == 6);
    assert(app.decks[2].counts.fresh == 5 && app.decks[2].counts.introduced == 1);
    assert(app.decks[2].counts.due == 1);
    input(PSP_CTRL_UP);
    input(PSP_CTRL_CIRCLE);
    input(PSP_CTRL_UP);
    assert(app.action == PAUSE_DECK && !app.decks[2].owner);
    input(PSP_CTRL_CIRCLE);
    assert(!app.decks[2].owner);
    input(PSP_CTRL_RIGHT);
    assert(!app.decks[2].owner && app.decks[2].counts.due == 1);
    input(PSP_CTRL_LEFT);
    assert(app.action == PAUSE_DECK && app.decks[2].owner && !app.decks[2].counts.due);
    input(PSP_CTRL_DOWN);
    assert(app.action == START_STUDY);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == DETAIL && !strcmp(app.notice, "Paused"));
    assert(notice_visible(1000000) && app.notice_next == 1925926);
    assert(!notice_visible(1925926) && notice_visible(2851852));
    input(PSP_CTRL_UP);
    assert(app.action == PAUSE_DECK && !notice_visible(13000000) && !app.notice_next);
    input(PSP_CTRL_CIRCLE);
    assert(app.decks[2].owner);
    input(PSP_CTRL_LEFT);
    assert(app.decks[2].owner && !app.decks[2].counts.due);
    input(PSP_CTRL_RIGHT);
    assert(app.action == PAUSE_DECK && !app.decks[2].owner && app.decks[2].counts.due == 1);
    input(PSP_CTRL_UP);
    assert(app.action == RANDOMIZE && !app.decks[2].shuffle);
    input(PSP_CTRL_CIRCLE);
    assert(!app.decks[2].shuffle);
    input(PSP_CTRL_RIGHT);
    assert(app.decks[2].shuffle && !app.decks[0].shuffle);
    suspend_app();
    resume_app();
    assert(app.action == RANDOMIZE && app.decks[2].shuffle && !app.decks[0].shuffle);
    input(PSP_CTRL_LEFT);
    assert(!app.decks[2].shuffle);
    input(PSP_CTRL_UP);
    input(PSP_CTRL_RIGHT);
    assert(app.scene == DETAIL && app.action == NEW_LIMIT);
    assert(app.decks[2].counts.limit == 12 && app.decks[2].counts.fresh == 8);
    assert(app.decks[2].counts.introduced == 1 && app.decks[2].counts.due == 1);
    input(PSP_CTRL_LEFT);
    assert(app.decks[2].counts.fresh == 5 && app.decks[2].counts.due == 1);
    input(PSP_CTRL_RIGHT);
    assert(app.decks[2].counts.fresh == 8);
    input(PSP_CTRL_CROSS);
    assert(app.decks[0].counts.limit == 6 && app.decks[0].counts.fresh == 6);
    input(PSP_CTRL_DOWN);
    input(PSP_CTRL_DOWN);
    input(PSP_CTRL_CIRCLE);
    input(PSP_CTRL_DOWN);
    assert(app.scene == DETAIL && app.action == NEW_LIMIT);
    input(PSP_CTRL_CIRCLE);
    assert(app.decks[1].counts.limit == 6 && app.scene == DETAIL);
    input(PSP_CTRL_LEFT);
    input(PSP_CTRL_LEFT);
    assert(app.decks[1].counts.limit == 0 && !app.decks[1].counts.fresh);
    input(PSP_CTRL_UP);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == DETAIL);
    input(PSP_CTRL_DOWN);
    input(PSP_CTRL_RIGHT);
    input(PSP_CTRL_RIGHT);
    input(PSP_CTRL_CROSS);
    assert(app.decks[0].counts.limit == 6 && app.decks[1].counts.fresh == 12);
    input(PSP_CTRL_UP);
    input(PSP_CTRL_CIRCLE);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == STUDY && sounds == muted);
    struct stat log_stat;
    const char *answer_path = ROOT "db/test.db-answers";
    assert(!stat(answer_path, &log_stat) && log_stat.st_size == 1);
    assert(strstr(entries[(logged - 1) % LINES], "[Study] Prepare "));
    Counts *remaining = &app.decks[0].counts;
    assert(remaining->fresh == 6 && !remaining->learning && !remaining->due);
    input(PSP_CTRL_TRIANGLE);
    assert(clip == 4);
    input(PSP_CTRL_DOWN);
    assert(app.scroll == 1);
    input(PSP_CTRL_CIRCLE);
    assert(!clip && app.side && !app.scroll && app.front_scroll == 1);
    assert(!strcmp(app.rating_labels[0], "Again(<1m)"));
    assert(!strcmp(app.rating_labels[1], "Hard(<5m30s)"));
    assert(!strcmp(app.rating_labels[2], "Good(<10m)"));
    assert(!strcmp(app.rating_labels[3], "Easy(1d)")); // 98% retention
    assert(remaining->fresh == 6 && !remaining->learning && !remaining->introduced);
    input(PSP_CTRL_CROSS);
    assert(!app.side && app.scroll == 1);
    input(PSP_CTRL_CIRCLE);
    input(PSP_CTRL_RIGHT);
    input(PSP_CTRL_TRIANGLE);
    assert(clip == 5);
    input(PSP_CTRL_SELECT);
    input(PSP_CTRL_CIRCLE);
    assert(app.logs && !app.decks[0].counts.introduced);
    logged = LINES + 10;
    input(PSP_CTRL_LEFT);
    assert(app.offset == LOG_ROWS);
    for (int i = 0; i < LINES; ++i)
        input(PSP_CTRL_UP);
    assert(app.offset == LINES - LOG_ROWS);
    input(PSP_CTRL_DOWN);
    assert(app.offset == LINES - LOG_ROWS - 1);
    input(PSP_CTRL_SELECT);
    suspend_app();
    assert(!clip && !app.store.db);
    assert(access(answer_path, F_OK) != 0);
    resume_app();
    assert(app.scene == STUDY && app.side && app.rating == EASY);
    assert(!stat(answer_path, &log_stat) && log_stat.st_size == 1);
    simulated_io = (StorageStats){
        .writes = 1, .write_us = 120000, .syncs = 1, .sync_us = 3000,
        .peak_file = "Answer", .peak_offset = 0, .peak_bytes = 64,
        .peak_us = 120000, .seek_us = 1000, .transfer_us = 119000
    };
    input(PSP_CTRL_CIRCLE);
    assert(!stat(answer_path, &log_stat) && log_stat.st_size == ANSWER_BYTES);
    assert(strstr(entries[(logged - 3) % LINES], "[IO] Write 120ms x1 / Sync 3ms x1"));
    assert(strstr(entries[(logged - 2) % LINES], "[Answer] 64B @0 Seek 1ms Write 119ms"));
    simulated_io = (StorageStats){0};
    assert(app.calendar.totals[app.calendar.today] == 2 && app.calendar.quartiles_dirty);
    assert(remaining->fresh == 5 && !remaining->learning && !remaining->due);
    sqlite3_stmt *review;
    assert(sqlite3_prepare_v2(app.store.db, "SELECT due FROM reviews WHERE card=1",
                              -1, &review, NULL) == SQLITE_OK);
    assert(sqlite3_step(review) == SQLITE_ROW);
    assert(sqlite3_column_int64(review, 0) == day_start(20001)); // Easy(1d)
    sqlite3_finalize(review);
    for (int i = 1; i < 6; ++i) {
        input(PSP_CTRL_CIRCLE);
        input(PSP_CTRL_CIRCLE);
        assert(remaining->fresh == 5 - i && remaining->learning == i && !remaining->due);
    }
    assert(app.decks[0].counts.introduced == 6 && app.scene == STUDY && app.card.id == 2);
    assert(app.card.memory.state == LEARN_TWO && app.card.memory.due == app.now + 600);
    int before = opens;
    input(PSP_CTRL_CROSS);
    assert(app.scene == DETAIL && !app.store.db && opens == before);
    service_close();
    assert(running);
    service_close();
    assert(running);
    input(PSP_CTRL_CROSS);
    assert(app.scene == DECKS && app.decks[0].counts.fresh == 0);
    assert(running && opens == before);
    input(PSP_CTRL_CROSS);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == DECKS && running && opens == before);
    assert(app.decks[0].counts.learning == 5 && app.decks[0].counts.due == 0);
    assert(app.decks[1].counts.fresh == 12 && !app.decks[1].counts.introduced);
    input(PSP_CTRL_DOWN);
    input(PSP_CTRL_CIRCLE);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == STUDY && app.card.memory.state == NEW_CARD);
    assert(!job && opens == before + 1);
    // The next deck uses the same DB. Only the new session prefix remains.
    assert(!stat(answer_path, &log_stat) && log_stat.st_size == 1);
    input(PSP_CTRL_CIRCLE);
    input(PSP_CTRL_CIRCLE);
    input(PSP_CTRL_CROSS);
    input(PSP_CTRL_CROSS);
    service_close();
    assert(running);
    assert(job(0, NULL) == 0);
    running = 0;
    service_close();
    assert(!job && access(answer_path, F_OK) != 0);
    assert(app.decks[1].counts.fresh == 11 && app.decks[1].counts.introduced == 1);
    assert(app.decks[0].counts.fresh == 0 && app.decks[0].counts.introduced == 6);
    assert(app.decks[2].counts.limit == 12 && app.decks[2].counts.introduced == 1);
    assert(app.calendar.totals[app.calendar.today] == 8);
    assert(calendar_level(&app.calendar, app.calendar.today) == 4);
    input(PSP_CTRL_UP);
    input(PSP_CTRL_CIRCLE);
    input(PSP_CTRL_CIRCLE);
    assert(app.scene == STUDY && app.card.memory.state == LEARN_TWO);
    app.now = day_start(20001) - 1;
    input(PSP_CTRL_CIRCLE);
    assert(!strcmp(app.rating_labels[1], "Hard(<10m)"));
    assert(!strcmp(app.rating_labels[2], "Good(1d)"));
    suspend_app();
    app.now = day_start(20001);
    resume_app();
    assert(app.decks[0].counts.introduced == 0 && app.calendar.totals[app.calendar.today - 1] == 8);
    assert(calendar_level(&app.calendar, app.calendar.today) == 0);
    assert(remaining->fresh == 2 && remaining->learning == 5 && remaining->due == 1);
    Memory preview = schedule(app.card.memory, GOOD, app.now, app.retention);
    char expected[24];
    snprintf(expected, sizeof(expected), "Good(%dd)", study_day(preview.due) - app.day);
    assert(!strcmp(app.rating_labels[2], expected));
    suspend_app();
    assert(sqlite3_open(ROOT "db/test.db", &db) == SQLITE_OK);
    assert(sqlite3_exec(db, "UPDATE package SET uuid=hex(randomblob(16))",
                        NULL, NULL, NULL) == SQLITE_OK);
    sqlite3_close(db);
    resume_app();
    assert(app.scene == DECKS && !app.store.db);
    test_deck_list();
    test_list_deadlines();
    return 0;
}
