#ifndef MAJIME_THEME_H
#define MAJIME_THEME_H

#define DEFAULT_THEME "Majime"
enum { THEME_NAME = 12 };
typedef struct {
    unsigned bg, panel, accent, text, selected, levels[5];
} Palette;

typedef struct {
    char name[THEME_NAME + 1];
    Palette colors;
} Theme;

extern Theme themes[];
extern int theme_count;
void themes_load(void);
const unsigned *theme_about_palette(const Palette *theme);
int theme_by_name(const char *name);

#endif
