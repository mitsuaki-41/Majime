#include "app.h"
#include <pspiofilemgr.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define SFX_DIR ROOT "sfx-theme"

static const char *const presets[] = {"Pixel", "Arcade", "Glyphtone", DEFAULT_SFX};
// Through v0.1.31, settings.ini stored a number independent of today's menu order.
static const char *const legacy_names[] = {"Off", "Dew", "Wood", "Pixel", "Arcade", "Glyphtone", DEFAULT_SFX};
enum {
    PRESETS = sizeof(presets) / sizeof(*presets),
    LEGACY_COUNT = sizeof(legacy_names) / sizeof(*legacy_names),
    MAX_SETS = 32
};
char sfx_names[MAX_SETS + 1][SFX_NAME + 1] = {"Off"};
int sfx_count = 1;

static int rank(const char *name)
{
    for (int i = 0; i < PRESETS; ++i)
        if (!strcasecmp(name, presets[i]))
            return i;
    return PRESETS;
}

static int find_set(const char *name)
{
    for (int i = 0; i < sfx_count; ++i)
        if (!strcasecmp(name, sfx_names[i]))
            return i;
    return -1;
}

void sfx_select(int index)
{
    app.sfx = index;
    char folder[sizeof(SFX_DIR) + SFX_NAME + 1];
    snprintf(folder, sizeof(folder), SFX_DIR "/%.*s", SFX_NAME, sfx_names[index]);
    int fallback = find_set(DEFAULT_SFX);
    char backup[sizeof(folder)];
    if (fallback >= 0 && fallback != index && index != SFX_OFF) {
        snprintf(backup, sizeof(backup), SFX_DIR "/%.*s", SFX_NAME, sfx_names[fallback]);
        audio_load_effects(folder, backup);
    } else {
        audio_load_effects(index == SFX_OFF ? NULL : folder, NULL);
    }
}

void sfx_init(const char *name)
{
    sfx_count = 1;
    sceIoMkdir(SFX_DIR, 0777);
    int dir = sceIoDopen(SFX_DIR);
    if (dir >= 0) {
        SceIoDirent item = {0};
        while (sceIoDread(dir, &item) > 0) {
            const char *key = item.d_name;
            if (!FIO_S_ISDIR(item.d_stat.st_mode) || key[0] == '.')
                continue;
            size_t len = strlen(key);
            if (!len || len > SFX_NAME || (len == 1 && *key >= '0' && *key < '0' + LEGACY_COUNT) ||
                strspn(key, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != len ||
                find_set(key) >= 0) {
                message(LOG_ONLY_WARNING, "[SFX] Invalid or duplicate folder name");
                continue;
            }
            if (sfx_count > MAX_SETS) {
                message(1, "[SFX] Too many themes");
                break;
            }
            int order = rank(key);
            int i = sfx_count++;
            while (i > 1) {
                int prev = rank(sfx_names[i - 1]);
                if (prev < order || (prev == order && strcasecmp(sfx_names[i - 1], key) < 0))
                    break;
                strcpy(sfx_names[i], sfx_names[i - 1]);
                --i;
            }
            strcpy(sfx_names[i], key);
        }
        sceIoDclose(dir);
    }
    if (*name >= '0' && *name < '0' + LEGACY_COUNT && !name[1])
        name = legacy_names[*name - '0'];
    int index = find_set(name);
    if (index < 0) {
        index = find_set(DEFAULT_SFX);
        message(LOG_ONLY_WARNING, index < 0 ? "[SFX] Missing theme. Using Off" :
                                             "[SFX] Missing theme. Using " DEFAULT_SFX);
    }
    sfx_select(index < 0 ? SFX_OFF : index);
}
