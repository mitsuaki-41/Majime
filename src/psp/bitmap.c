#include "app.h"
#include "bitmap.h"
#include "font.h"
#include "shaping.h"
#include "wrap.h"
#include <pspgu.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Little-endian MJF3. Only the sorted metrics stay in RAM for a loaded face.
typedef struct {
    uint16_t code;
    uint8_t advance;
    int8_t bearing;
} Metric;

typedef struct {
    char magic[4];
    uint16_t flag, count;
    Metric glyphs[];
} Face;

typedef struct {
    const char *path;
    FILE *file;
    Face *index;
    int tile_bytes;
} Pack;

extern const unsigned char font_base[];
static const Face *const base = (const Face *)font_base;
static Pack packs[] = {
    { .path = ROOT "font/jp.mjf" }, { .path = ROOT "font/kr.mjf" },
    { .path = ROOT "font/sc.mjf" }, { .path = ROOT "font/tc.mjf" },
    { .path = ROOT "font/extra.mjf" },
};
enum { TILE_BYTES = 256, PACKS = sizeof(packs) / sizeof(*packs) };
static int loaded;
static uint8_t atlas[512][512] __attribute__((aligned(64)));
static const void *active_palette;
static unsigned palette[256] __attribute__((aligned(64)));
static uint16_t keys[2048], slots[2048];
static int used;
static uint8_t shaped_atlas[2][512][512] __attribute__((aligned(64)));
static struct { unsigned key; short left, top; } shaped_cache[512];
static int shaped_used;
static ShapedLine line;
static char last_label[sizeof(app.decks[0].name)];

typedef struct {
    short u, v;
    unsigned color;
    short x, y, z, pad;
} Vertex;

static void close_pack(Pack *pack)
{
    if (pack->file)
        fclose(pack->file);
    free(pack->index);
    pack->file = NULL;
    pack->index = NULL;
}

static void warn_pack(Pack *pack)
{
    char error[72];
    snprintf(error, sizeof(error), "[Font] Cannot read %s", pack->path);
    message(1, error);
}

static int open_pack(Pack *pack, int flag)
{
    FILE *f = pack->file = fopen(pack->path, "rb");
    // After the index, each cache miss needs just one tile.
    // Avoid stdio filling and discarding its read-ahead buffer on seeks.
    if (f)
        setvbuf(f, NULL, _IONBF, 0);
    Face header;
    if (!f || fread(&header, sizeof(header), 1, f) != 1 ||
        header.flag != flag || !header.count)
        return 0;
    if (!memcmp(header.magic, "MJF3", 4))
        pack->tile_bytes = TILE_BYTES;
    else if (!memcmp(header.magic, "MJF2", 4))
        pack->tile_bytes = TILE_BYTES / 2;
    else
        return 0;
    long size = sizeof(header) + header.count * sizeof(Metric);
    if (fseek(f, 0, SEEK_END) || ftell(f) != size + header.count * pack->tile_bytes ||
        fseek(f, 0, SEEK_SET))
        return 0;
    pack->index = malloc(size);
    return pack->index && fread(pack->index, 1, size, f) == (size_t)size;
}

void fonts_load(int flags)
{
    if (flags == loaded)
        return;
    for (int i = 0; i < PACKS; ++i)
        if (!(flags & (1 << i)))
            close_pack(&packs[i]);
    for (int i = 0; i < PACKS; ++i) {
        int flag = 1 << i;
        if ((flags & flag) && !(loaded & flag) && !open_pack(&packs[i], flag)) {
            close_pack(&packs[i]);
            warn_pack(&packs[i]);
        }
    }
    int available = shaping_load(ROOT "font", flags);
    if ((flags & FONT_COMPLEX) != available)
        message(1, "[Font] Cannot load shaping font");
    last_label[0] = 0;
    loaded = flags;
    shaped_used = 0;
    used = 0;
}

void fonts_init(void)
{
    for (unsigned i = 0; i < 256; ++i)
        palette[i] = (i << 24) | 0xffffff;
}

void fonts_close(void)
{
    fonts_load(0);
}

// Never recycle a texture slot referenced by the current GU_SEND list.
void bitmap_begin(void)
{
    active_palette = NULL;
    if (shaped_used > 256) shaped_used = 0;
    if (!used || used > 512) {
        memset(slots, 0, sizeof(slots));
        used = 0;
    }
}

static const Metric *find(const Face *face, unsigned code)
{
    int low = 0, high = face->count;
    while (low < high) {
        int mid = (low + high) / 2;
        const Metric *glyph = &face->glyphs[mid];
        if (glyph->code == code)
            return glyph;
        if (glyph->code < code)
            low = mid + 1;
        else
            high = mid;
    }
    return NULL;
}

static const Metric *lookup(unsigned code, Pack **source)
{
    *source = NULL;
    const Metric *glyph = find(base, code);
    if (glyph)
        return glyph;
    for (int i = 0; i < PACKS; ++i) {
        Pack *pack = &packs[i];
        if (pack->index && (glyph = find(pack->index, code))) {
            *source = pack;
            return glyph;
        }
    }
    return base->glyphs;
}

