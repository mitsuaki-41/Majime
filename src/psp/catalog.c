#include "app.h"
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

// Each DB owns a contiguous range, even when deck IDs repeat in other DBs.
typedef struct {
    int first, end;
    int64_t as_of, expires, size;
    ScePspDateTime modified;
} Package;

static Package packages[MAX_DECKS];
static int package_count;

static const char *path_of(const Package *p)
{
    return app.decks[p->first].path;
}

static void restamp(Package *p)
{
    SceIoStat stat = {0};
    if (sceIoGetstat(path_of(p), &stat) >= 0) {
        p->size = stat.st_size;
        p->modified = stat.sce_st_mtime;
    } else {
        p->size = -1;
    }
}

static void assign_counts(int deck, const Counts *counts, void *data)
{
    Package *p = data;
    for (int i = p->first; i < p->end; ++i) {
        if (app.decks[i].id == deck) {
            app.decks[i].counts = *counts;
            break;
        }
    }
}

static int recount(Store *s, Package *p)
{
    p->as_of = app.now;
    if (all_deck_counts(s, app.now, assign_counts, p, &p->expires))
        return 1;
    p->expires = 0;
    message(1, "[DB] Cannot count cards");
    return 0;
}

// SQLite and the PSP VFS have a single owner. The worker receives the
// connection only after audio, images and the read transaction are finished.
static Store closing;
static Package *pending;
static int worker = -1;
static unsigned close_us;
static int measure_close, close_ok;

static int close_worker(SceSize size, void *args)
{
    (void)size;
    (void)args;
    unsigned start = measure_close ? sceKernelGetSystemTimeLow() : 0;
    close_ok = store_close(&closing);
    close_us = measure_close ? sceKernelGetSystemTimeLow() - start : 0;
    return 0;
}

void wait_for_close(void)
{
    if (!pending)
        return;
    if (worker >= 0) {
        sceKernelWaitThreadEnd(worker, NULL);
        sceKernelDeleteThread(worker);
        worker = -1;
    } else {
        close_worker(0, NULL);
    }
    if (!close_ok) {
        pending->expires = 0;
        message(1, "[DB] Check storage. Keep -answers file");
    }
    restamp(pending);
    pending = NULL;
    if (app.debug && close_us >= 100000) {
        char line[48];
        snprintf(line, sizeof(line), "[DB] Close %ums", (close_us + 500) / 1000);
        message(0, line);
    }
}

// Start only after the first new frame. Never wait here for a busy device.
void service_close(void)
{
    if (!pending)
        return;
    if (worker >= 0) {
        SceKernelThreadInfo info = {.size = sizeof(info)};
        if (sceKernelReferThreadStatus(worker, &info) >= 0 && info.status == PSP_THREAD_STOPPED)
            wait_for_close();
        return;
    }
    worker = sceKernelCreateThread("MajimeClose", close_worker, 0x28, 64 * 1024,
                                   PSP_THREAD_ATTR_USER, NULL);
    if (worker >= 0) {
        if (sceKernelStartThread(worker, 0, NULL) >= 0)
            return;
        sceKernelDeleteThread(worker);
        worker = -1;
    }
    // Low memory: complete the exact same checkpoint on the main thread.
    wait_for_close();
    message(1, "[DB] Closing on main thread");
}

void finish_study(void)
{
    Package *p = &packages[app.decks[app.index].package];
    Store *s = &app.store;
    int changed = sqlite3_total_changes(s->db) > 0;
    if (p->end == p->first + 1 && s->queue.expires) {
        // next_card already updated this row, including after the last answer.
        p->as_of = s->queue.as_of;
        p->expires = s->queue.expires;
    } else if (changed || app.now < p->as_of || app.now >= p->expires) {
        // A rating on a child can change multiple ancestors' budgets.
        recount(s, p);
    }
    // Snapshot the setting before handing the connection to the worker.
    measure_close = app.debug;
    pending = p;
    closing = *s;
    *s = (Store){0};
}

void close_deck_edit(int counts_changed)
{
    Package *p = &packages[app.decks[app.index].package];
    if (counts_changed)
        recount(&app.store, p);
    store_close(&app.store);
    restamp(p);
}

