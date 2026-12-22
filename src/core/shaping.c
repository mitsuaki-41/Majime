#include "shaping.h"
#include "font.h"
#include "wrap.h"
#include <hb.h>
#include <hb-ft.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <SheenBidi/SheenBidi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// All text work belongs to the main thread. Scratch buffers avoid large PSP stacks.
static SBAlgorithmRef bidi_algorithm;
static SBParagraphRef bidi_paragraph;
static char *bidi_text;
static size_t bidi_length;
static FT_Library library;
static const struct {
    int flag;
    hb_script_t script;
    const char *language, *name;
} scripts[] = {
    {FONT_HEBREW, HB_SCRIPT_HEBREW, "he", "IBMPlexSansHebrew-Medium.ttf"},
    {FONT_HINDI, HB_SCRIPT_DEVANAGARI, "hi", "IBMPlexSansDevanagari-Medium.ttf"},
    {FONT_ARABIC, HB_SCRIPT_ARABIC, "ar", "IBMPlexSansArabic-Medium.ttf"},
};
enum { FACE_COUNT = sizeof(scripts) / sizeof(*scripts) };
static FT_Face faces[FACE_COUNT];
static hb_font_t *fonts[FACE_COUNT];
static unsigned char *data[FACE_COUNT];

static void release_paragraph(void)
{
    if (bidi_paragraph) SBParagraphRelease(bidi_paragraph);
    if (bidi_algorithm) SBAlgorithmRelease(bidi_algorithm);
    free(bidi_text);
    bidi_text = NULL;
    bidi_algorithm = NULL;
    bidi_paragraph = NULL;
    bidi_length = 0;
}

static void close_face(int i)
{
    if (fonts[i]) hb_font_destroy(fonts[i]);
    if (faces[i]) FT_Done_Face(faces[i]);
    free(data[i]);
    fonts[i] = NULL;
    faces[i] = NULL;
    data[i] = NULL;
}

void shaping_close(void)
{
    release_paragraph();
    for (int i = 0; i < FACE_COUNT; ++i)
        close_face(i);
    if (library) FT_Done_FreeType(library);
    library = NULL;
}

// A single sequential read avoids repeated seeks on the Memory Stick as
// FreeType loads OpenType tables and rasterizes different glyphs.
static int open_face(const char *directory, int i)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", directory, scripts[i].name);
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    long bytes = fseek(file, 0, SEEK_END) ? -1 : ftell(file);
    if (bytes > 0 && bytes <= 512 * 1024 && !fseek(file, 0, SEEK_SET))
        data[i] = malloc(bytes);
    int ok = data[i] && fread(data[i], 1, bytes, file) == (size_t)bytes;
    fclose(file);
    if (!ok || FT_New_Memory_Face(library, data[i], bytes, 0, &faces[i]) ||
        FT_Set_Pixel_Sizes(faces[i], 0, 13))
        return 0;
    fonts[i] = hb_ft_font_create_referenced(faces[i]);
    if (fonts[i] == hb_font_get_empty()) return 0;
    hb_ft_font_set_load_flags(fonts[i], FT_LOAD_DEFAULT);
    return 1;
}

int shaping_load(const char *directory, int flags)
{
    if (!(flags & FONT_COMPLEX)) {
        shaping_close();
        return 0;
    }
    if (!library && FT_Init_FreeType(&library)) return 0;
    for (int i = 0; i < FACE_COUNT; ++i)
        if (!(flags & scripts[i].flag))
            close_face(i);
    int available = 0;
    for (int i = 0; i < FACE_COUNT; ++i) {
        int bit = scripts[i].flag;
        if (!(flags & bit)) continue;
        if (fonts[i] || open_face(directory, i))
            available |= bit;
        else
            close_face(i);
    }
    return available;
}

static int script_font(hb_script_t script)
{
    for (int i = 0; i < FACE_COUNT; ++i)
        if (scripts[i].script == script) return i;
    return -1;
}

