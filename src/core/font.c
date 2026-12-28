#include "font.h"
#include <string.h>

extern const uint8_t font_coverage[65536];

unsigned font_next(const char **text)
{
    const unsigned char *p = (const unsigned char *)*text;
    unsigned c = *p++;
    if (c >= 128) {
        int n = c < 0xc2 || c > 0xf4 ? 0 : c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        c = n ? c & (0x3f >> n) : 0;
        for (int i = 0; i < n; ++i) {
            if ((*p & 0xc0) != 0x80) {
                c = 0;
                break;
            }
            c = (c << 6) | (*p++ & 63);
        }
        if ((n == 2 && c < 0x800) || n == 3 || (c >= 0xd800 && c <= 0xdfff))
            c = 0;
    }
    *text = (const char *)p;
    return c == '\t' ? ' ' : c;
}

int font_flags_n(const char *text, size_t size)
{
    const char *end = text + size;
    // Prefer the smallest set covering this string. Shared Han alone uses JP.
    unsigned combinations = 0;
    int required = 0, prefer_tc = 0, fixed = 0;
    while (text < end && *text) {
        unsigned c = font_next(&text);
        if ((c >= 0x0590 && c <= 0x05ff) || (c >= 0xfb1d && c <= 0xfb4f)) fixed |= FONT_HEBREW;
        if ((c >= 0x0900 && c <= 0x097f) || (c >= 0xa8e0 && c <= 0xa8ff)) fixed |= FONT_HINDI;
        if ((c >= 0x0600 && c <= 0x08ff) || (c >= 0xfb50 && c <= 0xfdff) ||
            (c >= 0xfe70 && c <= 0xfeff)) fixed |= FONT_ARABIC;
        // Extra glyphs never overlap Plex. Only CJK faces are interchangeable.
        fixed |= font_coverage[c] & FONT_EXTRA;
        unsigned mask = font_coverage[c] & FONT_CJK;
        if (!mask)
            continue;
        if ((c >= 0x3040 && c <= 0x30ff) && (mask & FONT_JP))
            required |= FONT_JP;
        // Plex SC covers most TC characters too. Break ties using common
        // traditional forms (體 這 們 說 麼 灣), without adding another face.
        if (c == 0x9ad4 || c == 0x9019 || c == 0x5011 || c == 0x8aaa ||
            c == 0x9ebc || c == 0x7063)
            prefer_tc = 1;
        combinations |= 1u << mask;
    }
    if (!combinations)
        return fixed;
    // Each set bit is a distinct group of interchangeable faces. There are
    // only 15 possible groups, even for a very long card.
    int best = FONT_CJK;
    for (int flags = required; flags <= FONT_CJK; ++flags) {
        if ((flags & required) != required)
            continue;
        unsigned groups = combinations;
        while (groups) {
            int group = __builtin_ctz(groups);
            if (!(flags & group))
                break;
            groups &= groups - 1;
        }
        if (!groups) {
            int count = __builtin_popcount(flags), previous = __builtin_popcount(best);
            if (count < previous || (count == previous && prefer_tc &&
                                     (flags & FONT_TC) && !(best & FONT_TC)))
                best = flags;
        }
    }
    return best | fixed;
}

int font_flags(const char *text)
{
    return font_flags_n(text, strlen(text));
}
