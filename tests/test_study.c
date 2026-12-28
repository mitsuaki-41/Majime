#include "store.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void calendar_test(void)
{
    Calendar c = calendar_for(19723 + 365); // 2024-12-31
    assert(calendar_level(&c, 0) == 0);
    calendar_add(&c, 0, 0);
    calendar_add(&c, 1, 2);
    calendar_add(&c, 1, 3); // A second database on the same day.
    assert(c.totals[1] == 5 && calendar_level(&c, 1) == 4);
    assert(!c.quartiles_dirty);

    // The extreme outlier must not push all other days into the lowest band.
    const int values[] = {0, 5, 18, 1, 9, 11, 3, 7};
    const int levels[] = {0, 2, 4, 1, 3, 3, 1, 2};
    for (int i = 2; i < 8; ++i)
        calendar_add(&c, i, values[i]);
    calendar_add(&c, c.today, 1000000);
    assert(c.quartiles_dirty);
    for (int i = 0; i < 8; ++i)
        assert(calendar_level(&c, i) == levels[i]);
    assert(!c.quartiles_dirty && calendar_level(&c, c.today) == 4);
    calendar_add(&c, 3, 8); // Both days with 9 reviews now straddle the median.
    assert(calendar_level(&c, 3) == 3 && calendar_level(&c, 4) == 3);

    c = calendar_for(19723 + 367); // 2025-01-02
    calendar_add(&c, -1, 90);
    calendar_add(&c, 2, 90);
    calendar_add(&c, 0, 4);
    calendar_add(&c, 1, 4);
    assert(calendar_level(&c, 0) == 4 && calendar_level(&c, 1) == 4);
    calendar_add(&c, 1, 1);
    assert(calendar_level(&c, 0) == 2 && calendar_level(&c, 1) == 4);
}

static void fsrs_test(void)
{
    // Reference values from py-fsrs 6.3.4 with default parameters, fuzz disabled.
    const int dates[] = {0,0,3,6,42,42,42};
    const int ratings[] = {GOOD,GOOD,HARD,EASY,AGAIN,HARD,GOOD};
    const int delays[] = {600,172800,777600,2246400,600,900,172800};
    const double stability[] = {2.3065,2.3065,9.240245156,25.640106512,
                                2.335574607,2.335574607,2.335574607};
    const double difficulty[] = {2.118103970,2.111214236,4.748284762,2.978634628,
                                 7.677353317,8.443347266,8.430132288};
    Memory m = {0};
    for (int i = 0; i < 7; ++i) {
        int64_t now = day_start(20000 + dates[i]);
        m = schedule(m, ratings[i], now, 90);
        assert(fabs(m.stability - stability[i]) < 1e-8);
        assert(fabs(m.difficulty - difficulty[i]) < 1e-8);
        assert(m.due - now == delays[i]);
    }
    int64_t now = day_start(20100);
    assert(study_day(now - 1) == 20099 && study_day(now) == 20100);
    assert(schedule((Memory){0}, AGAIN, now, 90).due == now + 60);
    assert(schedule((Memory){0}, HARD, now, 90).due == now + 330);
    assert(schedule((Memory){0}, GOOD, now, 95).due == now + 600);
    assert(schedule((Memory){0}, EASY, now, 70).due == now + 77 * 86400);
    assert(schedule((Memory){0}, EASY, now, 80).due == now + 28 * 86400);
    assert(DEFAULT_RETENTION == 85);
    assert(schedule((Memory){0}, EASY, now, DEFAULT_RETENTION).due == now + 16 * 86400);
    assert(schedule((Memory){0}, EASY, now, 90).due == now + 8 * 86400);
    assert(schedule((Memory){0}, EASY, now, 95).due == now + 3 * 86400);
    assert(schedule((Memory){0}, EASY, now, 99).due == now + 86400);
}

static void sql(Store *s, const char *text)
{
    assert(sqlite3_exec(s->db, text, NULL, NULL, NULL) == SQLITE_OK);
}

