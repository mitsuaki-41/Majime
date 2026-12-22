#include "storage.h"
#include "store.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int fail_sync;
static unsigned ticks, clock_reads, delayed_read;

unsigned sceKernelGetSystemTimeLow(void)
{
    if (++clock_reads == delayed_read)
        ticks += 120000;
    return ++ticks;
}

int sceIoSync(const char *device, unsigned flags)
{
    assert(!strcmp(device, "ms0:") && !flags);
    ticks += 500000; // Model a slow device without making the test wait.
    return fail_sync ? -1 : 0;
}

static void sql(Store *s, const char *text)
{
    assert(sqlite3_exec(s->db, text, NULL, NULL, NULL) == SQLITE_OK);
}

static int scalar(Store *s, const char *text)
{
    sqlite3_stmt *q;
    assert(sqlite3_prepare_v2(s->db, text, -1, &q, NULL) == SQLITE_OK);
    assert(sqlite3_step(q) == SQLITE_ROW);
    int value = sqlite3_column_int(q, 0);
    assert(sqlite3_finalize(q) == SQLITE_OK);
    return value;
}

static void test_migration(const char *path, const char *schema)
{
    Store s = {0};
    char legacy[1024];
    snprintf(legacy, sizeof(legacy), "%s.legacy", path);
    assert(sqlite3_open(legacy, &s.db) == SQLITE_OK);
    sql(&s, schema);
    sql(&s, "PRAGMA user_version=1; DROP TABLE card_state; DROP TABLE cards;"
            "CREATE TABLE cards(id INTEGER PRIMARY KEY, deck INTEGER NOT NULL,"
            "front TEXT,back TEXT,question_audio INTEGER,answer_audio INTEGER,"
            "state INTEGER,stability REAL,difficulty REAL,last INTEGER,due INTEGER);"
            "CREATE INDEX queue ON cards(deck,state,due,id);"
            "INSERT INTO package VALUES('0123456789abcdef0123456789abcdef');"
            "INSERT INTO decks(id,name) VALUES(2,'D'); INSERT INTO tree VALUES(2,2);"
            "INSERT INTO cards VALUES(42,2,'q','a',8,9,1,1.25,4.5,20000,20060);"
            "INSERT INTO reviews(card,day,answered,first) VALUES(42,0,20000,1);"
            "INSERT INTO daily VALUES(0,1,1);"
            "CREATE TRIGGER immutable BEFORE UPDATE ON cards BEGIN SELECT RAISE(ABORT,'body'); END;");
    store_close(&s);

    // A missing revision column fails the copy after replacing the index.
    assert(!store_open(&s, legacy) && strstr(s.error, "revision"));
    assert(sqlite3_open(legacy, &s.db) == SQLITE_OK);
    assert(scalar(&s, "PRAGMA user_version") == 1);
    assert(scalar(&s, "SELECT count(*) FROM sqlite_master WHERE name='queue' AND tbl_name='cards'") == 1);
    assert(!scalar(&s, "SELECT count(*) FROM sqlite_master WHERE name='card_state'"));
    sql(&s, "ALTER TABLE cards ADD COLUMN revision INTEGER DEFAULT 7");
    store_close(&s);

    assert(store_open(&s, legacy) && !strcmp(s.uuid, "0123456789abcdef0123456789abcdef"));
    assert(scalar(&s, "PRAGMA user_version") == 2);
    assert(scalar(&s, "SELECT count(*) FROM sqlite_master WHERE name='queue' AND tbl_name='card_state'") == 1);
    static Card card;
    Counts counts;
    assert(next_card(&s, 2, 20061, &counts, 0, &card) == 1);
    assert(card.id == 42 && card.revision == 7 && card.memory.state == LEARN_ONE);
    assert(card.memory.stability == 1.25 && card.memory.difficulty == 4.5);
    assert(card.memory.last == 20000 && card.memory.due == 20060);
    assert(!strcmp(card.face[0], "q") && !strcmp(card.face[1], "a"));
    assert(card.audio[0] == 8 && card.audio[1] == 9);
    assert(save_rating(&s, &card, GOOD, 20061, DEFAULT_RETENTION));
    store_close(&s);
    assert(store_open(&s, legacy));
    assert(scalar(&s, "SELECT revision FROM card_state WHERE id=42") == 8);
    assert(scalar(&s, "SELECT revision FROM cards WHERE id=42") == 7);
    assert(scalar(&s, "SELECT count(*) FROM reviews WHERE card=42") == 2);
    assert(scalar(&s, "SELECT total FROM daily WHERE day=0") == 2);
    store_close(&s);
}

