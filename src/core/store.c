#include "store.h"
#include "pause.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static sqlite3_stmt *prepare(Store *s, const char *sql)
{
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(s->db, sql, -1, &q, NULL) != SQLITE_OK)
        return NULL;
    return q;
}

static int exec(Store *s, const char *sql)
{
    return sqlite3_exec(s->db, sql, NULL, NULL, NULL) == SQLITE_OK;
}

static int done(sqlite3_stmt *q)
{
    int ok = q && sqlite3_step(q) == SQLITE_DONE;
    sqlite3_finalize(q);
    return ok;
}

static int finish(Store *s, int ok)
{
    if (ok && exec(s, "COMMIT"))
        return 1;
    exec(s, "ROLLBACK");
    return 0;
}

static int recover_answers(Store *s);

int store_close(Store *s)
{
    int ok = !s->answers.failed;
    if (s->answers.file && ok)
        ok = !sqlite3_get_autocommit(s->db) && finish(s, 1);
    // A failed commit leaves the answer log intact for the next open.
    if (!answers_close(&s->answers, ok))
        ok = 0;
    free(s->queue.mixed_ids);
    if (sqlite3_close(s->db) != SQLITE_OK)
        return 0;
    s->db = NULL;
    s->queue = (QueueCache){0};
    return ok;
}

// Keep v1 content pages in place, including the now unused state columns.
// Build the queue incrementally so a large deck needs no in-memory index sort.
static int migrate_v1(Store *s)
{
    if (!exec(s, "BEGIN IMMEDIATE"))
        return 0;
    int ok = exec(s,
        "CREATE TABLE card_state(id INTEGER PRIMARY KEY REFERENCES cards(id),"
        "deck INTEGER NOT NULL,state INTEGER DEFAULT 0,stability REAL DEFAULT 0,"
        "difficulty REAL DEFAULT 0,last INTEGER DEFAULT 0,due INTEGER DEFAULT 0,"
        "revision INTEGER DEFAULT 0);"
        "DROP INDEX IF EXISTS queue;"
        "CREATE INDEX queue ON card_state(deck,state,due,id);"
        "INSERT INTO card_state(id,deck,state,stability,difficulty,last,due,revision) "
        "SELECT id,deck,state,stability,difficulty,last,due,revision FROM cards;"
        "PRAGMA user_version=2");
    if (ok && exec(s, "COMMIT"))
        return 1;
    snprintf(s->error, sizeof(s->error), "migration (%d) %.40s",
             sqlite3_errcode(s->db), sqlite3_errmsg(s->db));
    exec(s, "ROLLBACK");
    return 0;
}