static void pause_learning_test(Store *s)
{
    int64_t paused = day_start(21000) + 18 * 3600;
    for (int days = 0; days <= 2; ++days) {
        int64_t resumed = days ? day_start(21000 + days) + 3600 : paused + 60;
        sql(s, "INSERT INTO fixture_cards(deck,front,back,state,due) VALUES"
               "(1,'a','A',1,0),(2,'b','B',2,0),(2,'c','C',4,0)");
        sqlite3_stmt *q;
        assert(sqlite3_prepare_v2(s->db, "UPDATE card_state SET due=? WHERE state IN (1,2,4)",
                                  -1, &q, NULL) == SQLITE_OK);
        sqlite3_bind_int64(q, 1, paused + 600);
        assert(sqlite3_step(q) == SQLITE_DONE);
        sqlite3_finalize(q);
        Counts counts;
        assert(deck_counts(s, 1, paused, &counts) && counts.learning == 3);
        assert(set_pause(s, 1, 1, paused));
        assert(deck_counts(s, 1, paused, &counts) && counts.learning == 0);
        assert(set_pause(s, 1, 0, resumed));
        assert(deck_counts(s, 1, resumed, &counts) && counts.learning == 3);
        assert(deck_counts(s, 2, resumed, &counts) && counts.learning == 2);
        assert(sqlite3_prepare_v2(s->db, "SELECT due,state FROM card_state WHERE state IN (1,2,4)",
                                  -1, &q, NULL) == SQLITE_OK);
        int n = 0;
        while (sqlite3_step(q) == SQLITE_ROW) {
            assert(sqlite3_column_int64(q, 0) == (days ? resumed : paused) + 600);
            ++n;
        }
        assert(n == 3);
        sqlite3_finalize(q);
        sql(s, "DELETE FROM fixture_cards WHERE state IN (1,2,4)");
    }
}

static void pause_test(Store *s, int64_t now)
{
    // Mix overdue, due today and future reviews across a parent and its child.
    sql(s, "INSERT INTO fixture_cards(deck,front,back,state,due) VALUES(1,'a','A',3,20997*86400+14400);"
           "INSERT INTO fixture_cards(deck,front,back,state,due) VALUES(2,'b','B',3,20999*86400+14400);"
           "INSERT INTO fixture_cards(deck,front,back,state,due) VALUES(2,'c','C',3,21000*86400+14400);"
           "INSERT INTO fixture_cards(deck,front,back,state,due) VALUES(2,'d','D',3,21002*86400+14400)");
    Counts counts;
    assert(deck_counts(s, 1, now, &counts) && counts.due == 3);
    assert(set_pause(s, 1, 1, now));
    assert(deck_counts(s, 1, now, &counts) && counts.due == 0);
    assert(!set_pause(s, 2, 0, now));
    assert(set_pause(s, 1, 0, now + 60));
    assert(deck_counts(s, 1, now + 60, &counts) && counts.due == 3);
    assert(set_pause(s, 1, 1, now));
    // A deck paused by the previous release may still carry an overdue adjustment.
    sql(s, "UPDATE decks SET shift=4 WHERE owner=1");
    int64_t resumed = day_start(21003);
    assert(set_pause(s, 1, 0, resumed));
    assert(!set_pause(s, 1, 0, resumed));
    assert(deck_counts(s, 1, resumed, &counts) && counts.due == 3);
    assert(deck_counts(s, 2, resumed, &counts) && counts.due == 2);
    assert(deck_counts(s, 1, day_start(21005) - 1, &counts) && counts.due == 3);
    assert(deck_counts(s, 1, day_start(21005), &counts) && counts.due == 4);
    sqlite3_stmt *q;
    assert(sqlite3_prepare_v2(s->db, "SELECT due FROM card_state WHERE state=3 ORDER BY id",
                              -1, &q, NULL) == SQLITE_OK);
    int days[] = {21000, 21002, 21003, 21005};
    for (int i = 0; i < 4; ++i) {
        assert(sqlite3_step(q) == SQLITE_ROW);
        assert(sqlite3_column_int64(q, 0) == day_start(days[i]));
    }
    sqlite3_finalize(q);
    sql(s, "DELETE FROM fixture_cards WHERE state=3");
}

typedef struct {
    int begins, commits, aggregates, history;
} Trace;

static void trace_query(void *context, const char *sql)
{
    Trace *t = context;
    t->begins += !strcmp(sql, "BEGIN");
    t->commits += !strcmp(sql, "COMMIT");
    t->aggregates += strstr(sql, "count(*)") != NULL;
    t->history += strstr(sql, "FROM reviews") != NULL;
}

static void collect_counts(int deck, const Counts *counts, void *data)
{
    Counts *rows = data;
    assert(deck > 0 && deck <= 4 && !rows[deck].limit);
    rows[deck] = *counts;
}