static void scan(const char *path)
{
    Store s = {0};
    if (!store_open(&s, path)) {
        char reason[80];
        const char *file = strrchr(path, '/');
        snprintf(reason, sizeof(reason), "[DB] %.44s: %.24s", s.error, file ? file + 1 : path);
        message(1, reason);
        return;
    }
    for (int i = 0; i < app.count; ++i)
        if (!strcmp(s.uuid, app.decks[i].uuid)) {
            store_close(&s);
            return;
        }
    int first = app.count;
    sqlite3_stmt *q = NULL;
    // Sort separators before printable characters to keep e.g. A::B before A-2.
    const char *sql = s.has_shuffle ?
        "SELECT id,name,owner,paused,deck IS NOT NULL FROM decks "
        "LEFT JOIN deck_shuffle ON deck=id ORDER BY replace(name,'::','\x01')" :
        "SELECT id,name,owner,paused,0 FROM decks ORDER BY replace(name,'::','\x01')";
    if (sqlite3_exec(s.db, "BEGIN", NULL, NULL, NULL) != SQLITE_OK) {
        message(1, "[DB] Cannot begin deck scan");
        store_close(&s);
        return;
    }
    if (sqlite3_prepare_v2(s.db, sql, -1, &q, NULL) != SQLITE_OK ||
        !history(&s, &app.calendar)) {
        message(1, "[DB] Cannot read deck history");
    } else {
        while (sqlite3_step(q) == SQLITE_ROW) {
            if (app.count == MAX_DECKS) {
                message(1, "[DB] Deck list full");
                break;
            }
            Deck *d = &app.decks[app.count++];
            snprintf(d->path, sizeof(d->path), "%s", path);
            strcpy(d->uuid, s.uuid);
            d->package = package_count;
            d->id = sqlite3_column_int(q, 0);
            const char *name = (const char *)sqlite3_column_text(q, 1);
            const char *leaf = name ? name : "?";
            const char *separator;
            d->depth = 0;
            while ((separator = strstr(leaf, "::"))) {
                ++d->depth;
                leaf = separator + 2;
            }
            size_t len = strlen(leaf);
            if (len >= sizeof(d->name)) {
                len = sizeof(d->name) - 1;
                while (len && (leaf[len] & 0xc0) == 0x80)
                    --len;
            }
            memcpy(d->name, leaf, len);
            d->name[len] = 0;
            d->owner = sqlite3_column_int(q, 2);
            d->paused = sqlite3_column_int64(q, 3);
            d->shuffle = sqlite3_column_int(q, 4);
            d->counts = (Counts){.limit = DEFAULT_NEW};
        }
    }
    sqlite3_finalize(q);
    if (app.count > first) {
        Package *p = &packages[package_count++];
        p->first = first;
        p->end = app.count;
        recount(&s, p);
    }
    if (sqlite3_exec(s.db, "COMMIT", NULL, NULL, NULL) != SQLITE_OK)
        message(1, "[DB] Cannot finish deck scan");
    store_close(&s);
    // Opening an older package can add deck_limits or recover a WAL.
    if (app.count > first)
        restamp(&packages[package_count - 1]);
}

// On Home -> Decks the directory entries already include size and mtime.
// A checkpoint changes its own DB's stamp until the worker is joined.
static int directory(int validate)
{
    int fd = sceIoDopen(ROOT "db");
    if (fd < 0)
        return 0;
    SceIoDirent item = {0};
    int i = 0, rc;
    while ((rc = sceIoDread(fd, &item)) > 0) {
        const char *ext = strrchr(item.d_name, '.');
        if (ext && !strcasecmp(ext, ".db")) {
            char path[320];
            snprintf(path, sizeof(path), ROOT "db/%s", item.d_name);
            if (validate) {
                if (i >= package_count)
                    break;
                Package *p = &packages[i++];
                if (strcmp(path, path_of(p)) || (p != pending &&
                    (p->size != item.d_stat.st_size ||
                     memcmp(&p->modified, &item.d_stat.sce_st_mtime, sizeof(p->modified)))))
                    break;
            } else {
                scan(path);
            }
        }
        memset(&item, 0, sizeof(item));
    }
    sceIoDclose(fd);
    return rc == 0 && (!validate || i == package_count);
}

void refresh(void)
{
    wait_for_close();
    package_count = 0;
    app.marquee_next = 0;
    deck_list_snapshot();
    app.day = study_day(app.now);
    app.count = 0;
    app.calendar = calendar_for(app.day);
    directory(0);
    if (!deck_list_restore() && (app.scene == DETAIL || app.scene == STUDY ||
                                 app.scene == COMPLETE)) {
        app.scene = DECKS;
        message(1, "[DB] Deck unavailable");
    }
    if (app.scene == DECKS || app.scene == DETAIL)
        fonts_load(app.list.fonts);
    app.dirty = 1;
}

static int update_expired(void)
{
    for (int i = 0; i < package_count; ++i) {
        Package *p = &packages[i];
        if (app.now >= p->as_of && app.now < p->expires)
            continue;
        wait_for_close();
        Store s = {0};
        int ok = store_open(&s, path_of(p)) &&
                 !strcmp(s.uuid, app.decks[p->first].uuid) && recount(&s, p);
        store_close(&s);
        if (!ok)
            return 0;
    }
    return 1;
}

void show_decks(void)
{
    unsigned start = app.debug ? sceKernelGetSystemTimeLow() : 0;
    int from_home = app.scene == HOME;
    app.scene = DECKS;
    app.marquee_next = 0;
    if (study_day(app.now) != app.day || (from_home && !directory(1)) || !update_expired()) {
        refresh();
    } else if (from_home) {
        deck_list_snapshot();
        deck_list_restore();
        fonts_load(app.list.fonts);
    }
    if (!app.debug)
        return;
    char line[48];
    snprintf(line, sizeof(line), "[Decks] List %ums",
             (sceKernelGetSystemTimeLow() - start + 500) / 1000);
    message(0, line);
}
