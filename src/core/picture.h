#ifndef MAJIME_PICTURE_H
#define MAJIME_PICTURE_H

#include <sqlite3.h>
#include <stdint.h>

enum {
    PICTURE_BYTES = 512 * 160 * 2,
    PALETTE_BYTES = 256 * 4,
    INDEXED_BYTES = PALETTE_BYTES + 512 * 160,
    PICTURE_CACHE = 512 * 1024
};

typedef unsigned (*PictureClock)(void);

typedef struct {
    unsigned char *cache;
    int id, size, cursor, start, length;
    uint32_t count, frame, plays;
    uint64_t next;
    int indexed, decoded;
    unsigned decode_us;
} Picture;

void picture_reset(Picture *p);
// The caller preserves PICTURE_BYTES across frames. MJG2 begins with a palette.
// A null clock disables timing. Only newly inflated frames set decoded.
int picture_frame(Picture *p, sqlite3 *db, int animated_db, int id,
                  uint64_t now, void *texture, PictureClock clock_us);

#endif
