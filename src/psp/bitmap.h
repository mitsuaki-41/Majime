#ifndef MAJIME_BITMAP_H
#define MAJIME_BITMAP_H
#include <stddef.h>

typedef struct {
    int width, height;
    int texture_width, texture_height;
    const void *pixels;
} BitmapIcon;

void bitmap_begin(void);
void bitmap_icon(const BitmapIcon *icon, int x, int y, unsigned color, const unsigned *clut);
void bitmap_formula(const void *page, int offset, int y, int w, int h, unsigned color);
void bitmap_palette(const void *colors);
const char *text_wrap(const char *text, size_t total, size_t offset, int width);
void label_paragraph(int x, int center, unsigned color, const char *paragraph,
                     size_t total, size_t offset, size_t length, int width);
int text_measure(const char *text, int *rtl);
int text_width(const char *text);
void label(int x, int center, unsigned color, const char *text);

#endif
