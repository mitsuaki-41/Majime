#ifndef MAJIME_FONT_H
#define MAJIME_FONT_H

#include <stdint.h>
#include <stddef.h>

enum { FONT_JP = 1, FONT_KR = 2, FONT_SC = 4, FONT_TC = 8,
       FONT_CJK = FONT_JP | FONT_KR | FONT_SC | FONT_TC,
       FONT_EXTRA = 16, FONT_HEBREW = 32, FONT_HINDI = 64, FONT_ARABIC = 128,
       FONT_COMPLEX = FONT_HEBREW | FONT_HINDI | FONT_ARABIC };
unsigned font_next(const char **text);
int font_flags(const char *text);
int font_flags_n(const char *text, size_t size);

#endif
