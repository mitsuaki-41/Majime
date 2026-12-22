#include "picture.h"
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

enum { HEADER = 12, FRAME_HEADER = 8 };

void picture_reset(Picture *p)
{
    free(p->cache);
    *p = (Picture){0};
}

static uint32_t word(const unsigned char *p)
{
    return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// Read small animations once. Larger ones use a sliding window starting at
// the current frame. Never leave a blob handle open across a rating or sleep.
static int refill(Picture *p, sqlite3 *db)
{
    sqlite3_blob *blob = NULL;
    if (sqlite3_blob_open(db, "main", "animations", "data", p->id, 0, &blob) != SQLITE_OK)
        return 0;
    int size = sqlite3_blob_bytes(blob);
    if (!p->cache && size >= HEADER + FRAME_HEADER) {
        p->size = size;
        p->cache = malloc(size < PICTURE_CACHE ? size : PICTURE_CACHE);
    }
    p->start = p->cursor;
    p->length = p->size - p->start;
    if (p->length > PICTURE_CACHE)
        p->length = PICTURE_CACHE;
    int ok = p->cache && p->size == size && p->length > 0 &&
             sqlite3_blob_read(blob, p->cache, p->length, p->start) == SQLITE_OK;
    sqlite3_blob_close(blob);
    return ok;
}

static int begin(Picture *p, sqlite3 *db)
{
    if (!refill(p, db))
        return 0;
    p->indexed = !memcmp(p->cache, "MJG2", 4);
    if (!p->indexed && memcmp(p->cache, "MJG1", 4))
        return 0;
    p->count = word(p->cache + 4);
    p->plays = word(p->cache + 8); // zero means loop indefinitely
    p->cursor = HEADER;
    return p->count >= 2 && p->count <= (unsigned)(p->size - HEADER) / FRAME_HEADER;
}

static int advance(Picture *p, sqlite3 *db, uint64_t now, void *texture, PictureClock clock_us)
{
    // A frame split across windows is retried once from its own header.
    for (int attempt = 0; attempt < 2; ++attempt) {
        int at = p->cursor - p->start;
        if (at >= 0 && at <= p->length - FRAME_HEADER) {
            const unsigned char *data = p->cache + at;
            uint32_t ms = word(data), bytes = word(data + 4);
            if (!ms || ms > 655350 || !bytes || bytes > PICTURE_CACHE - FRAME_HEADER)
                return 0;
            if (bytes <= (unsigned)(p->length - at - FRAME_HEADER)) {
                unsigned expected = p->indexed ? INDEXED_BYTES : PICTURE_BYTES;
                uLongf size = expected;
                unsigned start = clock_us ? clock_us() : 0;
                if (uncompress(texture, &size, data + FRAME_HEADER, bytes) != Z_OK ||
                    size != expected)
                    return 0;
                p->decode_us = clock_us ? clock_us() - start : 0;
                p->decoded = 1;
                p->cursor += FRAME_HEADER + (int)bytes;
                uint64_t step = (uint64_t)ms * 1000;
                // Accumulate deadlines to avoid frame-rate drift. After a
                // long pause resume in order, without decoding a backlog.
                p->next = p->next && p->next + step > now ? p->next + step : now + step;
                if (++p->frame == p->count) {
                    if (p->plays && --p->plays == 0)
                        p->next = 0;
                    p->cursor = HEADER;
                    p->frame = 0;
                }
                return 1;
            }
        }
        if (attempt || !refill(p, db))
            return 0;
    }
    return 0;
}

int picture_frame(Picture *p, sqlite3 *db, int animated_db, int id,
                  uint64_t now, void *texture, PictureClock clock_us)
{
    p->decoded = 0;
    if (id <= 0)
        return 0;
    if (p->id != id) {
        picture_reset(p);
        p->id = id;
        if (animated_db && begin(p, db) && advance(p, db, now, texture, clock_us))
            return 1;
    } else if (!p->next || now < p->next || advance(p, db, now, texture, clock_us)) {
        return 1;
    }

    // A still frame remains available on older databases, low memory or
    // a corrupt animation. Cache it too, including on the mirrored draw.
    picture_reset(p);
    sqlite3_blob *blob = NULL;
    if (sqlite3_blob_open(db, "main", "media", "data", id, 0, &blob) != SQLITE_OK)
        return 0;
    int ok = sqlite3_blob_bytes(blob) == PICTURE_BYTES &&
             sqlite3_blob_read(blob, texture, PICTURE_BYTES, 0) == SQLITE_OK;
    sqlite3_blob_close(blob);
    if (ok)
        p->id = id;
    return ok;
}