static int simple_width(const char *text)
{
    int width = 0;
    Pack *pack;
    while (*text)
        width += lookup(font_next(&text), &pack)->advance;
    return width;
}

static const uint8_t *base_tile(const Metric *glyph)
{
    const uint8_t *data = (const uint8_t *)(base->glyphs + base->count);
    return data + (glyph - base->glyphs) * TILE_BYTES;
}

static int slot_for(const Metric *glyph, Pack *pack)
{
    unsigned id = glyph->code;
    unsigned key = (id * 2654435761u) >> 21;
    while (slots[key]) {
        if (keys[key] == id)
            return slots[key] - 1;
        key = (key + 1) & 2047;
    }
    if (used == 1024)
        return -1;
    int slot = used++;
    keys[key] = id;
    slots[key] = slot + 1;
    uint8_t buffer[TILE_BYTES];
    const uint8_t *src;
    if (pack) {
        const Face *face = pack->index;
        size_t bytes = pack->tile_bytes;
        long pos = sizeof(Face) + face->count * sizeof(Metric) +
                   (glyph - face->glyphs) * bytes;
        if (!fseek(pack->file, pos, SEEK_SET) &&
            fread(buffer, 1, bytes, pack->file) == bytes) {
            // Accept older T4 packs when only the EBOOT has been updated.
            if (bytes == TILE_BYTES / 2) {
                for (int i = TILE_BYTES / 2 - 1; i >= 0; --i) {
                    unsigned byte = buffer[i];
                    buffer[2 * i] = (byte & 15) * 17;
                    buffer[2 * i + 1] = (byte >> 4) * 17;
                }
            }
            src = buffer;
        } else {
            warn_pack(pack);
            close_pack(pack);
            src = base_tile(base->glyphs);
        }
    } else {
        src = base_tile(glyph);
    }
    for (int y = 0; y < 16; ++y)
        memcpy(&atlas[(slot / 32) * 16 + y][(slot % 32) * 16], src + 16 * y, 16);
    return slot;
}

// Reuse the 1 KiB CLUT until a GIF or text run needs a different palette.
void bitmap_palette(const void *colors)
{
    if (active_palette != colors) {
        sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
        sceGuClutLoad(32, colors);
        active_palette = colors;
    }
}

static void draw_t8(const void *texture, int width, int height, Vertex *v, int n, const unsigned *clut)
{
    sceGuEnable(GU_TEXTURE_2D);
    bitmap_palette(clut ? clut : palette);
    sceGuTexMode(GU_PSM_T8, 0, 0, 0);
    sceGuTexImage(0, width, height, width, texture);
    sceGuTexFunc(clut ? GU_TFX_REPLACE : GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT |
                   GU_TRANSFORM_2D, n, NULL, v);
    sceGuDisable(GU_TEXTURE_2D);
}

static void draw_vertices(const void *texture, Vertex *v, int n)
{
    draw_t8(texture, 512, 512, v, n, NULL);
}

void bitmap_icon(const BitmapIcon *icon, int x, int y, unsigned color, const unsigned *clut)
{
    int w = icon->width, h = icon->height;
    Vertex *v = sceGuGetMemory(2 * sizeof(Vertex));
    v[0] = (Vertex){0, 0, color, x, y, 0, 0};
    v[1] = (Vertex){w, h, color, x + w, y + h, 0, 0};
    draw_t8(icon->pixels, icon->texture_width, icon->texture_height, v, 2, clut);
}

void bitmap_formula(const void *page, int offset, int y, int w, int h, unsigned color)
{
    int x = (480 - w) / 2;
    Vertex *v = sceGuGetMemory(2 * sizeof(Vertex));
    v[0] = (Vertex){0, offset, color, x, y, 0, 0};
    v[1] = (Vertex){w, offset + h, color, x + w, y + h, 0, 0};
    draw_t8(page, 512, 256, v, 2, NULL);
}

// The regular font and shaped text share the same baseline.
static int simple_vertices(Vertex *v, const Metric *glyph, Pack *pack,
                           int x, int center, unsigned color)
{
    int left = x + glyph->bearing;
    if (left <= -16 || left >= 480) return 0;
    int slot = slot_for(glyph, pack);
    if (slot < 0) return 0;
    int u = slot % 32 * 16, t = slot / 32 * 16;
    v[0] = (Vertex){u, t, color, left, center - 7, 0, 0};
    v[1] = (Vertex){u + 16, t + 16, color, left + 16, center + 9, 0, 0};
    return 2;
}

static void label_simple(int x, int center, unsigned color, const char *text)
{
    if (!*text)
        return;
    Vertex *v = sceGuGetMemory(2 * strlen(text) * sizeof(Vertex));
    int n = 0;
    while (*text && x < 480) {
        Pack *pack;
        const Metric *glyph = lookup(font_next(&text), &pack);
        int advance = glyph->advance;
        n += simple_vertices(v + n, glyph, pack, x, center, color);
        x += advance;
    }
    if (!n)
        return;
    draw_vertices(atlas, v, n);
}

