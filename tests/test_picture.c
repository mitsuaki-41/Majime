#include "picture.h"
#include <assert.h>
#include <string.h>
#include <zlib.h>

static unsigned char pixels[PICTURE_BYTES], texture[PICTURE_BYTES];
static unsigned char encoded[PICTURE_BYTES * 6];

static void put32(unsigned char *dst, unsigned n)
{
    for (int i = 0; i < 4; ++i)
        dst[i] = n >> (8 * i);
}

static unsigned ticks;
static unsigned clock_us(void)
{
    return ticks += 123;
}

static void add_animation(sqlite3 *db, int id, unsigned plays, int noisy, int indexed)
{
    memcpy(encoded, indexed ? "MJG2" : "MJG1", 4);
    int frame_bytes = indexed ? INDEXED_BYTES : PICTURE_BYTES;
    put32(encoded + 4, 5);
    put32(encoded + 8, plays);
    unsigned offset = 12, seed = 12345;
    for (int i = 0; i < 5; ++i) {
        for (int j = 0; j < frame_bytes; ++j) {
            seed = seed * 1664525u + 1013904223u;
            pixels[j] = noisy ? (unsigned char)(seed >> 24) : 0;
        }
        pixels[0] = i + 1;
        if (indexed)
            pixels[PALETTE_BYTES] = i + 8;
        uLongf size = sizeof(encoded) - offset - 8;
        assert(compress2(encoded + offset + 8, &size, pixels, frame_bytes, 3) == Z_OK);
        put32(encoded + offset, (i + 1) * 50);
        put32(encoded + offset + 4, size);
        offset += 8 + size;
    }
    assert((offset > PICTURE_CACHE) == noisy);
    sqlite3_stmt *q;
    assert(sqlite3_prepare_v2(db, "INSERT INTO animations VALUES(?,?)", -1, &q, NULL) == SQLITE_OK);
    sqlite3_bind_int(q, 1, id);
    sqlite3_bind_blob(q, 2, encoded, offset, SQLITE_STATIC);
    assert(sqlite3_step(q) == SQLITE_DONE);
    sqlite3_finalize(q);
}

int main(void)
{
    Picture p = {0};
    sqlite3 *db;
    assert(sqlite3_open(":memory:", &db) == SQLITE_OK);
    assert(sqlite3_exec(db, "CREATE TABLE media(id INTEGER PRIMARY KEY,data BLOB);"
                           "INSERT INTO media VALUES(1,zeroblob(163840));",
                        NULL, NULL, NULL) == SQLITE_OK);
    assert(picture_frame(&p, db, 0, 1, 0, texture, NULL) && !p.cache && !p.next);
    picture_reset(&p);
    assert(sqlite3_exec(db, "CREATE TABLE animations(id INTEGER PRIMARY KEY,data BLOB)",
                        NULL, NULL, NULL) == SQLITE_OK);
    add_animation(db, 1, 2, 0, 0);
    add_animation(db, 2, 0, 1, 0);
    add_animation(db, 3, 0, 0, 1);
    for (int id = 1; id <= 3; ++id) {
        uint64_t now = 1000000;
        for (int i = 0; i < 10; ++i) {
            int frame = i % 5 + 1;
            assert(picture_frame(&p, db, 1, id, now, texture, clock_us));
            assert(p.decoded && p.decode_us == 123 && p.indexed == (id == 3));
            if (p.indexed)
                assert(texture[PALETTE_BYTES] == frame + 7);
            assert(p.cache && p.length <= PICTURE_CACHE && texture[0] == frame);
            now += frame * 50000;
            if (id == 1 && i == 9) {
                assert(!p.next);
                assert(picture_frame(&p, db, 1, id, now + 999999, texture, NULL) && texture[0] == 5);
            } else {
                assert(p.next == now);
                assert(picture_frame(&p, db, 1, id, now - 1, texture, NULL) && texture[0] == frame);
            }
            assert(!p.decoded && ticks == (unsigned)((id - 1) * 10 + i + 1) * 246);
        }
    }
    // A wrong-size MJG2 frame must never be interpreted as palette indices.
    assert(sqlite3_exec(db, "UPDATE animations SET data=CAST(x'4D4A4732' || substr(data,5) AS BLOB)"
                           " WHERE id=1", NULL, NULL, NULL) == SQLITE_OK);
    assert(picture_frame(&p, db, 1, 1, 0, texture, NULL) && !p.cache && !p.indexed && !p.decoded);
    picture_reset(&p);
    // A corrupt or truncated stream falls back to the original still.
    assert(sqlite3_exec(db, "UPDATE animations SET data=substr(data,1,70) WHERE id=1",
                        NULL, NULL, NULL) == SQLITE_OK);
    assert(picture_frame(&p, db, 1, 1, 0, texture, NULL) && !p.cache && !p.next && !texture[0]);
    assert(!picture_frame(&p, db, 1, 99, 0, texture, NULL));
    picture_reset(&p);
    assert(sqlite3_close(db) == SQLITE_OK);
    return 0;
}