static void summary_test(Store *s, int64_t now)
{
    // A -> B -> C, A -> D. D is paused after one introduction.
    sql(s, "DELETE FROM reviews;DELETE FROM fixture_cards;DELETE FROM deck_limits;"
           "INSERT INTO fixture_cards(deck,front,back,state) VALUES(3,'C','c',1);"
           "INSERT INTO fixture_cards(deck,front,back,state) VALUES(4,'D','d',2);"
           "INSERT INTO fixture_cards(deck,front,back,state) VALUES(2,'B','b',4);"
           "INSERT INTO fixture_cards(deck,front,back,state) VALUES(1,'A','a',3);"
           "INSERT INTO fixture_cards(deck,front,back,state) VALUES(3,'C','c',3);"
           "INSERT INTO fixture_cards(deck,front,back,state) VALUES(4,'D','d',3);"
           "INSERT INTO reviews(card,day,first) VALUES(1,21000,1);"
           "INSERT INTO reviews(card,day,first) VALUES(2,21000,1);"
           "INSERT INTO reviews(card,day,first) VALUES(3,21000,0);"
           "INSERT INTO reviews(card,day,first) VALUES(4,20999,1)");
    for (int i = 0; i < 8; ++i)
        sql(s, "INSERT INTO fixture_cards(deck,front,back) VALUES(3,'C','c')");
    assert(set_new_limit(s, 3, 12));
    assert(set_pause(s, 4, 1, now));
    for (int paused = 1; paused >= 0; --paused) {
        Counts rows[5] = {0};
        Trace t = {0};
        sqlite3_trace(s->db, trace_query, &t);
        int64_t expires;
        assert(all_deck_counts(s, now, collect_counts, rows, &expires));
        assert(expires == day_start(study_day(now) + 1));
        sqlite3_trace(s->db, NULL, NULL);
        assert(t.history == 1);
        assert(rows[1].fresh == 4 && rows[1].introduced == 2);
        assert(rows[1].learning == 3 - paused && rows[1].due == 3 - paused);
        assert(rows[2].fresh == 5 && rows[2].learning == 2 && rows[2].due == 1);
        assert(rows[3].fresh == 8 && rows[3].learning == 1 && rows[3].due == 1);
        assert(rows[4].introduced == 1 && rows[4].learning == 1 - paused);
        for (int id = 1; id <= 4; ++id) {
            Counts one;
            assert(deck_counts(s, id, now, &one));
            assert(one.fresh == rows[id].fresh && one.learning == rows[id].learning &&
                   one.due == rows[id].due && one.introduced == rows[id].introduced &&
                   one.limit == rows[id].limit);
        }
        if (paused)
            assert(set_pause(s, 4, 0, now));
    }
}

// Compare the study header with the independent, uncached deck-list query.
static Counts check_next(Store *s, Card *card, int64_t now, int expected, int recount)
{
    Counts actual, full;
    Trace trace = {0};
    sqlite3_trace(s->db, trace_query, &trace);
    int rc = next_card(s, 1, now, &actual, card->id, card);
    sqlite3_trace(s->db, NULL, NULL);
    assert(rc == !!expected && (!rc || card->id == expected));
    assert(trace.begins == 1 && trace.commits == 1 && sqlite3_get_autocommit(s->db));
    assert(!!trace.aggregates == recount);
    assert(deck_counts(s, 1, now, &full));
    assert(actual.fresh == full.fresh && actual.learning == full.learning &&
           actual.due == full.due && actual.limit == full.limit &&
           actual.introduced == full.introduced);
    return actual;
}

static void review_order_test(Store *s, Card *card, int64_t now)
{
    sql(s, "DELETE FROM reviews;DELETE FROM fixture_cards;"
           "INSERT INTO fixture_cards(id,deck,front,back,state,due) VALUES(1,3,'C','c',3,100);"
           "INSERT INTO fixture_cards(id,deck,front,back,state,due) VALUES(2,4,'D','d',3,100);"
           "INSERT INTO fixture_cards(id,deck,front,back,state,due) VALUES(3,3,'C','c',3,99);"
           "INSERT INTO fixture_cards(id,deck,front,back,state,due) VALUES(4,2,'B','b',3,101);"
           "INSERT INTO fixture_cards(id,deck,front,back,state,due) VALUES(5,1,'A','a',3,100)");
    assert(set_pause(s, 3, 1, now));
    assert(check_next(s, card, now, 2, 1).due == 3);
    assert(set_pause(s, 3, 0, now));
    assert(check_next(s, card, now, 3, 1).due == 5);
    assert(save_rating(s, card, GOOD, now, 90));
    assert(check_next(s, card, now, 1, 0).due == 4);
    assert(save_rating(s, card, GOOD, now, 90));
    assert(check_next(s, card, now, 2, 0).due == 3);
}

