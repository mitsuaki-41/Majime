#include "app.h"
#include "theme.h"
#include <pspiofilemgr.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// Convert RRGGBB to the PSP's packed colour order.
#define COLOR(rgb) (0xff000000u | (((rgb) & 255u) << 16) | ((rgb) & 0xff00u) | (((rgb) >> 16) & 255u))
#define DIR_PATH ROOT "theme"

// The external slots include both packaged and user themes.
enum { BUILTIN_THEMES = 1, EXTERNAL_THEMES = 17 };
Theme themes[BUILTIN_THEMES + EXTERNAL_THEMES] = {
    {DEFAULT_THEME, {COLOR(0x2b2b2b), COLOR(0x404040), COLOR(0x4481c2), COLOR(0xf5f5f5), COLOR(0x2b2b2b),
                     {COLOR(0x335566), COLOR(0x008899), COLOR(0x11aaaa), COLOR(0x33ccaa), COLOR(0x66ffcc)}}}
};
int theme_count = BUILTIN_THEMES;

// Match the four 64-step ramps encoded by tools/ui_icons.py. The first
// fades the outline to transparency. The others blend it into each fill.
const unsigned *theme_about_palette(const Palette *theme)
{
    static unsigned colors[256] __attribute__((aligned(64)));
    static unsigned last_panel, last_accent;
    unsigned panel = theme->panel;
    if (last_panel == panel && last_accent == theme->accent)
        return colors;

    unsigned r = panel & 255, g = (panel >> 8) & 255, b = (panel >> 16) & 255;
    int dark = 299 * r + 587 * g + 114 * b < 128000;
    unsigned outline = dark ? COLOR(0xf5f5f5) : COLOR(0x2b2b2b);
    unsigned fills[] = {
        dark ? COLOR(0x2b2b2b) : COLOR(0xf5f5f5),
        theme->accent,
        dark ? COLOR(0xc34141) : COLOR(0xf1c946)
    };
    for (unsigned i = 0; i < 64; ++i) {
        unsigned alpha = ((63 - i) * 255 + 31) / 63;
        colors[i] = (outline & 0xffffff) | (alpha << 24);
        for (int j = 0; j < 3; ++j) {
            unsigned color = 0xff000000u;
            for (int shift = 0; shift <= 16; shift += 8) {
                unsigned from = (outline >> shift) & 255;
                unsigned to = (fills[j] >> shift) & 255;
                color |= ((from * (63 - i) + to * i + 31) / 63) << shift;
            }
            colors[(j + 1) * 64 + i] = color;
        }
    }
    last_panel = panel;
    last_accent = theme->accent;
    return colors;
}

int theme_by_name(const char *name)
{
    for (int i = 0; i < theme_count; ++i)
        if (!strcasecmp(themes[i].name, name))
            return i;
    return -1;
}

static char *trim(char *s)
{
    while (isspace((unsigned char)*s))
        ++s;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1]))
        *--end = 0;
    return s;
}

static int read_colors(FILE *f, Palette *p)
{
    static const char *keys[] = {"background", "panel", "accent", "text", "selected",
                                 "activity0", "activity1", "activity2", "activity3", "activity4"};
    unsigned *fields[] = {&p->bg, &p->panel, &p->accent, &p->text, &p->selected,
                          p->levels, p->levels + 1, p->levels + 2, p->levels + 3, p->levels + 4};
    enum { FIELD_COUNT = sizeof(keys) / sizeof(*keys) };
    _Static_assert(sizeof(fields) / sizeof(*fields) == FIELD_COUNT, "theme key mismatch");
    unsigned seen = 0;
    char line[160];
    while (fgets(line, sizeof(line), f)) {
        if (!strchr(line, '\n') && !feof(f))
            return 0;
        char *key = trim(line);
        if (!*key || *key == ';' || *key == '#')
            continue;
        char *value = strchr(key, '=');
        if (!value)
            return 0;
        *value++ = 0;
        key = trim(key);
        value = trim(value);
        if (*value != '#' || strlen(value) != 7 || strspn(value + 1, "0123456789abcdefABCDEF") != 6)
            return 0;
        size_t i = 0;
        while (i < FIELD_COUNT && strcasecmp(key, keys[i]))
            ++i;
        if (i == FIELD_COUNT || (seen & (1u << i)))
            return 0;
        unsigned rgb = strtoul(value + 1, NULL, 16);
        *fields[i] = COLOR(rgb);
        seen |= 1u << i;
    }
    return !ferror(f) && seen == (1u << FIELD_COUNT) - 1 && p->selected != p->accent
           && p->text != p->panel && p->text != p->bg && p->accent != p->panel;
}

void themes_load(void)
{
    theme_count = BUILTIN_THEMES;
    sceIoMkdir(DIR_PATH, 0777);
    int dir = sceIoDopen(DIR_PATH);
    if (dir < 0) {
        message(1, "[Theme] Cannot open theme folder");
        return;
    }
    SceIoDirent item = {0};
    while (sceIoDread(dir, &item) > 0) {
        char *ext = strrchr(item.d_name, '.');
        if (!ext || strcasecmp(ext, ".theme"))
            continue;
        // Earlier releases installed this file. Leave user edits untouched.
        if (!strcasecmp(item.d_name, DEFAULT_THEME ".theme"))
            continue;
        if (theme_count == sizeof(themes) / sizeof(*themes)) {
            message(1, "[Theme] Too many themes");
            break;
        }
        size_t len = ext - item.d_name;
        char path[320], error[72];
        snprintf(path, sizeof(path), DIR_PATH "/%s", item.d_name);
        *ext = 0;
        if (!len || len > THEME_NAME || theme_by_name(item.d_name) >= 0 ||
            (len == 1 && isdigit((unsigned char)item.d_name[0])) ||
            strspn(item.d_name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != len) {
            snprintf(error, sizeof(error), "[Theme] Invalid name: %.36s", item.d_name);
            message(LOG_ONLY_WARNING, error);
            continue;
        }
        int i = theme_count;
        Theme t = {0};
        strcpy(t.name, item.d_name);
        FILE *f = fopen(path, "r");
        int ok = f && read_colors(f, &t.colors);
        if (f)
            fclose(f);
        if (!ok) {
            snprintf(error, sizeof(error), "[Theme] Invalid %.12s.theme", t.name);
            message(LOG_ONLY_WARNING, error);
            continue;
        }
        while (i > BUILTIN_THEMES && strcasecmp(themes[i - 1].name, t.name) > 0) {
            themes[i] = themes[i - 1];
            --i;
        }
        themes[i] = t;
        ++theme_count;
    }
    sceIoDclose(dir);
}