static void write_log(const char *path, unsigned char *data, size_t size)
{
    FILE *file = fopen(path, "wb");
    assert(file && fwrite(data, 1, size, file) == size && !fclose(file));
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    Store s = {0};
    FILE *file = fopen("tools/schema.sql", "r");
    char schema[8192] = {0};
    assert(file && fread(schema, 1, sizeof(schema) - 1, file) > 0);
    fclose(file);
    assert(sqlite3_open(argv[1], &s.db) == SQLITE_OK);
    sql(&s, schema);
    sql(&s, "INSERT INTO package VALUES(hex(randomblob(16)));"
            "INSERT INTO decks(id,name) VALUES(1,'D');INSERT INTO tree VALUES(1,1);"
            "INSERT INTO cards(front,back) VALUES('a','A'),('b','B'),('c','C');"
            "INSERT INTO card_state(id,deck) VALUES(1,1),(2,1),(3,1);"
            "CREATE TRIGGER immutable BEFORE UPDATE ON cards BEGIN SELECT RAISE(ABORT,'body'); END;");
    store_close(&s);
    assert(storage_init());
    test_migration(argv[1], schema);
    int64_t now = day_start(21000) + 60;
    static Card card;
    Counts counts;
    char path[1024];
    snprintf(path, sizeof(path), "%s-answers", argv[1]);
    assert(store_open(&s, argv[1]));
    assert(!s.answers.file && access(path, F_OK) != 0);
    assert(next_card(&s, 1, now, &counts, 0, &card) == 1);
    // An ungraded exit leaves neither a review nor an answer file.
    assert(store_begin_study(&s) && s.answers.file && !s.answers.size);
    file = fopen(path, "rb");
    assert(file && fgetc(file) == 'M' && fgetc(file) == EOF && !fclose(file));
    assert(store_close(&s) && access(path, F_OK) != 0);
    assert(store_open(&s, argv[1]) && !scalar(&s, "SELECT count(*) FROM reviews"));

    // A failed prefix sync must stop study and leave no phantom answer on recovery.
    fail_sync = 1;
    assert(!store_begin_study(&s) && s.answers.failed);
    assert(!save_rating(&s, &card, EASY, now, 90));
    fail_sync = 0;
    assert(!store_close(&s));
    assert(store_open(&s, argv[1]) && access(path, F_OK) != 0);
    assert(!scalar(&s, "SELECT count(*) FROM reviews"));
    assert(store_close(&s));

    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
        assert(store_open(&s, argv[1]) && store_begin_study(&s));
        assert(scalar(&s, "PRAGMA synchronous") == 2);
        for (int i = 1; i <= 2; ++i) {
            assert(next_card(&s, 1, now, &counts, 0, &card) == 1 && card.id == i);
            if (i == 2) {
                storage_begin_stats();
                delayed_read = clock_reads + 2; // End of the first native write.
            }
            assert(save_rating(&s, &card, EASY, now, 90));
            if (i == 1) {
                assert(!clock_reads && ticks >= 500000); // Sync still runs without timing.
            } else {
                StorageStats io = storage_end_stats();
                assert(io.syncs == 1 && io.sync_us == 500001);
                assert(io.writes == 1 && io.write_us == 120001);
                assert(io.peak_us == io.write_us && !strcmp(io.peak_file, "Answer"));
                assert(io.peak_bytes == 64 && io.peak_offset == 64);
            }
        }
        _exit(0); // Power loss before the SQLite commit.
    }
    int status;
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status));
    unsigned char saved[2 * ANSWER_BYTES];
    file = fopen(path, "rb");
    assert(file && fread(saved, 1, sizeof(saved), file) == sizeof(saved));
    assert(fgetc(file) == EOF && !fclose(file));
    assert(sqlite3_open(argv[1], &s.db) == SQLITE_OK);
    assert(!scalar(&s, "SELECT count(*) FROM reviews"));
    store_close(&s);

    // A bad complete record must roll back the prefix and leave the log intact.
    saved[ANSWER_BYTES + 44] ^= 1;
    write_log(path, saved, sizeof(saved));
    assert(!store_open(&s, argv[1]) && strstr(s.error, "recover"));
    assert(!access(path, F_OK));
    assert(sqlite3_open(argv[1], &s.db) == SQLITE_OK);
    assert(!scalar(&s, "SELECT count(*) FROM reviews"));
    sql(&s, "CREATE TABLE original AS SELECT * FROM package;"
            "UPDATE package SET uuid=hex(randomblob(16))");
    store_close(&s);
    saved[ANSWER_BYTES + 44] ^= 1;
    write_log(path, saved, sizeof(saved));
    assert(!store_open(&s, argv[1]) && !access(path, F_OK));
    assert(sqlite3_open(argv[1], &s.db) == SQLITE_OK);
    sql(&s, "UPDATE package SET uuid=(SELECT uuid FROM original); DROP TABLE original");
    store_close(&s);

    // The final incomplete record was never acknowledged.
    file = fopen(path, "ab");
    assert(file && fwrite(saved, 1, 17, file) == 17 && !fclose(file));
    assert(store_open(&s, argv[1]) && access(path, F_OK) != 0);
    assert(scalar(&s, "SELECT count(*) FROM reviews") == 2);
    assert(scalar(&s, "SELECT sum(revision) FROM card_state") == 2);
    assert(scalar(&s, "SELECT introduced FROM daily") == 2);
    assert(store_close(&s));
    // Power lost after COMMIT but before unlink. Never apply those rows twice.
    write_log(path, saved, sizeof(saved));
    assert(store_open(&s, argv[1]));
    assert(scalar(&s, "SELECT count(*) FROM reviews") == 2);
    assert(scalar(&s, "SELECT total FROM daily") == 2);
    // A transaction larger than the write buffer must survive a checkpoint.
    sql(&s, "INSERT INTO media(kind,data) VALUES('test',randomblob(200000))");
    assert(sqlite3_wal_checkpoint(s.db, NULL) == SQLITE_OK);
    assert(scalar(&s, "SELECT length(data) FROM media") == 200000);
    assert(next_card(&s, 1, now, &counts, 0, &card) == 1 && card.id == 3);
    assert(store_begin_study(&s));
    fail_sync = 1;
    assert(!save_rating(&s, &card, EASY, now, 90));
    assert(sqlite3_get_autocommit(s.db));
    fail_sync = 0;
    assert(!save_rating(&s, &card, EASY, now, 90)); // No appends after uncertain sync.
    assert(!store_close(&s) && !access(path, F_OK));
    assert(store_open(&s, argv[1]) && access(path, F_OK) != 0);
    assert(scalar(&s, "SELECT count(*) FROM reviews") == 3);
    sqlite3_stmt *check;
    assert(sqlite3_prepare_v2(s.db, "PRAGMA integrity_check", -1, &check, NULL) == SQLITE_OK);
    assert(sqlite3_step(check) == SQLITE_ROW && !strcmp((const char *)sqlite3_column_text(check, 0), "ok"));
    sqlite3_finalize(check);
    assert(scalar(&s, "SELECT count(*) FROM reviews") == scalar(&s, "SELECT total FROM daily"));
    store_close(&s);

    // A failed batch commit must retain the synced answers.
    int64_t later = now + 100 * 86400;
    assert(store_open(&s, argv[1]) && store_begin_study(&s));
    assert(next_card(&s, 1, later, &counts, 0, &card) == 1);
    Memory expected = schedule(card.memory, HARD, later, 82);
    assert(save_rating(&s, &card, HARD, later, 82));
    assert(!still_current(&s, &card));
    assert(deck_counts(&s, 1, later, &counts));
    fail_sync = 1;
    assert(!store_close(&s) && !access(path, F_OK));
    fail_sync = 0;
    assert(store_open(&s, argv[1]));
    assert(scalar(&s, "SELECT count(*) FROM reviews") == 4);
    assert(scalar(&s, "SELECT due FROM reviews WHERE id=4") == expected.due);
    assert(store_close(&s));

    // Repeat the same cards across day boundaries, then terminate without
    // committing. Each rating must have only one 64-byte write and one sync.
    child = fork();
    assert(child >= 0);
    if (!child) {
        assert(store_open(&s, argv[1]));
        storage_begin_stats();
        assert(store_begin_study(&s));
        StorageStats prep = storage_end_stats();
        assert(prep.writes == 1 && prep.syncs == 1 && prep.peak_bytes == 1);
        assert(!strcmp(prep.peak_file, "Answer") && prep.peak_offset == 0);
        for (int i = 0; i < 400; ++i) {
            int64_t answered = later + 100 * 86400 + i * 600;
            assert(next_card(&s, 1, answered, &counts, 0, &card) == 1);
            storage_begin_stats();
            assert(save_rating(&s, &card, AGAIN, answered, 90));
            StorageStats io = storage_end_stats();
            assert(io.writes == 1 && !io.db_writes && io.syncs == 1);
            assert(!strcmp(io.peak_file, "Answer") && io.peak_bytes == 64);
            assert(io.peak_offset == 64u * i);
        }
        assert(scalar(&s, "SELECT count(*) FROM reviews") == 404);
        assert(!sqlite3_get_autocommit(s.db));
        _exit(0);
    }
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status));
    file = fopen(path, "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    assert(ftell(file) == 400 * 64 && !fclose(file));
    assert(store_open(&s, argv[1]) && access(path, F_OK) != 0);
    assert(scalar(&s, "SELECT count(*) FROM reviews") == 404);
    assert(scalar(&s, "SELECT sum(total) FROM daily") == 404);
    assert(scalar(&s, "SELECT sum(revision) FROM card_state") == 404);
    assert(store_begin_study(&s));
    assert(next_card(&s, 1, later + 110 * 86400, &counts, 0, &card) == 1);
    assert(save_rating(&s, &card, GOOD, later + 110 * 86400, 85));
    storage_begin_stats();
    assert(store_close(&s) && access(path, F_OK) != 0);
    assert(storage_end_stats().db_writes > 0);
    unsigned reads = clock_reads;
    assert(store_open(&s, argv[1]));
    assert(scalar(&s, "SELECT count(*) FROM reviews") == 405);
    assert(store_close(&s));
    assert(clock_reads == reads);
    return 0;
}