static void cache_test(Store *s, Card *c, int64_t now)
{
    // Interleaved siblings, with a tighter limit on the intermediate parent.
    sql(s, "DELETE FROM reviews;DELETE FROM fixture_cards");
    assert(set_new_limit(s, 1, 18) && set_new_limit(s, 2, 6));
    assert(set_new_limit(s, 3, 24) && set_new_limit(s, 4, 12));
    for (int i = 0; i < 15; ++i)
        sql(s, "INSERT INTO fixture_cards(deck,front,back) VALUES(3,'C','c');"
               "INSERT INTO fixture_cards(deck,front,back) VALUES(4,'D','d')");
    for (int i = 0; i < 18; ++i) {
        int id = i < 12 ? i + 1 : 2 * (i - 5);
        Counts n = check_next(s, c, now + i, id, i % NEW_BATCH == 0);
        assert(n.fresh == 18 - i && n.introduced == i);
        assert(save_rating(s, c, i ? EASY : GOOD, now + i, 90));
    }
    assert(check_next(s, c, now + 18, 1, 0).learning == 1);
    assert(save_rating(s, c, GOOD, now + 18, 90));
    check_next(s, c, now + 19, 0, 0);
    assert(!check_next(s, c, day_start(study_day(now) + 1), 13, 1).introduced);

    // A review becomes due while the user is looking at the previous card.
    sql(s, "DELETE FROM reviews;DELETE FROM fixture_cards;"
           "INSERT INTO fixture_cards(deck,front,back,state,due) VALUES(1,'new','a',0,0);"
           "INSERT INTO fixture_cards(deck,front,back,state,due,stability,difficulty) "
           "VALUES(2,'review','b',3,21000*86400+14400+130,1,5);"
           "INSERT INTO fixture_cards(deck,front,back,state,due,stability,difficulty) "
           "VALUES(3,'learn','c',1,21000*86400+14400+120+1220,1,5)");
    check_next(s, c, now, 1, 1);
    assert(save_rating(s, c, EASY, now + 10, 90));
    assert(check_next(s, c, now + 10, 2, 1).due == 1);
    assert(save_rating(s, c, AGAIN, now + 10, 90));
    assert(check_next(s, c, now + 19, 2, 0).learning == 1);
    assert(check_next(s, c, now + 20, 3, 1).learning == 2);
    assert(check_next(s, c, now + 19, 2, 1).learning == 1);
    assert(save_rating(s, c, HARD, now + 19, 90));
    check_next(s, c, now + 19, 2, 0);
    assert(save_rating(s, c, GOOD, now + 19, 90));
    check_next(s, c, now + 19, 0, 0);
    check_next(s, c, now + 20, 3, 1);

    // Failed saves and failed reads must not consume a card or keep a lock.
    sql(s, "CREATE TRIGGER full BEFORE INSERT ON reviews BEGIN SELECT RAISE(ABORT,'full'); END");
    assert(!save_rating(s, c, EASY, now + 20, 90));
    assert(sqlite3_get_autocommit(s->db));
    sql(s, "DROP TRIGGER full");
    check_next(s, c, now + 20, 3, 1);
    sql(s, "UPDATE cards SET front=zeroblob(65536) WHERE id=3");
    Counts n;
    assert(next_card(s, 1, now + 20, &n, 0, c) == -1);
    assert(sqlite3_get_autocommit(s->db));
    sql(s, "UPDATE cards SET front='ok' WHERE id=3");
    check_next(s, c, now + 20, 3, 1);
}