int store_open(Store *s, const char *path)
{
    const char *stage = "open";
    s->answers = (AnswerLog){0};
    s->shuffle_seed = 0;
    s->queue = (QueueCache){0};
    s->error[0] = 0;
    if (sqlite3_open_v2(path, &s->db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK)
        goto fail;
    sqlite3_limit(s->db, SQLITE_LIMIT_LENGTH, 256 * 1024 * 1024);
    stage = "config";
    // PSPDEV has no shared-memory VFS. Set EXCLUSIVE before even reading
    // the header so a WAL left by an interrupted session can be recovered.
    if (!exec(s, "PRAGMA locking_mode=EXCLUSIVE; PRAGMA trusted_schema=OFF;"
                 "PRAGMA synchronous=FULL; PRAGMA temp_store=MEMORY; PRAGMA cache_size=128; PRAGMA mmap_size=0"))
        goto fail;
    // PSPDEV ships SQLite 3.7.4, without table-valued PRAGMAs.
    stage = "version";
    sqlite3_stmt *q = prepare(s, "PRAGMA user_version");
    if (!q || sqlite3_step(q) != SQLITE_ROW) {
        sqlite3_finalize(q);
        goto fail;
    }
    int version = sqlite3_column_int(q, 0);
    sqlite3_finalize(q);
    if (version != 1 && version != 2 && version != 3) {
        snprintf(s->error, sizeof(s->error), "unsupported DB version %d", version);
        goto fail;
    }
    stage = "package";
    q = prepare(s, "SELECT uuid,EXISTS(SELECT 1 FROM sqlite_master "
                   "WHERE type='table' AND name='deck_shuffle'),EXISTS(SELECT 1 FROM sqlite_master "
                   "WHERE type='table' AND name='animations') FROM package");
    if (q && sqlite3_step(q) == SQLITE_ROW && sqlite3_column_bytes(q, 0) == 32) {
        memcpy(s->uuid, sqlite3_column_text(q, 0), 33);
        s->has_shuffle = sqlite3_column_int(q, 1);
        s->has_animations = sqlite3_column_int(q, 2);
        sqlite3_finalize(q);
        if (version == 1) {
            stage = "migration";
            if (!migrate_v1(s))
                goto fail;
        }
        stage = "deck limits";
        if (!exec(s, "CREATE TABLE IF NOT EXISTS deck_limits("
                     "deck INTEGER PRIMARY KEY, new_limit INTEGER NOT NULL)"))
            goto fail;
        if (!answers_open(&s->answers, path) || !recover_answers(s)) {
            s->answers.failed = 1;
            strcpy(s->error, "Cannot recover -answers");
            goto fail;
        }
        return 1;
    }
    sqlite3_finalize(q);
fail:
    if (!s->error[0])
        snprintf(s->error, sizeof(s->error), "%s (%d) %.40s", stage,
                 sqlite3_errcode(s->db), sqlite3_errmsg(s->db));
    store_close(s);
    return 0;
}

int store_begin_study(Store *s)
{
    // Switch only on entering study, even when upgrading legacy decks.
    sqlite3_stmt *q = prepare(s, "PRAGMA journal_mode=WAL");
    int ok = q && sqlite3_step(q) == SQLITE_ROW && sqlite3_column_text(q, 0)
             && !strcmp((const char *)sqlite3_column_text(q, 0), "wal");
    if (sqlite3_finalize(q) != SQLITE_OK || !ok)
        return 0;
    // Let SQLite retain up to 3 MiB of pages on demand while studying.
    // A smaller cache spills dirty pages to WAL during shuffled reviews.
    // SQLite 3.7.4 takes a page count, not a byte budget.
    q = prepare(s, "PRAGMA page_size");
    int bytes = q && sqlite3_step(q) == SQLITE_ROW ? sqlite3_column_int(q, 0) : 0;
    sqlite3_finalize(q);
    if (bytes >= 512 && bytes <= 65536) {
        char config[48];
        snprintf(config, sizeof(config), "PRAGMA cache_size=%d", 3 * 1024 * 1024 / bytes);
        exec(s, config);
    }
    // Start the batch and allocate its log once, before the first rating.
    if (!exec(s, "BEGIN IMMEDIATE")) {
        s->answers.failed = 1;
        return 0;
    }
    if (!answers_prepare(&s->answers)) {
        s->answers.failed = 1;
        return finish(s, 0);
    }
    return 1;
}

int history(Store *s, Calendar *calendar)
{
    sqlite3_stmt *q = prepare(s, "SELECT day,total FROM daily WHERE day BETWEEN ? AND ?");
    if (!q)
        return 0;
    int today = calendar->start + calendar->today;
    sqlite3_bind_int(q, 1, calendar->start);
    sqlite3_bind_int(q, 2, today);
    int rc;
    while ((rc = sqlite3_step(q)) == SQLITE_ROW) {
        int day = sqlite3_column_int(q, 0);
        calendar_add(calendar, day - calendar->start, sqlite3_column_int(q, 1));
    }
    sqlite3_finalize(q);
    return rc == SQLITE_DONE;
}

#define ACTIVE_CARDS " FROM tree t JOIN decks b ON b.id=t.child " \
                     "JOIN card_state x ON x.deck=b.id WHERE t.parent=?1 AND b.owner IS NULL "

// Only an enabled deck has a row. Older packages may lack this table.
int set_shuffle(Store *s, int deck, int enabled)
{
    if (!exec(s, "BEGIN IMMEDIATE"))
        return 0;
    if (!s->has_shuffle && !exec(s, "CREATE TABLE deck_shuffle(deck INTEGER PRIMARY KEY)"))
        return finish(s, 0);
    sqlite3_stmt *q = prepare(s, enabled ?
        "INSERT OR REPLACE INTO deck_shuffle SELECT id FROM decks WHERE id=?1" :
        "DELETE FROM deck_shuffle WHERE deck=?1");
    if (!q)
        return finish(s, 0);
    sqlite3_bind_int(q, 1, deck);
    if (!finish(s, done(q) && sqlite3_changes(s->db) == 1))
        return 0;
    s->has_shuffle = 1;
    return 1;
}

static int shuffle_enabled(Store *s, int deck, int *enabled)
{
    *enabled = 0;
    if (!s->has_shuffle)
        return 1;
    sqlite3_stmt *q = prepare(s, "SELECT 1 FROM deck_shuffle WHERE deck=?1");
    if (!q)
        return 0;
    sqlite3_bind_int(q, 1, deck);
    int rc = sqlite3_step(q);
    *enabled = rc == SQLITE_ROW;
    sqlite3_finalize(q);
    return rc == SQLITE_ROW || rc == SQLITE_DONE;
}

// A shuffle never borrows learning steps from the next study day.
static int64_t learn_until(int64_t now)
{
    int64_t last = day_start(study_day(now) + 1) - 1;
    return now + LEARN_AHEAD < last ? now + LEARN_AHEAD : last;
}

int set_new_limit(Store *s, int deck, int limit)
{
    if (limit < 0 || limit > MAX_NEW || limit % NEW_STEP)
        return 0;
    sqlite3_stmt *q = prepare(s, "INSERT OR REPLACE INTO deck_limits(deck,new_limit) "
                                "SELECT id,?2 FROM decks WHERE id=?1");
    if (!q)
        return 0;
    sqlite3_bind_int(q, 1, deck);
    sqlite3_bind_int(q, 2, limit);
    return done(q) && sqlite3_changes(s->db) == 1;
}

typedef struct {
    int deck, merged, sibling, taken;
    Counts counts;
    NewBatch batch;
    int *full;
} Budget;

// Only shuffled study needs more than a 12-ID prefix. Allocate larger
// lists for active branches as needed, then release each child on merge.
static int *candidates(Budget *b)
{
    return b->full ? b->full : b->batch.ids;
}

static void offer(Budget *b, int id)
{
    int *ids = candidates(b);
    int cap = b->full ? b->counts.limit : NEW_BATCH;
    int i = b->batch.size;
    if (i < cap) {
        ++b->batch.size;
    } else {
        --i;
        if (id >= ids[i])
            return;
    }
    while (i && ids[i - 1] > id) {
        ids[i] = ids[i - 1];
        --i;
    }
    ids[i] = id;
}

static int random_slot(Store *s, int count)
{
    uint32_t x = s->shuffle_seed;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->shuffle_seed = x;
    return (int)(((uint64_t)x * count) >> 32);
}

// A parent can have cards of its own as well as direct child branches.
// Balance the day's introductions, including answers before a queue rebuild.
// Break ties randomly so even a small parent quota can reach every branch.
static int balance_new(Store *s, Budget *list, int parent, int own_introduced)
{
    Budget *b = &list[parent];
    int count = b->counts.fresh;
    int *ids = count ? malloc(count * sizeof(int)) : NULL;
    if (count && !ids)
        return 0;
    for (int slot = 0; slot < count; ++slot) {
        Budget *pick = NULL;
        int best = 0, ties = 0;
        for (int i = parent; i >= 0; i = list[i].sibling) {
            Budget *d = &list[i];
            if (d->taken == d->batch.size)
                continue;
            int used = (d == b ? own_introduced : d->counts.introduced) + d->taken;
            if (!pick || used < best) {
                best = used;
                ties = 1;
                pick = d;
            } else if (used == best && !random_slot(s, ++ties)) {
                pick = d;
            }
        }
        if (!pick) {
            free(ids);
            return 0;
        }
        ids[slot] = candidates(pick)[pick->taken++];
    }
    for (int i = parent; i >= 0; i = list[i].sibling) {
        free(list[i].full);
        list[i].full = NULL;
    }
    b->full = ids;
    b->batch.size = count;
    b->taken = 0;
    return 1;
}

// Process smaller subtrees first. A descendant already merged into its
// direct parent must not be added again when we visit a higher ancestor.
static int merge_children(sqlite3_stmt *q, Budget *list, int n, Budget *b, int shuffled)
{
    sqlite3_reset(q);
    sqlite3_bind_int(q, 1, b->deck);
    int rc;
    while ((rc = sqlite3_step(q)) == SQLITE_ROW) {
        int child = sqlite3_column_int(q, 0);
        for (int i = 0; i < n; ++i) {
            Budget *d = &list[i];
            if (d->deck != child || d->merged)
                continue;
            b->counts.introduced += d->counts.introduced;
            b->counts.fresh += d->counts.fresh;
            b->counts.learning += d->counts.learning;
            b->counts.due += d->counts.due;
            if (shuffled) {
                // Link immediate children only. The child's own subtree
                // has already been reduced to a single balanced list.
                d->sibling = b->sibling;
                b->sibling = i;
            } else {
                for (int j = 0; j < d->batch.size; ++j)
                    offer(b, candidates(d)[j]);
            }
            d->merged = 1;
            break;
        }
    }
    return rc == SQLITE_DONE;
}

static int count_due(sqlite3_stmt *q, Budget *b, int64_t now)
{
    sqlite3_bind_int(q, 1, b->deck);
    for (int state = LEARN_ONE; state <= RELEARN; ++state) {
        sqlite3_bind_int(q, 2, state);
        sqlite3_bind_int64(q, 3, state == REVIEW ? now : now + LEARN_AHEAD);
        if (sqlite3_step(q) != SQLITE_ROW)
            return 0;
        if (state == REVIEW)
            b->counts.due += sqlite3_column_int(q, 0);
        else
            b->counts.learning += sqlite3_column_int(q, 0);
        sqlite3_reset(q);
    }
    return 1;
}

typedef struct {
    int deck, new_only;
    Counts *counts;
    NewBatch *batch;
    int **mixed_ids;
    CountVisitor visit;
    void *data;
} Summary;

// At 03:40-03:59 a parent and its children can have different modes.
// Adjust the final totals independently, after merging the subtrees.
static int exclude_tomorrow(Store *s, Budget *b, int64_t now)
{
    int enabled;
    if (!shuffle_enabled(s, b->deck, &enabled))
        return 0;
    if (!enabled)
        return 1;
    sqlite3_stmt *q = prepare(s, "SELECT count(*)" ACTIVE_CARDS
        "AND x.state IN (?2,?3,?4) AND x.due>?5 AND x.due<=?6");
    if (!q)
        return 0;
    sqlite3_bind_int(q, 1, b->deck);
    sqlite3_bind_int(q, 2, LEARN_ONE);
    sqlite3_bind_int(q, 3, LEARN_TWO);
    sqlite3_bind_int(q, 4, RELEARN);
    sqlite3_bind_int64(q, 5, learn_until(now));
    sqlite3_bind_int64(q, 6, now + LEARN_AHEAD);
    int ok = sqlite3_step(q) == SQLITE_ROW;
    if (ok)
        b->counts.learning -= sqlite3_column_int(q, 0);
    sqlite3_finalize(q);
    return ok;
}

// With a visitor, count the whole package. Otherwise restrict the scan
// to the selected subtree. The caller owns the read transaction.
static int summarize(Store *s, int64_t now, Summary out)
{
    const char *sql =
        "SELECT d.id,coalesce(l.new_limit,?2),d.owner,coalesce(r.n,0),"
        "(SELECT count(*) FROM tree k WHERE k.parent=d.id) AS subtree "
        "FROM decks d LEFT JOIN deck_limits l ON l.deck=d.id "
        "LEFT JOIN (SELECT c.deck,count(*) AS n FROM reviews r JOIN card_state c ON c.id=r.card "
        " WHERE r.day=?3 AND r.first=1 GROUP BY c.deck) r ON r.deck=d.id "
        "WHERE ?1 IS NULL OR d.id IN (SELECT child FROM tree WHERE parent=?1) "
        "ORDER BY subtree";
    sqlite3_stmt *children = NULL;
    sqlite3_stmt *nodes = prepare(s, sql);
    // Normal new cards have due=0. A custom date can make a lower ID
    // eligible too. Merge those ranges without sorting the whole new deck.
    sqlite3_stmt *cards = prepare(s, out.mixed_ids ?
        "SELECT * FROM (SELECT id,due FROM card_state WHERE deck=?1 AND state=?2 AND due=0 "
        "ORDER BY id LIMIT ?4) UNION ALL "
        "SELECT id,due FROM card_state WHERE deck=?1 AND state=?2 AND due>0 AND due<=?3 UNION ALL "
        "SELECT id,due FROM card_state WHERE deck=?1 AND state=?2 AND due<0" :
        "SELECT id,due FROM card_state WHERE deck=?1 AND state=?2 AND due<=?3 ORDER BY due,id LIMIT ?4");
    sqlite3_stmt *due = out.new_only ? NULL : prepare(s,
        "SELECT count(*) FROM card_state WHERE deck=?1 AND state=?2 AND due<=?3");
    Budget *list = NULL;
    int n = 0, capacity = 0, ok = 0, rc;
    int dated = 0;
    if (!nodes || !cards || (!out.new_only && !due))
        goto end;
    if (!out.visit)
        sqlite3_bind_int(nodes, 1, out.deck);
    sqlite3_bind_int(nodes, 2, DEFAULT_NEW);
    sqlite3_bind_int(nodes, 3, study_day(now));
    sqlite3_bind_int(cards, 2, NEW_CARD);
    sqlite3_bind_int64(cards, 3, now);
    while ((rc = sqlite3_step(nodes)) == SQLITE_ROW) {
        if (n == capacity) {
            capacity = capacity ? capacity * 2 : 8;
            Budget *more = realloc(list, capacity * sizeof(*list));
            if (!more)
                goto end;
            list = more;
        }
        Budget *b = &list[n++];
        *b = (Budget){.deck = sqlite3_column_int(nodes, 0), .sibling = -1,
                      .counts.limit = sqlite3_column_int(nodes, 1),
                      .counts.introduced = sqlite3_column_int(nodes, 3)};
        Counts *c = &b->counts;
        if (c->limit < 0 || c->limit > MAX_NEW)
            goto end;
        if (out.mixed_ids && c->limit > NEW_BATCH) {
            b->full = malloc(c->limit * sizeof(int));
            if (!b->full)
                goto end;
        }
        int own_introduced = c->introduced;
        if (sqlite3_column_int(nodes, 4) > 1) {
            if (!children)
                children = prepare(s, "SELECT child FROM tree WHERE parent=?1 AND child!=?1");
            if (!children || !merge_children(children, list, n - 1, b, out.mixed_ids != NULL))
                goto end;
        }
        int active = sqlite3_column_type(nodes, 2) == SQLITE_NULL;
        if (active && due && !count_due(due, b, now))
            goto end;
        int left = c->limit - c->introduced;
        if (left <= 0 || !active) {
            c->fresh = b->batch.size = 0;
        } else {
            sqlite3_reset(cards);
            sqlite3_bind_int(cards, 1, b->deck);
            sqlite3_bind_int(cards, 4, left);
            while ((rc = sqlite3_step(cards)) == SQLITE_ROW) {
                if (out.batch || out.mixed_ids) {
                    offer(b, sqlite3_column_int(cards, 0));
                    if (sqlite3_column_int64(cards, 1) != 0)
                        dated = 1;
                }
                ++c->fresh;
            }
            if (rc != SQLITE_DONE)
                goto end;
            if (c->fresh > left)
                c->fresh = left;
            if (b->batch.size > left)
                b->batch.size = left;
        }
        if (b->sibling >= 0 && !balance_new(s, list, n - 1, own_introduced))
            goto end;
    }
    if (rc != SQLITE_DONE)
        goto end;
    if (n && s->has_shuffle && due && learn_until(now) < now + LEARN_AHEAD) {
        for (int i = out.visit ? 0 : n - 1; i < n; ++i)
            if (list[i].counts.learning && !exclude_tomorrow(s, &list[i], now))
                goto end;
    }
    if (out.visit) {
        for (int i = 0; i < n; ++i)
            out.visit(list[i].deck, &list[i].counts, out.data);
    } else {
        if (!n || list[n - 1].deck != out.deck)
            goto end;
        Budget *root = &list[n - 1];
        if (out.new_only) {
            root->counts.learning = out.counts->learning;
            root->counts.due = out.counts->due;
        }
        *out.counts = root->counts;
        if (out.mixed_ids && root->counts.fresh) {
            if (root->batch.size != root->counts.fresh)
                goto end;
            size_t bytes = root->counts.fresh * sizeof(int);
            *out.mixed_ids = malloc(bytes);
            if (!*out.mixed_ids)
                goto end;
            memcpy(*out.mixed_ids, candidates(root), bytes);
        }
        if (out.batch) {
            *out.batch = root->batch;
            // With custom dates a shrinking parent limit can change the
            // eligible ID order after each introduction.
            if (dated && out.batch->size > 1)
                out.batch->size = 1;
        }
    }
    ok = 1;
end:
    sqlite3_finalize(children);
    sqlite3_finalize(due);
    sqlite3_finalize(cards);
    sqlite3_finalize(nodes);
    for (int i = 0; i < n; ++i)
        free(list[i].full);
    free(list);
    return ok;
}

int deck_counts(Store *s, int deck, int64_t now, Counts *counts)
{
    int standalone = sqlite3_get_autocommit(s->db);
    if (standalone && !exec(s, "BEGIN"))
        return 0;
    int ok = summarize(s, now, (Summary){.deck = deck, .counts = counts});
    return standalone ? finish(s, ok) : ok;
}

#define NEXT_DUE "SELECT min((SELECT due FROM card_state WHERE deck=b.id AND state=?2 " \
                 "AND due>?3 ORDER BY due,id LIMIT 1)) "

// One indexed seek per active deck and state. A learning card enters the
// count 20 minutes early, even if it is not yet eligible for normal priority.
static int queue_expiry(Store *s, const int *deck, int64_t now, int64_t *expires)
{
    sqlite3_stmt *q = prepare(s, deck ?
        NEXT_DUE "FROM tree t JOIN decks b ON b.id=t.child WHERE t.parent=?1 AND b.owner IS NULL" :
        NEXT_DUE "FROM decks b WHERE b.owner IS NULL");
    if (!q)
        return 0;
    if (deck)
        sqlite3_bind_int(q, 1, *deck);
    *expires = day_start(study_day(now) + 1);
    for (int state = NEW_CARD; state <= RELEARN; ++state) {
        int ahead = state == NEW_CARD || state == REVIEW ? 0 : LEARN_AHEAD;
        sqlite3_reset(q);
        sqlite3_bind_int(q, 2, state);
        sqlite3_bind_int64(q, 3, now + ahead);
        if (sqlite3_step(q) != SQLITE_ROW) {
            sqlite3_finalize(q);
            return 0;
        }
        if (sqlite3_column_type(q, 0) != SQLITE_NULL) {
            int64_t at = sqlite3_column_int64(q, 0) - ahead;
            if (at < *expires)
                *expires = at;
        }
    }
    sqlite3_finalize(q);
    return 1;
}

int all_deck_counts(Store *s, int64_t now, CountVisitor visit, void *data, int64_t *expires)
{
    // A full scan already owns a transaction. Standalone refreshes need
    // the counts and their expiry to come from the same snapshot, too.
    int standalone = sqlite3_get_autocommit(s->db);
    if (standalone && !exec(s, "BEGIN"))
        return 0;
    int ok = visit && summarize(s, now, (Summary){.visit = visit, .data = data}) &&
             queue_expiry(s, NULL, now, expires);
    return standalone ? finish(s, ok) : ok;
}

static int cache_current(Store *s, int64_t now)
{
    QueueCache *c = &s->queue;
    return now >= c->as_of && now < c->expires &&
           c->changes == sqlite3_total_changes(s->db);
}

static int pool_size(const Counts *c)
{
    return c->fresh + c->learning + c->due;
}

// The queue index covers both ranges. Use the same query for large decks
// where retaining every due ID would cost more than 64 KiB.
static int read_due_ids(Store *s, int offset, int length, int *ids)
{
    QueueCache *c = &s->queue;
    sqlite3_stmt *q = prepare(s,
        "SELECT x.id" ACTIVE_CARDS "AND x.state=?2 AND x.due<=?3 "
        "UNION ALL SELECT x.id" ACTIVE_CARDS "AND x.state IN (?4,?5,?6) AND x.due<=?7 "
        "LIMIT ?8 OFFSET ?9");
    if (!q)
        return 0;
    sqlite3_bind_int(q, 1, c->deck);
    sqlite3_bind_int(q, 2, REVIEW);
    sqlite3_bind_int64(q, 3, c->as_of);
    sqlite3_bind_int(q, 4, LEARN_ONE);
    sqlite3_bind_int(q, 5, LEARN_TWO);
    sqlite3_bind_int(q, 6, RELEARN);
    sqlite3_bind_int64(q, 7, learn_until(c->as_of));
    sqlite3_bind_int(q, 8, length);
    sqlite3_bind_int(q, 9, offset);
    int n = 0, rc;
    while ((rc = sqlite3_step(q)) == SQLITE_ROW)
        ids[n++] = sqlite3_column_int(q, 0);
    sqlite3_finalize(q);
    return rc == SQLITE_DONE && n == length;
}

static int mix_due(Store *s)
{
    QueueCache *c = &s->queue;
    int total = pool_size(&c->counts);
    int fresh = c->counts.fresh;
    if (total == fresh)
        return 1;
    enum { MAX_MIXED_IDS = 64 * 1024 / sizeof(int) };
    int *ids = total <= MAX_MIXED_IDS ? realloc(c->mixed_ids, total * sizeof(int)) : NULL;
    if (!ids) {
        c->uncached_due = 1;
        return 1;
    }
    c->mixed_ids = ids;
    return read_due_ids(s, 0, total - fresh, ids + fresh);
}

static int mixed_id(Store *s, int slot, int *id)
{
    QueueCache *c = &s->queue;
    c->slot = slot;
    if (c->uncached_due && slot >= c->counts.fresh)
        return read_due_ids(s, slot - c->counts.fresh, 1, id);
    *id = c->mixed_ids[slot];
    return 1;
}

// Draw without replacement. Only a committed answer can remove an ID.
// A learning step stays in the pool and can land anywhere after the next card.
static int pick_mixed(Store *s, int previous, int *id)
{
    int total = pool_size(&s->queue.counts);
    if (!total)
        return 0;
    int slot = random_slot(s, total);
    if (!mixed_id(s, slot, id))
        return -1;
    if (total > 1 && *id == previous) {
        int other = random_slot(s, total - 1);
        if (!mixed_id(s, other + (other >= slot), id))
            return -1;
    }
    return 1;
}

static int load_queue(Store *s, int deck, int64_t now)
{
    QueueCache *c = &s->queue;
    Summary out = {.deck = deck, .counts = &c->counts, .batch = &c->fresh};
    if (c->deck != deck || !cache_current(s, now)) {
        free(c->mixed_ids);
        *c = (QueueCache){.deck = deck, .changes = sqlite3_total_changes(s->db), .as_of = now};
        if (!shuffle_enabled(s, deck, &c->shuffled))
            return 0;
        if (c->shuffled) {
            out.batch = NULL;
            out.mixed_ids = &c->mixed_ids;
            if (!s->shuffle_seed)
                s->shuffle_seed = (uint32_t)now | 1u;
        }
        if (!summarize(s, now, out) ||
            !queue_expiry(s, &deck, now, &c->expires) ||
            (c->shuffled && !mix_due(s)))
            return 0;
    } else if (!c->shuffled && c->counts.fresh && !c->fresh.size) {
        out.new_only = 1;
        if (!summarize(s, now, out))
            return 0;
    }
    c->as_of = now;
    return 1;
}

enum Queue { LEARNING_QUEUE, REVIEW_QUEUE };

static int pick(Store *s, int deck, enum Queue queue, int64_t until, int previous, int *id)
{
    int learning = queue == LEARNING_QUEUE;
    // Each deck's queue index already orders reviews by due and id.
    // Compare only the first due review from each active deck.
    sqlite3_stmt *q = prepare(s, learning ?
        "SELECT x.id" ACTIVE_CARDS "AND x.due<=?2 AND x.state IN (?3,?4,?5) "
        "ORDER BY x.id=?6,x.due,x.id LIMIT 1" :
        "SELECT x.id FROM tree t JOIN decks b ON b.id=t.child JOIN card_state x ON x.id=("
        "SELECT id FROM card_state WHERE deck=b.id AND state=?3 AND due<=?2 ORDER BY due,id LIMIT 1) "
        "WHERE t.parent=?1 AND b.owner IS NULL ORDER BY x.due,x.id LIMIT 1");
    if (!q)
        return -1;
    sqlite3_bind_int(q, 1, deck);
    sqlite3_bind_int64(q, 2, until);
    if (learning) {
        sqlite3_bind_int(q, 3, LEARN_ONE);
        sqlite3_bind_int(q, 4, LEARN_TWO);
        sqlite3_bind_int(q, 5, RELEARN);
        sqlite3_bind_int(q, 6, previous);
    } else {
        sqlite3_bind_int(q, 3, REVIEW);
    }
    int rc = sqlite3_step(q);
    if (rc == SQLITE_ROW)
        *id = sqlite3_column_int(q, 0);
    sqlite3_finalize(q);
    return rc == SQLITE_ROW ? 1 : rc == SQLITE_DONE ? 0 : -1;
}

static int pick_ordered(Store *s, int deck, int64_t now, int previous, int *id)
{
    Counts *counts = &s->queue.counts;
    int found = 0;
    if (counts->learning)
        found = pick(s, deck, LEARNING_QUEUE, now, 0, id);
    if (!found && counts->due)
        found = pick(s, deck, REVIEW_QUEUE, now, 0, id);
    if (!found && s->queue.fresh.size) {
        *id = s->queue.fresh.ids[0];
        found = 1;
    }
    // Only fill idle time with short learning steps. Never pull reviews forward.
    if (!found && counts->learning)
        found = pick(s, deck, LEARNING_QUEUE, now + LEARN_AHEAD, previous, id);
    return found;
}

static int fetch_card(Store *s, int deck, int64_t now, int previous, Card *card)
{
    if (!load_queue(s, deck, now))
        return -1;
    int id = 0;
    int found = s->queue.shuffled ? pick_mixed(s, previous, &id) :
                                   pick_ordered(s, deck, now, previous, &id);
    if (found != 1)
        return found;

    sqlite3_stmt *q = prepare(s,
        "SELECT s.id,s.revision,s.state,s.stability,s.difficulty,s.last,s.due,"
        "c.front,c.back,c.question_audio,coalesce(c.answer_audio,c.question_audio) "
        "FROM card_state s JOIN cards c ON c.id=s.id JOIN decks d ON d.id=s.deck "
        "WHERE s.id=? AND d.owner IS NULL");
    if (!q)
        return -1;
    sqlite3_bind_int(q, 1, id);
    int result = -1;
    if (sqlite3_step(q) != SQLITE_ROW || sqlite3_column_bytes(q, 7) >= 65536 ||
        sqlite3_column_bytes(q, 8) >= 65536)
        goto end;
    card->id = sqlite3_column_int(q, 0);
    card->revision = sqlite3_column_int(q, 1);
    card->memory.state = sqlite3_column_int(q, 2);
    card->memory.stability = sqlite3_column_double(q, 3);
    card->memory.difficulty = sqlite3_column_double(q, 4);
    card->memory.last = sqlite3_column_int64(q, 5);
    card->memory.due = sqlite3_column_int64(q, 6);
    for (int j = 0; j < 2; ++j) {
        const unsigned char *text = sqlite3_column_text(q, 7 + j);
        if (!text)
            goto end;
        memcpy(card->face[j], text, sqlite3_column_bytes(q, 7 + j) + 1);
        card->audio[j] = sqlite3_column_int(q, 9 + j);
    }
    result = 1;
end:
    sqlite3_finalize(q);
    return result;
}

int next_card(Store *s, int deck, int64_t now, Counts *counts, int previous, Card *card)
{
    // A study transaction already sees all ratings in this session.
    int standalone = sqlite3_get_autocommit(s->db);
    if (s->answers.failed || (standalone && !exec(s, "BEGIN")))
        return -1;
    int rc = fetch_card(s, deck, now, previous, card);
    if (standalone ? !finish(s, rc >= 0) : rc < 0) {
        s->queue.expires = 0;
        return -1;
    }
    *counts = s->queue.counts;
    s->queue.card = rc ? card->id : 0;
    s->queue.revision = rc ? card->revision : 0;
    return rc;
}

int still_current(Store *s, const Card *card)
{
    sqlite3_stmt *q = prepare(s, "SELECT 1 FROM card_state c JOIN decks d ON d.id=c.deck "
                                 "WHERE c.id=? AND c.revision=? AND d.owner IS NULL");
    if (!q)
        return 0;
    sqlite3_bind_int(q, 1, card->id);
    sqlite3_bind_int(q, 2, card->revision);
    int ok = sqlite3_step(q) == SQLITE_ROW;
    sqlite3_finalize(q);
    return ok;
}

// Keep the displayed card in the header until the rating is durable.
static void advance_queue(Store *s, int state, Memory next, int64_t now)
{
    QueueCache *c = &s->queue;
    int64_t at = next.due - (next.state == REVIEW ? 0 : LEARN_AHEAD);
    if (c->shuffled) {
        if (next.state != REVIEW && next.due > learn_until(now) && at <= now)
            at = day_start(study_day(now) + 1);
        if (c->uncached_due) {
            if (state == NEW_CARD)
                c->mixed_ids[c->slot] = c->mixed_ids[c->counts.fresh - 1];
        } else if (at > now) {
            c->mixed_ids[c->slot] = c->mixed_ids[pool_size(&c->counts) - 1];
        }
    }
    if (state == NEW_CARD) {
        --c->counts.fresh;
        ++c->counts.introduced;
        if (!c->shuffled) {
            --c->fresh.size;
            memmove(c->fresh.ids, c->fresh.ids + 1, c->fresh.size * sizeof(int));
        }
    } else if (state == REVIEW) {
        --c->counts.due;
    } else {
        --c->counts.learning;
    }
    if (at <= now) {
        if (next.state == REVIEW)
            ++c->counts.due;
        else
            ++c->counts.learning;
    } else if (at < c->expires) {
        c->expires = at;
    }
    c->card = 0;
    c->as_of = now;
    c->changes = sqlite3_total_changes(s->db);
}

// Both normal study and crash recovery use exactly the same SQL.
static int apply_answer(Store *s, Answer *a, Memory old, Memory m)
{
    int day = study_day(a->time), first = old.state == NEW_CARD;
    sqlite3_stmt *q = prepare(s, "UPDATE card_state SET state=?,stability=?,difficulty=?,"
        "last=?,due=?,revision=revision+1 WHERE id=? AND revision=? "
        "AND deck IN (SELECT id FROM decks WHERE owner IS NULL)");
    if (!q || !isfinite(m.stability)) {
        sqlite3_finalize(q);
        return 0;
    }
    sqlite3_bind_int(q, 1, m.state);
    sqlite3_bind_double(q, 2, m.stability);
    sqlite3_bind_double(q, 3, m.difficulty);
    sqlite3_bind_int64(q, 4, a->time);
    sqlite3_bind_int64(q, 5, m.due);
    sqlite3_bind_int(q, 6, a->card);
    sqlite3_bind_int(q, 7, a->revision);
    if (!done(q) || sqlite3_changes(s->db) != 1)
        return 0;
    q = prepare(s, "INSERT INTO reviews(card,day,answered,rating,first,stability,difficulty,due)"
                   " VALUES(?,?,?,?,?,?,?,?)");
    if (!q)
        return 0;
    sqlite3_bind_int(q, 1, a->card);
    sqlite3_bind_int(q, 2, day);
    sqlite3_bind_int64(q, 3, a->time);
    sqlite3_bind_int(q, 4, a->rating);
    sqlite3_bind_int(q, 5, first);
    sqlite3_bind_double(q, 6, m.stability);
    sqlite3_bind_double(q, 7, m.difficulty);
    sqlite3_bind_int64(q, 8, m.due);
    if (!done(q) || (a->review && sqlite3_last_insert_rowid(s->db) != a->review))
        return 0;
    a->review = sqlite3_last_insert_rowid(s->db);
    // Both statements are inside the same IMMEDIATE transaction.
    q = prepare(s, "INSERT OR IGNORE INTO daily(day,total,introduced) VALUES(?,0,0)");
    if (!q)
        return 0;
    sqlite3_bind_int(q, 1, day);
    if (!done(q))
        return 0;
    q = prepare(s, "UPDATE daily SET total=total+1,introduced=introduced+?2 WHERE day=?1");
    if (!q)
        return 0;
    sqlite3_bind_int(q, 1, day);
    sqlite3_bind_int(q, 2, first);
    return done(q) && sqlite3_changes(s->db) == 1;
}

static int replay_answer(Store *s, Answer *a)
{
    // The commit can reach disk just before power loss or a failed unlink.
    // Accept a previously committed record only if its history row matches.
    sqlite3_stmt *q = prepare(s, "SELECT card,answered,rating FROM reviews WHERE id=?");
    if (!q)
        return 0;
    sqlite3_bind_int64(q, 1, a->review);
    int rc = sqlite3_step(q);
    if (rc == SQLITE_ROW) {
        int match = sqlite3_column_int(q, 0) == a->card &&
                    sqlite3_column_int64(q, 1) == a->time &&
                    sqlite3_column_int(q, 2) == a->rating;
        sqlite3_finalize(q);
        return match;
    }
    sqlite3_finalize(q);
    if (rc != SQLITE_DONE)
        return 0;
    q = prepare(s, "SELECT state,stability,difficulty,last,due FROM card_state "
                   "WHERE id=? AND revision=?");
    if (!q)
        return 0;
    sqlite3_bind_int(q, 1, a->card);
    sqlite3_bind_int(q, 2, a->revision);
    if (sqlite3_step(q) != SQLITE_ROW) {
        sqlite3_finalize(q);
        return 0;
    }
    Memory old = {.state = sqlite3_column_int(q, 0), .stability = sqlite3_column_double(q, 1),
                  .difficulty = sqlite3_column_double(q, 2), .last = sqlite3_column_int64(q, 3),
                  .due = sqlite3_column_int64(q, 4)};
    sqlite3_finalize(q);
    return apply_answer(s, a, old, schedule(old, a->rating, a->time, a->retention));
}

static int recover_answers(Store *s)
{
    AnswerLog *log = &s->answers;
    if (!log->file)
        return 1;
    if (!exec(s, "BEGIN IMMEDIATE"))
        return 0;
    // A short final write cannot have been acknowledged. A damaged complete
    // record, a gap or a UUID mismatch must preserve the file for diagnosis.
    int64_t previous = 0;
    for (sqlite3_int64 pos = 0; pos + ANSWER_BYTES <= log->size; pos += ANSWER_BYTES) {
        Answer a;
        if (!answers_read(log, s->uuid, pos, &a) ||
            (pos && a.review - 1 != previous) || !replay_answer(s, &a))
            return finish(s, 0);
        previous = a.review;
    }
    return finish(s, 1) && answers_clear(log);
}

int save_rating(Store *s, const Card *card, int rating, int64_t now, int retention)
{
    AnswerLog *log = &s->answers;
    if (log->failed || rating < AGAIN || rating > EASY || retention < MIN_RETENTION ||
        retention > MAX_RETENTION)
        return 0;
    if (log->file && sqlite3_get_autocommit(s->db)) {
        // SQLite rolled back the session (e.g. after an I/O error).
        log->failed = 1;
        return 0;
    }
    if (!log->file && !exec(s, "BEGIN IMMEDIATE"))
        return 0;
    QueueCache *c = &s->queue;
    int cached = cache_current(s, now) && c->card == card->id &&
                 c->revision == card->revision &&
                 (c->shuffled || card->memory.state != NEW_CARD ||
                  (c->fresh.size && c->fresh.ids[0] == card->id));
    Memory m = schedule(card->memory, rating, now, retention);
    Answer a = {.card = card->id, .revision = card->revision, .time = now,
                .rating = rating, .retention = retention};
    int ok = apply_answer(s, &a, card->memory, m);
    if (log->file) {
        if (!ok || !answers_append(log, s->uuid, &a)) {
            // Even a failed sync may have written a valid record. Reopen
            // and reconcile before allowing another rating.
            log->failed = 1;
            return finish(s, 0);
        }
    } else if (!finish(s, ok)) {
        return 0;
    }
    if (cached)
        advance_queue(s, card->memory.state, m, now);
    else
        s->queue.expires = 0;
    return 1;
}

int set_pause(Store *s, int deck, int pause, int64_t now)
{
    if (!exec(s, "BEGIN IMMEDIATE"))
        return 0;
    // Old databases may store an adjustment for the oldest overdue card in
    // shift. No card was moved at pause time, so only the timestamp matters.
    const char *query = pause ?
        "SELECT max(d.owner) FROM tree t JOIN decks d ON d.id=t.child WHERE t.parent=?" :
        "SELECT paused FROM decks WHERE id=?1 AND owner=?1 AND paused IS NOT NULL";
    sqlite3_stmt *q = prepare(s, query);
    if (!q)
        return finish(s, 0);
    sqlite3_bind_int(q, 1, deck);
    if (sqlite3_step(q) != SQLITE_ROW || (pause && sqlite3_column_type(q, 0) != SQLITE_NULL)) {
        sqlite3_finalize(q);
        return finish(s, 0);
    }
    int64_t paused = pause ? now : sqlite3_column_int64(q, 0);
    int64_t shift = pause ? 0 : pause_days(study_day(now), study_day(paused));
    sqlite3_finalize(q);
    if (pause) {
        // In older builds shift=1 represents no extra adjustment.
        q = prepare(s, "UPDATE decks SET owner=?1,paused=?2,shift=1 "
                       "WHERE id IN (SELECT child FROM tree WHERE parent=?1)");
        if (!q)
            return finish(s, 0);
        sqlite3_bind_int64(q, 2, now);
    } else {
        if (shift) {
            q = prepare(s, "UPDATE card_state SET due=due+CASE WHEN state=3 THEN ?1 ELSE ?2 END,"
                           "revision=revision+1 WHERE state!=0 "
                           "AND deck IN (SELECT id FROM decks WHERE owner=?3)");
            if (!q)
                return finish(s, 0);
            sqlite3_bind_int64(q, 1, shift * 86400);
            sqlite3_bind_int64(q, 2, now - paused);
            sqlite3_bind_int(q, 3, deck);
            if (!done(q))
                return finish(s, 0);
        }
        q = prepare(s, "UPDATE decks SET owner=NULL,paused=NULL,shift=NULL WHERE owner=?");
        if (!q)
            return finish(s, 0);
    }
    sqlite3_bind_int(q, 1, deck);
    return finish(s, done(q) && sqlite3_changes(s->db) > 0);
}
