#ifndef MAJIME_SHAPING_H
#define MAJIME_SHAPING_H
#include <stdint.h>
#include <stddef.h>

enum { SHAPE_GLYPHS = 1024, SHAPE_TILE = 32 };
typedef struct {
    unsigned glyph, cluster;
    int font, x, y; // 26.6 coordinates, y increases downwards from the baseline.
} ShapedGlyph;
typedef struct {
    ShapedGlyph glyphs[SHAPE_GLYPHS];
    int count, width, rtl;
} ShapedLine;
typedef struct {
    const unsigned char *pixels;
    int width, height, pitch, left, top;
} ShapedBitmap;

int shaping_load(const char *directory, int flags);
void shaping_close(void);
int shaping_line(const char *paragraph, size_t paragraph_length, size_t offset,
                 size_t length, int (*fallback_width)(unsigned), ShapedLine *out);
int shaping_bitmap(int font, unsigned glyph, ShapedBitmap *out);
const char *shaping_wrap(const char *text, size_t total, size_t offset, int width,
                         int (*fallback_width)(unsigned));
#endif