static void shuffle_test(Store *s, Card *card, int64_t now)
{
    // 18 new IDs, beyond a single ordered batch. B limits C to the first
    // six odd IDs, and D supplies the first twelve even IDs.
    sql(s, "DELETE FROM reviews;DELETE FROM fixture_cards;DELETE FROM daily;");
    assert(set_new_limit(s, 1, 18) && set_new_limit(s, 2, 6));
    assert(set_new_limit(s, 3, 24) && set_new_limit(s, 4, 12));
    for (int i = 0; i < 15; ++i)
        sql(s, "INSERT INTO fixture_cards(deck,front,back) VALUES(3,'C','c');"
               "INSERT INTO fixture_cards(deck,front,back) VALUES(4,'D','d')");
    sql(s, "INSERT INTO fixture_cards(deck,front,back,state,stability,difficulty,due) VALUES"
           "(1,'due','a',3,1,5,0),(2,'learn','a',2,1,5,0),"
           "(3,'ahead','a',4,1,5,21000*86400+14400+120+1200),"
           "(1,'later','a',1,1,5,21000*86400+14400+120+1201),"
           "(4,'future','a',3,1,5,21000*86400+14400+120+1);"
           "UPDATE card_state SET due=100 WHERE id=1");
    assert(set_shuffle(s, 1, 1));
    Counts n, full;
    int seen[36] = {0}, previous = 0;
    s->shuffle_seed = 0x12345678;
    for (int i = 0; i < 21; ++i) {
        Trace trace = {0};
        sqlite3_trace(s->db, trace_query, &trace);
        assert(next_card(s, 1, now, &n, previous, card) == 1);
        sqlite3_trace(s->db, NULL, NULL);
        assert(trace.begins == 1 && trace.commits == 1 && trace.history == !i);
        assert(n.fresh + n.learning + n.due == 21 - i);
        assert(deck_counts(s, 1, now, &full));
        assert(n.fresh == full.fresh && n.learning == full.learning && n.due == full.due);
        int id = card->id;
        assert(id > 0 && id <= 33 && !seen[id]);
        seen[id] = i + 1;
        assert(save_rating(s, card, EASY, now, 90));
        previous = id;
    }
    for (int i = 1; i <= 30; ++i)
        assert(!!seen[i] == (i <= 12 || (i <= 24 && i % 2 == 0)));
    assert(seen[31] && seen[32] && seen[33]);
    assert(seen[33] < 21 && seen[1] != 1);
    assert(!next_card(s, 1, now, &n, previous, card));
    assert(n.introduced == 18);
    assert(next_card(s, 1, now + 1, &n, 0, card) == 1);
    assert(n.due == 1 && n.learning == 1 && (card->id == 34 || card->id == 35));

    // Existing future reviews and paused branches stay out. A failed
    // transaction must not lose the drawn card or count its introduction.
    sql(s, "DELETE FROM reviews;DELETE FROM fixture_cards;"
           "INSERT INTO fixture_cards(deck,front,back) VALUES(3,'a','A'),(3,'b','B'),(4,'c','C')");
    assert(set_pause(s, 4, 1, now));
    sql(s, "CREATE TRIGGER full BEFORE INSERT ON reviews BEGIN SELECT RAISE(ABORT,'full'); END");
    assert(next_card(s, 1, now, &n, 0, card) == 1 && n.fresh == 2);
    int first = card->id;
    assert(first <= 2 && !save_rating(s, card, GOOD, now, 90));
    assert(s->queue.counts.fresh == 2 && !s->queue.counts.introduced);
    sql(s, "DROP TRIGGER full");
    assert(save_rating(s, card, GOOD, now, 90));
    assert(next_card(s, 1, now, &n, first, card) == 1 && card->id == 3 - first);
    assert(n.fresh == 1 && n.learning == 1);
    assert(save_rating(s, card, EASY, now, 90));
    assert(next_card(s, 1, now, &n, card->id, card) == 1 && card->id == first);
    assert(save_rating(s, card, AGAIN, now, 90));
    assert(next_card(s, 1, now, &n, first, card) == 1 && card->id == first);
    assert(save_rating(s, card, EASY, now, 90));
    assert(!next_card(s, 1, now, &n, first, card));
    assert(set_pause(s, 4, 0, now));

    // The parent's shuffle stops at 04:00. A child studied directly
    // retains its standard 20-minute window until independently enabled.
    int64_t last = day_start(study_day(now) + 1) - 1;
    sql(s, "DELETE FROM reviews;DELETE FROM fixture_cards;"
           "INSERT INTO fixture_cards(deck,front,back,state,due) VALUES"
           "(3,'tomorrow','a',1,21001*86400+14400),(3,'today','a',0,0)");
    assert(next_card(s, 1, last, &n, 0, card) == 1 && card->id == 2 && !n.learning);
    assert(save_rating(s, card, GOOD, last, 90));
    assert(!next_card(s, 1, last, &n, 2, card));
    assert(deck_counts(s, 3, last, &n) && n.learning == 2);
    assert(set_shuffle(s, 3, 1));
    assert(deck_counts(s, 3, last, &n) && !n.learning);
    assert(next_card(s, 1, last + 1, &n, 0, card) == 1 && n.learning == 2);
    assert(set_shuffle(s, 1, 0));
    assert(next_card(s, 1, last, &n, 0, card) == 1 && !s->queue.shuffled);
    assert(next_card(s, 3, last, &n, 0, card) == 0 && s->queue.shuffled);

    // Large backlogs use indexed rank lookup instead of growing the ID pool.
    sql(s, "DELETE FROM fixture_cards;DELETE FROM reviews;"
           "INSERT INTO fixture_cards(deck,front,back,state,stability,difficulty) VALUES(3,'r','R',3,1,5)");
    for (int i = 0; i < 14; ++i)
        sql(s, "INSERT INTO fixture_cards(deck,front,back,state,stability,difficulty) "
               "SELECT deck,front,back,state,stability,difficulty FROM fixture_cards");
    sql(s, "INSERT INTO fixture_cards(deck,front,back) VALUES(3,'n','N')");
    s->shuffle_seed = 16914; // First draw selects the only new card.
    assert(next_card(s, 3, now, &n, 0, card) == 1 && n.due == 16384);
    assert(s->queue.uncached_due && card->memory.state == NEW_CARD);
    assert(save_rating(s, card, GOOD, now, 90));
    assert(next_card(s, 3, now, &n, card->id, card) == 1 && card->memory.state == REVIEW);
    assert(n.fresh == 0 && n.learning == 1 && n.due == 16384);
    assert(save_rating(s, card, EASY, now, 90));
    assert(next_card(s, 3, now, &n, card->id, card) == 1 && n.due == 16383);
}