static int append_run(const char *text, int total, int start, int end,
                      hb_script_t script, int rtl, int (*measure)(unsigned),
                      ShapedLine *out, int *pen)
{
    int face = script_font(script);
    if (face >= 0 && fonts[face]) {
        hb_buffer_t *buffer = hb_buffer_create();
        hb_buffer_set_direction(buffer, rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
        hb_buffer_set_script(buffer, script);
        hb_buffer_set_language(buffer, hb_language_from_string(scripts[face].language, -1));
        hb_buffer_add_utf8(buffer, text, total, start, end - start);
        hb_shape(fonts[face], buffer, NULL, 0);
        unsigned n;
        hb_glyph_info_t *info = hb_buffer_get_glyph_infos(buffer, &n);
        hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(buffer, NULL);
        if (!hb_buffer_allocation_successful(buffer) || n > (unsigned)(SHAPE_GLYPHS - out->count)) {
            hb_buffer_destroy(buffer);
            return 0;
        }
        for (unsigned i = 0; i < n; ++i) {
            out->glyphs[out->count++] = (ShapedGlyph){info[i].codepoint, info[i].cluster,
                face + 1, *pen + pos[i].x_offset, -pos[i].y_offset};
            *pen += pos[i].x_advance;
        }
        hb_buffer_destroy(buffer);
    } else {
        static unsigned codes[SHAPE_GLYPHS], clusters[SHAPE_GLYPHS];
        int n = 0;
        const char *p = text + start;
        while (p < text + end && n < SHAPE_GLYPHS) {
            clusters[n] = p - text;
            codes[n++] = font_next(&p);
        }
        if (out->count + n > SHAPE_GLYPHS) return 0;
        for (int j = 0; j < n; ++j) {
            int i = rtl ? n - j - 1 : j;
            unsigned code = codes[i];
            hb_unicode_general_category_t category = hb_unicode_general_category(hb_unicode_funcs_get_default(), code);
            if (category == HB_UNICODE_GENERAL_CATEGORY_FORMAT || code == '\r') continue;
            if (rtl) code = hb_unicode_mirroring(hb_unicode_funcs_get_default(), code);
            out->glyphs[out->count++] = (ShapedGlyph){code, clusters[i], 0, *pen, 0};
            *pen += measure(code) * 64;
        }
    }
    return 1;
}

int shaping_line(const char *text, size_t total, size_t offset, size_t length,
                 int (*measure)(unsigned), ShapedLine *out)
{
    out->count = out->width = out->rtl = 0;
    if (!length) return 1;
    if (offset > total || length > total - offset || length > SHAPE_GLYPHS) return 0;
    if (!bidi_paragraph || total != bidi_length || memcmp(text, bidi_text, total)) {
        release_paragraph();
        bidi_text = malloc(total + 1);
        if (!bidi_text) return 0;
        memcpy(bidi_text, text, total);
        bidi_text[total] = 0;
        bidi_length = total;
        SBCodepointSequence sequence = {SBStringEncodingUTF8, bidi_text, total};
        bidi_algorithm = SBAlgorithmCreate(&sequence);
        if (bidi_algorithm)
            bidi_paragraph = SBAlgorithmCreateParagraph(bidi_algorithm, 0, total, SBLevelDefaultLTR);
    }
    SBParagraphRef paragraph = bidi_paragraph;
    SBLineRef line = paragraph ? SBParagraphCreateLine(paragraph, offset, length) : NULL;
    int ok = 0, pen = 0;
    if (line) {
        out->rtl = SBParagraphGetBaseLevel(paragraph) & 1;
        const SBRun *runs = SBLineGetRunsPtr(line);
        ok = 1;
        for (unsigned r = 0; r < SBLineGetRunCount(line) && ok; ++r) {
            const SBRun *run = &runs[r];
            static struct { int start, end; hb_script_t script; } parts[SHAPE_GLYPHS];
            int n = 0;
            const char *p = text + run->offset, *end = p + run->length;
            hb_script_t previous = HB_SCRIPT_COMMON;
            while (p < end) {
                int start = p - text;
                unsigned cp = font_next(&p);
                hb_script_t script = hb_unicode_script(hb_unicode_funcs_get_default(), cp);
                // Keep accents and joiners with their base. Standalone punctuation
                // uses its own repertoire, including Japanese marks in mixed lines.
                if (script == HB_SCRIPT_INHERITED)
                    script = previous;
                if (cp >= 0x0600 && cp <= 0x06ff) script = HB_SCRIPT_ARABIC;
                if (cp >= 0x0900 && cp <= 0x097f) script = HB_SCRIPT_DEVANAGARI;
                if (!n || script != previous) {
                    parts[n].start = start;
                    parts[n].script = script;
                    ++n;
                }
                parts[n - 1].end = p - text;
                previous = script;
            }
            for (int j = 0; j < n && ok; ++j) {
                int i = (run->level & 1) ? n - j - 1 : j;
                ok = append_run(text, total, parts[i].start, parts[i].end,
                                parts[i].script, run->level & 1, measure, out, &pen);
            }
        }
        SBLineRelease(line);
    }
    out->width = (pen + 32) / 64;
    return ok;
}

int shaping_bitmap(int font, unsigned glyph, ShapedBitmap *out)
{
    if (font < 1 || font > FACE_COUNT || !faces[font - 1]) return 0;
    FT_Face face = faces[font - 1];
    if (FT_Load_Glyph(face, glyph, FT_LOAD_RENDER)) return 0;
    FT_GlyphSlot slot = face->glyph;
    *out = (ShapedBitmap){slot->bitmap.buffer, slot->bitmap.width, slot->bitmap.rows,
                         slot->bitmap.pitch, slot->bitmap_left, slot->bitmap_top};
    return out->width <= SHAPE_TILE && out->height <= SHAPE_TILE;
}

const char *shaping_wrap(const char *text, size_t total, size_t offset, int width,
                         int (*measure)(unsigned))
{
    if (offset >= total) return text + total + (text[total] == '\n');
    size_t remaining = total - offset;
    size_t length = remaining < 512 ? remaining : 512;
    while (length && ((unsigned char)text[offset + length] & 0xc0) == 0x80) --length;
    if (!length) return text + offset + 1;
    static ShapedLine line;
    size_t fit = length < LINE_BYTES ? length : LINE_BYTES;
    while (fit && ((unsigned char)text[offset + fit] & 0xc0) == 0x80) --fit;
    if (!fit) return text + offset + 1;
    if (!shaping_line(text, total, offset, length, measure, &line)) return text + offset + fit;
    // Clusters arrive in visual order. Collect legal endpoints in source order
    // and measure whole candidates so contextual forms match the displayed line.
    unsigned char boundary[LINE_BYTES + 1] = {0};
    for (int i = 0; i < line.count; ++i) {
        unsigned cluster = line.glyphs[i].cluster - offset;
        if (cluster <= fit) boundary[cluster] = 1;
    }
    if (remaining == fit) boundary[fit] = 1;
    uint16_t ends[LINE_BYTES];
    int count = 0;
    for (size_t pos = 1; pos <= fit; ++pos)
        if (boundary[pos]) ends[count++] = pos;
    if (count && (fit != length || line.width > width)) {
        int lo = 0, hi = count;
        while (lo + 1 < hi) {
            int mid = (lo + hi) / 2;
            if (shaping_line(text, total, offset, ends[mid], measure, &line) && line.width <= width)
                lo = mid;
            else
                hi = mid;
        }
        fit = ends[lo];
    }
    if (fit < remaining && text[offset + fit] != ' ' && text[offset + fit] != '\t') {
        size_t space = fit;
        while (space && text[offset + space - 1] != ' ' && text[offset + space - 1] != '\t') --space;
        if (space && boundary[space]) fit = space;
    }
    fit += offset;
    while (text[fit] == ' ' || text[fit] == '\t') ++fit;
    if (text[fit] == '\n') ++fit;
    return text + fit;
}
