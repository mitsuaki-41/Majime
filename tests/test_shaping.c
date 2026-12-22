#include "shaping.h"
#include "font.h"
#include "wrap.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int measure(unsigned cp) { return cp == ' ' ? 3 : 7; }
static ShapedLine line;
static unsigned char canvas[480 * 300];
static void shape(const char *text)
{
    assert(shaping_line(text, strlen(text), 0, strlen(text), measure, &line));
    assert(line.width > 0 && line.count > 0);
    for (int i = 0; i < line.count; ++i) {
        assert(line.glyphs[i].glyph != 0);
        if (line.glyphs[i].font) {
            ShapedBitmap b;
            assert(shaping_bitmap(line.glyphs[i].font, line.glyphs[i].glyph, &b));
        }
    }
}

static void draw(const char *text, int baseline)
{
    shape(text);
    int origin = line.rtl ? 460 - line.width : 20;
    for (int i = 0; i < line.count; ++i) {
        ShapedGlyph *g = &line.glyphs[i];
        if (!g->font) continue;
        ShapedBitmap b;
        assert(shaping_bitmap(g->font, g->glyph, &b));
        int left = origin + (g->x + 32) / 64 + b.left;
        int top = baseline + (g->y + 32) / 64 - b.top;
        for (int y = 0; y < b.height; ++y) for (int x = 0; x < b.width; ++x) {
            int px = left + x, py = top + y;
            if (px >= 0 && px < 480 && py >= 0 && py < 300) {
                unsigned char alpha = b.pixels[y * b.pitch + x];
                if (alpha > canvas[py * 480 + px]) canvas[py * 480 + px] = alpha;
            }
        }
    }
}

int main(void)
{
    assert(font_flags_n("hello\nשלום", 5) == 0);
    assert(font_flags("שָׁלוֹם") == FONT_HEBREW);
    assert(font_flags("हिन्दी") == FONT_HINDI);
    assert(font_flags("العربية") == FONT_ARABIC);
    assert(font_flags("ภาษาไทย") == 0); // No external font requested for unsupported text.
    assert(shaping_load("assets/font", FONT_COMPLEX) == FONT_COMPLEX);
    shape("日本語、नमस्ते。 שָׁלוֹם العربية ١٢٣");
    assert(!line.rtl);
    shape("שלום");
    assert(line.rtl && line.count == 4);
    assert(line.glyphs[0].cluster > line.glyphs[3].cluster);
    shape("لا");
    assert(line.rtl && line.count == 1); // Lam-alef joining.
    shape("कि");
    assert(!line.rtl && line.count >= 2);
    for (int i = 0; i < line.count; ++i) assert(line.glyphs[i].cluster == 0);
    shape("क्षि"); // Conjunct plus pre-base vowel.
    for (int i = 0; i < line.count; ++i) assert(line.glyphs[i].cluster == 0);
    shape("שלום 123 ABC");
    assert(line.rtl);
    int one = -1, two = -1, three = -1;
    for (int i = 0; i < line.count; ++i) if (!line.glyphs[i].font) {
        if (line.glyphs[i].glyph == '1') one = line.glyphs[i].x;
        if (line.glyphs[i].glyph == '2') two = line.glyphs[i].x;
        if (line.glyphs[i].glyph == '3') three = line.glyphs[i].x;
    }
    assert(one >= 0 && one < two && two < three);
    const char *paragraph = "שלום ABC 123";
    assert(shaping_line(paragraph, strlen(paragraph), 9, 7, measure, &line));
    assert(line.rtl); // Wrapped Latin line retains paragraph direction.
    const char *examples[] = {
        "שָׁלוֹם עוֹלָם", "नमस्ते दुनिया", "हिन्दी शिक्षा कि क्षि",
        "السَّلَامُ عَلَيْكُمْ", "مرحبا بالعالم"
    };
    for (unsigned i = 0; i < sizeof(examples) / sizeof(*examples); ++i) {
        const char *text = examples[i];
        draw(text, 30 + i * 35);
        size_t size = strlen(text), offset = 0;
        int rows = 0;
        while (offset < size) {
            const char *next = shaping_wrap(text, size, offset, 30, measure);
            assert(next > text + offset && next <= text + size);
            assert(((unsigned char)*next & 0xc0) != 0x80);
            offset = next - text;
            assert(++rows < 100);
        }
    }
    char long_text[2000] = {0};
    for (int i = 0; i < 100; ++i) strcat(long_text, "क्षि");
    size_t size = strlen(long_text), offset = 0;
    while (offset < size) {
        const char *next = shaping_wrap(long_text, size, offset, 430, measure);
        assert(next > long_text + offset && next - long_text - offset <= LINE_BYTES);
        assert((next - long_text) % strlen("क्षि") == 0);
        offset = next - long_text;
    }
    const char *rtl = "שלום עולם 123";
    shape("שלום");
    assert(shaping_wrap(rtl, strlen(rtl), 0, line.width, measure) == rtl + strlen("שלום "));
    assert(shaping_load("assets/font", FONT_ARABIC) == FONT_ARABIC);
    shape("السَّلَام");
    shaping_close();
    assert(shaping_load("assets/font", FONT_HEBREW) == FONT_HEBREW);
    char changing[32] = "שלום";
    shape(changing);
    strcpy(changing, "abcdabcd");
    shape(changing);
    assert(!line.rtl);
    FILE *file = fopen("build/shaping-preview.pgm", "wb");
    assert(file);
    fprintf(file, "P5\n480 300\n255\n");
    assert(fwrite(canvas, 1, sizeof(canvas), file) == sizeof(canvas));
    fclose(file);
    shaping_close();
    assert(shaping_load("/missing-fonts", FONT_COMPLEX) == 0);
    shape("שלום"); // Missing fonts remain a safe fallback.
    shaping_close();
    puts("Shaping, bidirectional ordering, clusters, wrapping and rasterization passed");
    return 0;
}
