#include "wrap.h"
#include <assert.h>
#include <string.h>

static float measure(const char *glyph)
{
    if (!strcmp(glyph, "W") || strlen(glyph) >= 3)
        return 2;
    return 1;
}

static void check(const char *line, float width, const char *remaining)
{
    const char *next = wrap_line(line, width, measure);
    assert(next > line && !strcmp(next, remaining));
}

int main(void)
{
    check("one two three", 10, "three");
    check("one two three", 7, "three");
    check("one two three", 6, "two three");
    check("one    two", 4, "two");
    check("one\ttwo", 5, "two");
    check("one WWW", 7, "WWW");
    check("I can't wait", 5, "can't wait");
    check("red café", 7, "café");
    check("red café", 8, "");
    check("one two\nthree", 12, "three");
    check("word  \n\nnext", 4, "\nnext");
    check("\nnext", 4, "next");
    check("\x1f" "123\ncaption", 20, "caption");
    check("abcdefgh", 4, "efgh");
    check("日本語", 5, "語");
    check("日本語", 1, "本語");
    check("A 日本語", 6, "語");
    check("朝morning", 6, "morning");

    char long_word[LINE_BYTES + 10];
    memset(long_word, 'x', LINE_BYTES - 1);
    strcpy(long_word + LINE_BYTES - 1, "朝abc");
    check(long_word, 1000, "朝abc");
    return 0;
}
