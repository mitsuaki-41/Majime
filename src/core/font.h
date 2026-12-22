#ifndef MAJIME_FONT_H
#define MAJIME_FONT_H

#include <stdint.h>
#include <stddef.h>

enum { FONT_JP = 1, FONT_KR = 2, FONT_SC = 4, FONT_TC = 8,
       FONT_HEBREW = 16, FONT_HINDI = 32, FONT_ARABIC = 64,
       FONT_COMPLEX = FONT_HEBREW | FONT_HINDI | FONT_ARABIC };
unsigned font_next(const char **text);
int font_flags(const char *text);
int font_flags_n(const char *text, size_t size);

#endif
