#include "wrap.h"
#include <string.h>

const char *wrap_line(const char *start, float limit, float (*measure)(const char *glyph))
{
    const char *s = start, *boundary = NULL;
    float width = 0;
    while (*s && *s != '\n') {
        const char *next = s + 1;
        while (next - s < 4 && (*next & 0xc0) == 0x80)
            ++next;
        char glyph[5] = {0};
        memcpy(glyph, s, next - s);
        width += measure(glyph);
        // Kana, Han and Hangul can wrap even in a line that also contains spaces.
        unsigned char lead = (unsigned char)*s;
        int cjk = lead >= 0xe3 && lead <= 0xed;
        int space = *s == ' ' || *s == '\t';
        if (s > start && (width > limit || next - start > LINE_BYTES)) {
            // A single oversized word has no earlier boundary. Split it here.
            if (!space && !cjk && boundary)
                s = boundary;
            while (*s == ' ' || *s == '\t')
                ++s;
            break;
        }
        if (space || cjk)
            boundary = next;
        s = next;
    }
    return *s == '\n' ? s + 1 : s;
}