static int code_width(unsigned code)
{
    Pack *pack;
    return lookup(code, &pack)->advance;
}

static int shaped_slot(const ShapedGlyph *glyph)
{
    unsigned key = ((unsigned)glyph->font << 24) | glyph->glyph;
    for (int i = 0; i < shaped_used; ++i)
        if (shaped_cache[i].key == key) return i;
    if (shaped_used == 512) return -1;
    ShapedBitmap bitmap;
    if (!shaping_bitmap(glyph->font, glyph->glyph, &bitmap)) return -1;
    int slot = shaped_used++, local = slot % 256;
    shaped_cache[slot].key = key;
    shaped_cache[slot].left = bitmap.left;
    shaped_cache[slot].top = bitmap.top;
    for (int y = 0; y < 32; ++y) {
        uint8_t *row = &shaped_atlas[slot / 256][local / 16 * 32 + y][local % 16 * 32];
        memset(row, 0, 32);
        if (y < bitmap.height)
            memcpy(row, bitmap.pixels + y * bitmap.pitch, bitmap.width);
    }
    return slot;
}

static void draw_shaped(int x, int center, unsigned color, const ShapedLine *text)
{
    // Group sprites by texture, including embedded Latin and CJK glyphs.
    // The GU command buffer has fixed capacity, so allocate one pair per glyph.
    static int slots_for_line[SHAPE_GLYPHS];
    int sizes[3] = {0};
    for (int i = 0; i < text->count; ++i) {
        const ShapedGlyph *g = &text->glyphs[i];
        int gx = x + (g->x + 32) / 64;
        if (gx < -64 || gx >= 512) {
            slots_for_line[i] = -2;
            continue;
        }
        int slot = g->font && g->glyph ? shaped_slot(g) : -1;
        slots_for_line[i] = slot;
        ++sizes[slot < 0 ? 0 : 1 + slot / 256];
    }
    Vertex *vertices[3] = {NULL};
    int counts[3] = {0};
    for (int i = 0; i < 3; ++i)
        if (sizes[i]) vertices[i] = sceGuGetMemory(2 * sizes[i] * sizeof(Vertex));
    for (int i = 0; i < text->count; ++i) {
        int slot = slots_for_line[i];
        if (slot == -2) continue;
        const ShapedGlyph *g = &text->glyphs[i];
        int gx = x + (g->x + 32) / 64;
        if (slot < 0) {
            Pack *pack;
            const Metric *glyph = lookup(g->font ? 0 : g->glyph, &pack);
            counts[0] += simple_vertices(vertices[0] + counts[0], glyph, pack, gx, center, color);
            continue;
        }
        int bank = 1 + slot / 256, local = slot % 256;
        int left = gx + shaped_cache[slot].left;
        int top = center + 5 + ((g->y + 32) >> 6) - shaped_cache[slot].top;
        Vertex *v = vertices[bank];
        int u = local % 16 * 32, t = local / 16 * 32;
        v[counts[bank]++] = (Vertex){u, t, color, left, top, 0, 0};
        v[counts[bank]++] = (Vertex){u + 32, t + 32, color, left + 32, top + 32, 0, 0};
    }
    for (int i = 0; i < 3; ++i)
        if (counts[i])
            draw_vertices(i ? shaped_atlas[i - 1] : atlas, vertices[i], counts[i]);
}

// Deck names are measured and then drawn up to twice during a marquee frame.
static int shape_label(const char *text)
{
    if (!(loaded & FONT_COMPLEX) || !*text) return 0;
    if (!strcmp(last_label, text)) return 1;
    size_t size = strlen(text);
    if (size >= sizeof(last_label) || !(font_flags_n(text, size) & FONT_COMPLEX)) return 0;
    last_label[0] = 0;
    if (!shaping_line(text, size, 0, size, code_width, &line)) return 0;
    memcpy(last_label, text, size + 1);
    return 1;
}

int text_measure(const char *text, int *rtl)
{
    int shaped = shape_label(text);
    if (rtl) *rtl = shaped && line.rtl;
    return shaped ? line.width : simple_width(text);
}

int text_width(const char *text)
{
    return text_measure(text, NULL);
}

void label(int x, int center, unsigned color, const char *text)
{
    if (shape_label(text))
        draw_shaped(x, center, color, &line);
    else
        label_simple(x, center, color, text);
}

const char *text_wrap(const char *text, size_t total, size_t offset, int width)
{
    return shaping_wrap(text, total, offset, width, code_width);
}

void label_paragraph(int x, int center, unsigned color, const char *paragraph,
                     size_t total, size_t offset, size_t length, int width)
{
    last_label[0] = 0;
    if (shaping_line(paragraph, total, offset, length, code_width, &line)) {
        if (line.rtl) x += width - line.width;
        draw_shaped(x, center, color, &line);
    } else {
        // Keep text accessible even if the bidirectional layout allocation fails.
        char fallback[LINE_BYTES + 1];
        if (length > LINE_BYTES) length = LINE_BYTES;
        memcpy(fallback, paragraph + offset, length);
        fallback[length] = 0;
        label_simple(x, center, color, fallback);
    }
}