// Import order groups the ten cards of each subject together, as in Science2026.
static void parent_shuffle_test(Store *s, Card *card, int64_t now)
{
    sql(s, "DELETE FROM reviews;DELETE FROM fixture_cards;DELETE FROM daily;"
           "DELETE FROM deck_limits;DELETE FROM deck_shuffle");
    for (int i = 0; i < 7; ++i) {
        char query[256];
        int deck = i + 5;
        snprintf(query, sizeof(query),
                 "INSERT INTO decks(id,name) VALUES(%d,'A::%d');"
                 "INSERT INTO tree VALUES(1,%d),(%d,%d);", deck, deck, deck, deck, deck);
        sql(s, query);
        snprintf(query, sizeof(query),
                 "INSERT INTO fixture_cards(deck,front,back) VALUES(%d,'Q','A')", deck);
        for (int j = 0; j < 10; ++j)
            sql(s, query);
    }
    assert(set_new_limit(s, 11, 0));
    Counts n;
    assert(next_card(s, 1, now, &n, 0, card) == 1 && card->id == 1);
    assert(set_shuffle(s, 1, 1));
    s->shuffle_seed = 0x12345678;
    int seen = 0;
    for (int i = 0; i < 6; ++i) {
        assert(next_card(s, 1, now, &n, 0, card) == 1);
        assert(n.fresh == 6 - i && n.introduced == i);
        int branch = (card->id - 1) / 10;
        assert(branch < 6 && !(seen & (1 << branch)));
        seen |= 1 << branch;
        assert(save_rating(s, card, EASY, now, 85));
        // Rebuild between answers as when leaving study and returning.
        if (i == 2)
            assert(set_new_limit(s, 1, 6));
    }
    assert(seen == 63 && !next_card(s, 1, now, &n, 0, card));

    // A seventh eligible branch competes for six slots. Every selection
    // must have distinct branches, and the last branch must have a chance.
    sql(s, "DELETE FROM reviews;UPDATE card_state SET state=0,due=0");
    assert(set_new_limit(s, 11, 6));
    int coverage = 0;
    for (int day = 1; day <= 8; ++day) {
        now += 86400;
        assert(next_card(s, 1, now, &n, 0, card) == 1 && n.fresh == 6);
        seen = 0;
        for (int j = 0; j < 6; ++j) {
            int branch = (s->queue.mixed_ids[j] - 1) / 10;
            assert(branch < 7 && !(seen & (1 << branch)));
            seen |= 1 << branch;
        }
        coverage |= seen;
    }
    assert(coverage == 127);

    // Parent cards form their own group. A nested branch and a sibling
    // split the other slots, while a paused child contributes none.
    sql(s, "DELETE FROM fixture_cards");
    for (int deck = 1; deck <= 5; ++deck) {
        if (deck == 2)
            continue;
        char query[128];
        snprintf(query, sizeof(query),
                 "INSERT INTO fixture_cards(deck,front,back) VALUES(%d,'Q','A')", deck);
        for (int j = 0; j < 6; ++j)
            sql(s, query);
    }
    assert(set_pause(s, 5, 1, now));
    int groups[3] = {0};
    for (int i = 0; i < 6; ++i) {
        assert(next_card(s, 1, now, &n, 0, card) == 1);
        assert(card->id >= 1 && card->id <= 18);
        ++groups[(card->id - 1) / 6];
        assert(save_rating(s, card, EASY, now, 85));
    }
    assert(groups[0] == 2 && groups[1] == 2 && groups[2] == 2);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    calendar_test();
    fsrs_test();
    Calendar leap = calendar_for(19723); // 2024-01-01
    assert(leap.year == 2024 && leap.days == 366 && leap.today == 0);
    assert(calendar_for(19723 + 365).today == 365);
    Calendar january = calendar_for(19723 + 366);
    assert(january.year == 2025 && january.days == 365 && january.today == 0);
    assert(calendar_for(20801).today == 347); // 2026-12-14
    Store s = {0};
    static Card c;
    assert(sqlite3_open(argv[1], &s.db) == SQLITE_OK);
    FILE *f = fopen("tools/schema.sql", "r");
    char schema[8192] = {0};
    assert(f && fread(schema, 1, sizeof(schema)-1, f) > 0);
    fclose(f);
    sql(&s, schema);
    // The tests create and remove whole cards, including multi-row fixtures.
    sql(&s, "CREATE VIEW fixture_cards AS SELECT * FROM cards JOIN card_state USING(id);"
            "CREATE TRIGGER add_card INSTEAD OF INSERT ON fixture_cards BEGIN "
            "INSERT INTO cards(id,front,back,question_audio,answer_audio) "
            "VALUES(new.id,new.front,new.back,new.question_audio,new.answer_audio);"
            "INSERT INTO card_state(id,deck,state,stability,difficulty,due) "
            "VALUES(last_insert_rowid(),new.deck,coalesce(new.state,0),coalesce(new.stability,0),"
            "coalesce(new.difficulty,0),coalesce(new.due,0)); END;"
            "CREATE TRIGGER remove_card INSTEAD OF DELETE ON fixture_cards BEGIN "
            "DELETE FROM card_state WHERE id=old.id; DELETE FROM cards WHERE id=old.id; END");
    sql(&s, "INSERT INTO package VALUES('0123456789abcdef0123456789abcdef');"
            "INSERT INTO decks(id,name) VALUES(1,'A');"
            "INSERT INTO decks(id,name) VALUES(2,'A::B');"
            "INSERT INTO tree VALUES(1,1);INSERT INTO tree VALUES(1,2);INSERT INTO tree VALUES(2,2);"
            "INSERT INTO fixture_cards(deck,front,back,question_audio) VALUES(2,'表','裏',3);"
            "INSERT INTO fixture_cards(deck,front,back) VALUES(2,'Q','A')");
    store_close(&s);
    assert(store_open(&s, argv[1]));
    int64_t now = day_start(21000) + 120;
    pause_test(&s, now);
    pause_learning_test(&s);
    Counts counts;
    assert(set_new_limit(&s, 1, 0));
    assert(!next_card(&s, 1, now, &counts, 0, &c));
    assert(set_new_limit(&s, 1, DEFAULT_NEW));
    assert(next_card(&s, 1, now, &counts, 0, &c) == 1 && c.id == 1);
    assert(!strcmp(c.face[0], "表") && c.audio[1] == 3);
    sql(&s, "CREATE TRIGGER fail BEFORE INSERT ON reviews BEGIN SELECT RAISE(ABORT,'full'); END");
    assert(!save_rating(&s, &c, AGAIN, now, 90) && still_current(&s, &c));
    sql(&s, "DROP TRIGGER fail");
    assert(save_rating(&s, &c, AGAIN, now, 90));
    assert(!save_rating(&s, &c, AGAIN, now, 90));
    store_close(&s);
    assert(store_open(&s, argv[1]));
    assert(!still_current(&s, &c));
    assert(deck_counts(&s, 1, now, &counts));
    assert(counts.fresh == 1 && counts.learning == 1 && counts.due == 0);
    assert(next_card(&s, 1, now + 59, &counts, 0, &c) == 1 && c.id == 2);
    assert(set_new_limit(&s, 1, 0));
    assert(next_card(&s, 1, now + 59, &counts, 0, &c) == 1 && c.id == 1);
    assert(c.memory.due == now + 60);
    assert(next_card(&s, 1, now + 60, &counts, 0, &c) == 1 && c.id == 1);
    assert(set_new_limit(&s, 1, DEFAULT_NEW));
    assert(save_rating(&s, &c, EASY, now + 60, 90));
    Calendar cal = calendar_for(21000);
    assert(history(&s, &cal));
    assert(cal.totals[cal.today] == 2);
    assert(deck_counts(&s, 1, now, &counts) && counts.introduced == 1);
    assert(deck_counts(&s, 2, now, &counts) && counts.introduced == 1);
    assert(deck_counts(&s, 2, now + 86400, &counts) && !counts.introduced);
    cal = calendar_for(21001);
    assert(history(&s, &cal));
    assert(cal.totals[cal.today - 1] == 2 && cal.totals[cal.today] == 0);
    assert(set_pause(&s, 1, 1, now));
    assert(!set_pause(&s, 2, 1, now));
    assert(deck_counts(&s, 1, now, &counts));
    assert(!counts.fresh && !counts.learning && !counts.due);
    assert(!next_card(&s, 2, now + 864000, &counts, 0, &c));
    assert(set_pause(&s, 1, 0, now + 3 * 86400));
    assert(next_card(&s, 2, now + 3 * 86400, &counts, 0, &c) == 1 && c.id == 2);
    assert(!save_rating(&s, &c, EASY, now, 100));
    assert(save_rating(&s, &c, EASY, now, 95));
    assert(next_card(&s, 2, now + 3 * 86400, &counts, 0, &c) == 1);
    assert(deck_counts(&s, 1, now + 3 * 86400, &counts));
    assert(!counts.fresh && !counts.learning && counts.due == 1);
    assert(set_new_limit(&s, 1, 0));
    assert(deck_counts(&s, 1, now + 3 * 86400, &counts) && counts.due == 1);
    assert(next_card(&s, 1, now + 3 * 86400, &counts, 0, &c) == 1 && c.memory.state == REVIEW);
    assert(set_new_limit(&s, 1, DEFAULT_NEW));
    sql(&s, "DELETE FROM fixture_cards;INSERT INTO fixture_cards(deck,front,back) VALUES(2,'one','a')");
    // A lone card repeats after Again, Hard and the first Good, even at the new limit.
    assert(next_card(&s, 1, now, &counts, 0, &c) == 1);
    assert(set_new_limit(&s, 1, 0));
    for (int rating = AGAIN; rating <= GOOD; ++rating) {
        assert(save_rating(&s, &c, rating, now, 90));
        assert(next_card(&s, 1, now, &counts, c.id, &c) == 1);
        assert(c.memory.state == (rating == GOOD ? LEARN_TWO : LEARN_ONE));
    }
    assert(save_rating(&s, &c, GOOD, now, 90));
    assert(next_card(&s, 1, now, &counts, 0, &c) == 0);
    assert(set_new_limit(&s, 1, DEFAULT_NEW));
    sql(&s, "INSERT INTO fixture_cards(deck,front,back) VALUES(2,'two','b')");
    assert(next_card(&s, 1, now, &counts, 0, &c) == 1 && c.id == 2);
    assert(save_rating(&s, &c, EASY, now, 90));
    assert(next_card(&s, 1, now, &counts, 0, &c) == 0);
    sql(&s, "UPDATE card_state SET due=1001 WHERE id=1; UPDATE card_state SET state=4,due=2201 WHERE id=2");
    assert(next_card(&s, 1, 1000, &counts, 0, &c) == 0); // no early review or distant relearning
    assert(next_card(&s, 1, 1001, &counts, 0, &c) == 1 && c.id == 1);
    sql(&s, "UPDATE card_state SET state=1,due=1200 WHERE id=1");
    assert(next_card(&s, 1, 1001, &counts, 1, &c) == 1 && c.id == 2);
    assert(next_card(&s, 1, 1001, &counts, 2, &c) == 1 && c.id == 1);
    assert(!set_new_limit(&s, 1, -6) && !set_new_limit(&s, 1, 1002));
    assert(!set_new_limit(&s, 1, 7) && !set_new_limit(&s, 77, 6));
    assert(set_new_limit(&s, 1, 996));
    assert(set_new_limit(&s, 2, 0));
    sql(&s, "DELETE FROM fixture_cards;DELETE FROM reviews;"
            "INSERT INTO decks(id,name) VALUES(3,'A::B::C');"
            "INSERT INTO decks(id,name) VALUES(4,'A::D');"
            "INSERT INTO tree VALUES(1,3);INSERT INTO tree VALUES(2,3);"
            "INSERT INTO tree VALUES(3,3);INSERT INTO tree VALUES(1,4);INSERT INTO tree VALUES(4,4)");
    for (int i = 0; i < 12; ++i)
        sql(&s, "INSERT INTO fixture_cards(deck,front,back) VALUES(3,'C','c');"
                "INSERT INTO fixture_cards(deck,front,back) VALUES(4,'D','d')");
    store_close(&s);
    assert(store_open(&s, argv[1]));
    assert(deck_counts(&s, 1, now, &counts) && counts.limit == 996 && counts.fresh == 6);
    assert(deck_counts(&s, 2, now, &counts) && !counts.limit && !counts.fresh);
    assert(deck_counts(&s, 3, now, &counts) && counts.limit == 6 && counts.fresh == 6);
    for (int i = 0; i < 6; ++i) {
        assert(next_card(&s, 1, now, &counts, 0, &c) == 1 && !strcmp(c.face[0], "D"));
        assert(save_rating(&s, &c, EASY, now, 90));
    }
    assert(!next_card(&s, 1, now, &counts, 0, &c));
    assert(set_new_limit(&s, 2, 6));
    assert(deck_counts(&s, 1, now, &counts) && counts.fresh == 6 && counts.introduced == 6);
    assert(next_card(&s, 1, now, &counts, 0, &c) == 1 && !strcmp(c.face[0], "C"));
    assert(set_new_limit(&s, 1, 6));
    assert(!next_card(&s, 1, now, &counts, 0, &c));
    assert(next_card(&s, 2, now, &counts, 0, &c) == 1);
    assert(deck_counts(&s, 4, now + 86400, &counts) && counts.fresh == 6);
    review_order_test(&s, &c, now);
    cache_test(&s, &c, now);
    summary_test(&s, now);
    shuffle_test(&s, &c, now);
    parent_shuffle_test(&s, &c, now);
    sql(&s, "PRAGMA user_version=3");
    store_close(&s);
    assert(store_open(&s, argv[1]));
    sql(&s, "PRAGMA user_version=4");
    store_close(&s);
    assert(!store_open(&s, argv[1]));
    assert(strstr(s.error, "version 4"));
    return 0;
}
