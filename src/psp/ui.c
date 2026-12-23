#include <pspgu.h>
#include "app.h"
#include "theme.h"
#include "marquee.h"
#include "wrap.h"
#include "bitmap.h"
#include "ui_icons.h"
#include "picture.h"
#include "font.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pspkernel.h>

typedef struct {
    unsigned color;
    short x, y, z, pad;
} Vertex;

static void rect(int x, int y, int w, int h, unsigned color)
{
    Vertex *v = sceGuGetMemory(2 * sizeof(Vertex));
    v[0] = (Vertex){color, x, y, 0, 0};
    v[1] = (Vertex){color, x + w, y + h, 0, 0};
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT |
                   GU_TRANSFORM_2D, 2, NULL, v);
}

static void pill(int x, int y, int w, int h, unsigned color)
{
    rect(x + 4, y, w - 8, h, color);
    for (int i = 0; i < 4; ++i) {
        int inset = (int[]){4, 2, 1, 1}[i];
        rect(x + i, y + inset, 1, h - inset * 2, color);
        rect(x + w - i - 1, y + inset, 1, h - inset * 2, color);
    }
}

static Palette p;
static const char header_title[] = "Majime";

enum {
    BAR_HEIGHT = 32, HEADER_CENTER = BAR_HEIGHT / 2,
    HEADER_LEFT = 18, HEADER_RIGHT = 480 - HEADER_LEFT, NOTICE_X = 120,
    FOOTER_TOP = 272 - BAR_HEIGHT, FOOTER_CENTER = FOOTER_TOP + BAR_HEIGHT / 2,
    GAP = 5, MEDIA_MARGIN = 3, ROW_HEIGHT = 26, STEP = ROW_HEIGHT + GAP,
    MAIN_HEIGHT = FOOTER_TOP - BAR_HEIGHT,
    LIST_HEIGHT = DECK_ROWS * STEP - GAP,
    LIST_TOP = BAR_HEIGHT + (MAIN_HEIGHT - LIST_HEIGHT) / 2,
    LIST_BOTTOM = LIST_TOP + LIST_HEIGHT, DECK_INDENT = 18,
    DETAIL_TOP = LIST_BOTTOM - (ACTION_COUNT * STEP - GAP),
    RATING_TOP = FOOTER_TOP - GAP - ROW_HEIGHT,
    CARD_LINE_HEIGHT = 16, IMAGE_HEIGHT = 160, LOG_HEIGHT = 15,
    IMAGE_ROW_HEIGHT = IMAGE_HEIGHT + 2 * MEDIA_MARGIN
};

_Static_assert(RATING_TOP - BAR_HEIGHT - 2 * GAP >= IMAGE_ROW_HEIGHT,
               "An answer must fit a full image and its margins above the rating buttons");

static void centered(int x, int y, unsigned color, const char *text)
{
    int width = text_width(text);
    label(x - width / 2, y, color, text);
}

static void row(int y, int selected, const char *name, const char *value, int right)
{
    pill(16, y, 448, ROW_HEIGHT, selected ? p.accent : p.panel);
    unsigned color = selected ? p.selected : p.text;
    sceGuScissor(16, y, right - 16, ROW_HEIGHT);
    label(28, y + ROW_HEIGHT / 2, color, name);
    sceGuScissor(0, 0, 480, 272);
    if (value)
        label(right + GAP, y + ROW_HEIGHT / 2, color, value);
}

// Draw the same five-pixel dot even when the font lacks a bullet glyph.
static void accent_dot(int x, int y)
{
    rect(x - 1, y - 2, 3, 5, p.accent);
    rect(x - 2, y - 1, 5, 3, p.accent);
}

static void home(void)
{
    row(LIST_TOP, !app.home, "Start", NULL, 460);
    row(LIST_TOP + STEP, app.home, "Settings", NULL, 460);
    int panel = LIST_TOP + 2 * STEP;
    pill(16, panel, 448, LIST_BOTTOM - panel, p.panel);
    char count[72];
    Calendar *cal = &app.calendar;
    int center = panel + ROW_HEIGHT / 2;
    snprintf(count, sizeof(count), "Activity: %d", cal->year);
    label(28, center, p.text, count);
    int dot = 28 + text_width(count) + 11;
    accent_dot(dot, center);
    snprintf(count, sizeof(count), "Reviewed today: %d", cal->totals[cal->today]);
    label(dot + 11, center, p.text, count);
    int first = (cal->start + 4) % 7; // Day zero was Thursday, Sunday is row 0.
    int weeks = (first + cal->days + 6) / 7;
    enum { CELL = 6, PITCH = CELL + 2 };
    int left = (480 - ((weeks - 1) * PITCH + CELL)) / 2;
    int top = (panel + ROW_HEIGHT + LIST_BOTTOM - (6 * PITCH + CELL)) / 2;
    for (int i = 0; i < cal->days; ++i) {
        int week = (first + i) / 7;
        int x = left + week * PITCH;
        int y = top + (first + i) % 7 * PITCH;
        if (i == cal->today)
            rect(x - 1, y - 1, CELL + 2, CELL + 2, p.accent);
        unsigned color = i > cal->today ? p.bg : p.levels[calendar_level(cal, i)];
        rect(x, y, CELL, CELL, color);
    }
}

static void scrollbar(int top, int height, int position, int last, int visible)
{
    int thumb = height * visible / (visible + last);
    if (thumb < 12)
        thumb = 12;
    int offset = last ? (height - thumb) * position / last : 0;
    rect(468, top, 4, height, p.panel);
    rect(468, top + offset, 4, thumb, p.accent);
}

static uint64_t frame_time, marquee_start;

static void deck_name(const Deck *deck, int x, int y, int right,
                      unsigned color, int show_pause)
{
    int rtl;
    int width = text_measure(deck->name, &rtl);
    int center = y + ROW_HEIGHT / 2;
    if (show_pause && deck->owner) {
        int days = app.day - study_day(deck->paused);
        char text[16];
        snprintf(text, sizeof(text), "%dd", days > 0 ? days : 0);
        int badge = 23 + text_width(text);
        right -= 16 + badge;
        int bx = (x + width < right ? x + width : right) + 16;
        pill(bx, center - 9, badge, 18, p.bg);
        rect(bx + 6, center - 4, 3, 8, p.accent);
        rect(bx + 11, center - 4, 3, 8, p.accent);
        label(bx + 18, center, p.accent, text);
    }
    Marquee m = marquee_frame(width, right - x, frame_time - marquee_start);
    if (m.delay && (!app.marquee_next || frame_time + m.delay < app.marquee_next))
        app.marquee_next = frame_time + m.delay;
    sceGuScissor(x, y, right - x, ROW_HEIGHT);
    int reverse = rtl && width > right - x;
    if (m.offset < width)
        label(reverse ? right - width + m.offset : x - m.offset, center, color, deck->name);
    if (x + m.repeat < right)
        label(reverse ? right - width - m.repeat : x + m.repeat, center, color, deck->name);
    sceGuScissor(0, 0, 480, 272);
}

// Share column centers and the space reserved for names and notices.
static int count_columns(int columns[3])
{
    int number = text_width("999+");
    int heading = text_width("Learn");
    int pitch = (number > heading ? number : heading) + 2 * GAP;
    int left = 464 - GAP - 3 * pitch;
    for (int j = 0; j < 3; ++j)
        columns[j] = left + j * pitch + pitch / 2;
    return left - GAP;
}

static void draw_counts(const Counts *counts, const int columns[3], int y, unsigned color)
{
    int values[] = {counts->fresh, counts->learning, counts->due};
    for (int j = 0; j < 3; ++j) {
        char value[16];
        if (values[j] > 999)
            strcpy(value, "999+");
        else
            snprintf(value, sizeof(value), "%d", values[j]);
        centered(columns[j], y, color, value);
    }
}

// Return the right boundary for header notices, before the count columns.
static int decks(void)
{
    const DeckList *list = &app.list;
    if (!list->size) {
        centered(240, 136, p.text, "No decks. Add .db files to Majime/db/");
        return HEADER_RIGHT;
    }
    static const char *titles[] = {"New", "Learn", "Due"};
    int columns[3];
    int right = count_columns(columns);
    for (int j = 0; j < 3; ++j)
        centered(columns[j], HEADER_CENTER, p.accent, titles[j]);
    int visible = list->size < DECK_ROWS ? list->size : DECK_ROWS;
    int height = visible * STEP - GAP;
    int top = BAR_HEIGHT + (MAIN_HEIGHT - height) / 2;
    for (int i = list->top; i < list->top + visible; ++i) {
        Deck *d = &app.decks[list->visible[i]];
        int y = top + (i - list->top) * STEP;
        int selected = i == list->cursor;
        unsigned color = selected ? p.selected : p.text;
        int row_left = 16 + (d->depth < 5 ? d->depth : 5) * DECK_INDENT;
        int x = row_left + 12 + list->has_branches * DECK_INDENT;
        if (d->counts.fresh || d->counts.learning || d->counts.due)
            accent_dot(row_left - 8, y + ROW_HEIGHT / 2);
        pill(row_left, y, 464 - row_left, ROW_HEIGHT, selected ? p.accent : p.panel);
        deck_name(d, x, y, right, color, 1);
        if (d->branch) {
            unsigned mark = selected ? p.selected : p.accent;
            int cx = x - 13, cy = y + ROW_HEIGHT / 2;
            rect(cx - 6, cy - 1, 12, 2, mark);
            if (!d->expanded)
                rect(cx - 1, cy - 6, 2, 12, mark);
        }
        draw_counts(&d->counts, columns, y + ROW_HEIGHT / 2, color);
    }
    if (list->size > DECK_ROWS)
        scrollbar(top, height, list->top,
                  list->size - DECK_ROWS, DECK_ROWS);
    return right;
}

static void detail(void)
{
    const Deck *d = &app.decks[app.index];
    int title = (BAR_HEIGHT + DETAIL_TOP) / 2;
    deck_name(d, 28, title - ROW_HEIGHT / 2, 452, p.text, 0);
    char value[16];

    row(DETAIL_TOP + START_STUDY * STEP, app.action == START_STUDY, "Study", NULL, 460);
    snprintf(value, sizeof(value), "%d", d->counts.limit);
    row(DETAIL_TOP + NEW_LIMIT * STEP, app.action == NEW_LIMIT, "New cards / day", value, 324);
    row(DETAIL_TOP + RANDOMIZE * STEP, app.action == RANDOMIZE,
        "Randomize card order", d->shuffle ? "On" : "Off", 324);
    row(DETAIL_TOP + PAUSE_DECK * STEP, app.action == PAUSE_DECK,
        "Pause", d->owner ? "On" : "Off", 324);
}

static void options(void)
{
    static const char *titles[] = {"Target retention", "Theme", "SFX", "Debug mode", "About"};
    static const char *const tips[SETTING_COUNT][2] = {
        [RETENTION] = {"Higher retention means more reviews."},
        [THEME] = {"Choose a colour theme."},
        [SFX] = {"Choose a SFX theme. Card audio stays on."},
        [DEBUG_MODE] = {"On: Use SELECT to view log and resource usage."},
        [ABOUT_ITEM] = {"Show the information."}
    };
    char retention[16];
    snprintf(retention, sizeof(retention), "%d%%", app.retention);
    const char *values[] = {retention, themes[app.theme].name, sfx_names[app.sfx],
                            app.debug ? "On" : "Off", NULL};
    for (int i = 0; i < SETTING_COUNT; ++i) {
        int right = 324;
        if ((i == THEME || i == SFX) && text_width(values[i]) > 122)
            right = 452 - GAP - text_width(values[i]);
        row(LIST_TOP + i * STEP, app.setting == i, titles[i], values[i], right);
    }
    int last_bottom = LIST_TOP + SETTING_COUNT * STEP - GAP;
    int lines = tips[app.setting][1] ? 2 : 1;
    int margin = (FOOTER_TOP - last_bottom - lines * CARD_LINE_HEIGHT) / 2;
    // The bitmap renderer places the 16 px glyph cell at label y minus 7.
    int y = last_bottom + margin + 7;
    for (int i = 0; i < lines; ++i)
        label(28, y + i * CARD_LINE_HEIGHT, p.text, tips[app.setting][i]);
}

static void about(void)
{
    static const char *lines[] = {
        "Version: " MAJIME_VERSION,
        "Authors: mitsuaki-41, Codex",
        "Scheduler: FSRS-6",
        "Day start: 04:00",
    };
    int count = sizeof(lines) / sizeof(lines[0]);
    int height = icon_about.height + GAP + count * CARD_LINE_HEIGHT;
    int top = BAR_HEIGHT + (MAIN_HEIGHT - height) / 2;
    pill(16, top - GAP, 448, height + 2 * GAP, p.panel);
    bitmap_icon(&icon_about, (480 - icon_about.width) / 2, top, 0xffffffffu,
                theme_about_palette(&p));
    top += icon_about.height + GAP;
    for (int i = 0; i < count; ++i)
        label(28, top + i * CARD_LINE_HEIGHT + CARD_LINE_HEIGHT / 2, p.text, lines[i]);
}

static unsigned char image[256 * 512 * 2] __attribute__((aligned(64)));
static Picture player;
static void picture(int id, int y)
{
    if (app.debug && player.id != id)
        reset_gif_stats();
    if (!picture_frame(&player, app.store.db, app.store.has_animations, id, frame_time, image,
                       app.debug ? sceKernelGetSystemTimeLow : NULL)) {
        label(20, y + IMAGE_HEIGHT / 2, p.text, "[Image unavailable]");
        return;
    }
    app.picture_next = player.next;
    if (app.debug && player.decoded) {
        app.gif_decoded = 1;
        app.gif_decode_us = player.decode_us;
    }
    sceGuEnable(GU_TEXTURE_2D);
    // present() writes back the complete cache before submitting this list.
    if (player.indexed) {
        bitmap_palette(image);
        sceGuTexMode(GU_PSM_T8, 0, 0, 0);
        sceGuTexImage(0, 512, 256, 512, image + PALETTE_BYTES);
    } else {
        sceGuTexMode(GU_PSM_4444, 0, 0, 0);
        sceGuTexImage(0, 512, 256, 512, image);
    }
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    typedef struct { short u, v, x, y, z; } Sprite;
    Sprite *v = sceGuGetMemory(2 * sizeof(Sprite));
    v[0] = (Sprite){0, 0, 16, y, 0};
    v[1] = (Sprite){448, IMAGE_HEIGHT, 464, y + IMAGE_HEIGHT, 0};
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, NULL, v);
    sceGuDisable(GU_TEXTURE_2D);
}

static float glyph_width(const char *glyph)
{
    return text_width(glyph);
}

// One offset per wrapped line, never more than one line per byte.
static uint16_t offsets[65536];
static int rows;
static uint8_t shaped_rows[65536 / 8];

static int is_shaped(int index)
{
    return shaped_rows[index / 8] & (1 << (index % 8));
}

static void layout_face(void)
{
    const char *base = app.card.face[app.side];
    const char *s = base;
    if (app.side) {
        // Older DBs often included {{FrontSide}} before the actual answer.
        const char *front = app.card.face[0];
        size_t len = strlen(front);
        if (len && !strncmp(front, s, len) && s[len] == '\n' && s[len + 1])
            s += len + 1;
    }
    rows = 0;
    memset(shaped_rows, 0, sizeof(shaped_rows));
    const char *paragraph = s;
    size_t total = strcspn(paragraph, "\n");
    int complex = font_flags_n(paragraph, total) & FONT_COMPLEX;
    while (*s) {
        if (s > paragraph + total) {
            paragraph = s;
            total = strcspn(paragraph, "\n");
            complex = font_flags_n(paragraph, total) & FONT_COMPLEX;
        }
        offsets[rows] = (uint16_t)(s - base);
        if (complex && *s != 31) {
            shaped_rows[rows / 8] |= 1 << (rows % 8);
            s = text_wrap(paragraph, total, s - paragraph, 430);
        } else {
            s = wrap_line(s, 430, glyph_width);
        }
        ++rows;
    }
    offsets[rows] = (uint16_t)(s - base);
    app.layout_dirty = 0;
}

static const char *line_at(int index)
{
    return app.card.face[app.side] + offsets[index];
}

// The importer reserves one line per formula. Keep a page of masks in
// display order so GIF updates and double-buffer redraws need no SQLite reads.
static unsigned char math_page[256][512] __attribute__((aligned(64)));
static int math_top = -1;

static int formula_size(const char *s, int *id, int *width, int *height)
{
    int length = 0;
    return sscanf(s + 1, "%9d:%3d:%3d%n", id, width, height, &length) == 3 &&
           (s[1 + length] == '\n' || s[1 + length] == '\0') &&
           *id > 0 && *width > 0 && *width <= 428 && *height > 0 && *height <= 148;
}

static int read_formula(int id, int width, int height, int offset)
{
    sqlite3_stmt *stmt = NULL;
    int ok = 0;
    if (sqlite3_prepare_v2(app.store.db,
            "SELECT data FROM media WHERE id=? AND kind='math8' AND length(data)=?",
            -1, &stmt, NULL) != SQLITE_OK)
        return 0;
    sqlite3_bind_int(stmt, 1, id);
    sqlite3_bind_int(stmt, 2, width * height);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char *mask = sqlite3_column_blob(stmt, 0);
        if (mask && sqlite3_column_bytes(stmt, 0) == width * height) {
            for (int row = 0; row < height; ++row)
                memcpy(math_page[offset + row], mask + row * width, width);
            ok = 1;
        }
    }
    sqlite3_finalize(stmt);
    return ok;
}

static int row_height(int index)
{
    if (*line_at(index) == 30) {
        int id, w, h;
        return formula_size(line_at(index), &id, &w, &h) ? h + 2 * MEDIA_MARGIN : CARD_LINE_HEIGHT;
    }
    return *line_at(index) == 31 ? IMAGE_ROW_HEIGHT : is_shaped(index) ? 24 : CARD_LINE_HEIGHT;
}

static int study(void)
{
    if (app.layout_dirty) {
        math_top = -1;
        layout_face();
    }
    int top = BAR_HEIGHT + GAP;
    int end = (app.side ? RATING_TOP : FOOTER_TOP) - GAP;
    int viewport = end - top;
    int last = rows, height = 0;
    while (last && height + row_height(last - 1) <= viewport)
        height += row_height(--last);

    if (app.scroll > last)
        app.scroll = last;
    app.bottom = app.scroll == last;

    int stop = app.scroll;
    height = 0;
    while (stop < rows && height + row_height(stop) <= viewport)
        height += row_height(stop++);
    int y = top + (viewport - height) / 2;
    const char *paragraph = NULL;
    size_t total = 0;
    int picture_visible = 0;
    int math_offset = 0, math_ok = 1;
    for (int i = app.scroll; i < stop; ++i) {
        int h = row_height(i);
        const char *s = line_at(i);
        if (*s == 30) {
            int id, width, height;
            if (formula_size(s, &id, &width, &height) && math_offset + height <= 256 &&
                (math_top == app.scroll || read_formula(id, width, height, math_offset))) {
                bitmap_formula(math_page, math_offset, y + MEDIA_MARGIN, width, height, p.text);
                math_offset += height;
            } else {
                label(20, y + h / 2, p.text, "[Formula unavailable]");
                math_ok = 0;
            }
        } else if (*s == 31) {
            picture_visible = 1;
            picture(atoi(s + 1), y + MEDIA_MARGIN);
        } else {
            size_t len = offsets[i + 1] - offsets[i];
            while (len && (s[len - 1] == '\n' || s[len - 1] == ' ' || s[len - 1] == '\t'))
                --len;
            if (is_shaped(i)) {
                if (!paragraph || s > paragraph + total) {
                    paragraph = s;
                    while (paragraph > line_at(0) && paragraph[-1] != '\n')
                        --paragraph;
                    total = strcspn(paragraph, "\n");
                }
                label_paragraph(20, y + h / 2, p.text, paragraph, total, s - paragraph, len, 430);
            } else {
                char line[LINE_BYTES + 1];
                memcpy(line, s, len);
                line[len] = 0;
                label(20, y + h / 2, p.text, line);
            }
        }
        y += h;
    }
    math_top = math_ok ? app.scroll : -1;
    if (!picture_visible && player.id)
        picture_reset(&player);
    if (last)
        scrollbar(top, viewport, app.scroll, last, viewport / CARD_LINE_HEIGHT);
    if (app.side) {
        for (int i = 0; i < 4; ++i) {
            int active = app.rating == AGAIN + i;
            int x = 16 + i * (448 + GAP) / 4;
            int width = 16 + (i + 1) * (448 + GAP) / 4 - GAP - x;
            pill(x, RATING_TOP, width, ROW_HEIGHT, active ? p.accent : p.panel);
            centered(x + width / 2, RATING_TOP + ROW_HEIGHT / 2,
                     active ? p.selected : p.text, app.rating_labels[i]);
        }
    }
    return last > 0;
}

enum { NAV_MARGIN = 14, ICON_GAP = 6, SELECT_X = 372, SELECT_WIDTH = 58 };

static int nav_item(int x, const BitmapIcon *image, const char *text)
{
    bitmap_icon(image, x, FOOTER_CENTER - image->height / 2, p.accent, NULL);
    x += image->width + ICON_GAP;
    label(x, FOOTER_CENTER, p.text, text);
    return x + text_width(text) + NAV_MARGIN;
}

static void footer(int card_scrollable)
{
    const Deck *deck = !app.logs && app.scene == DECKS && app.index >= 0
                       ? &app.decks[app.index] : NULL;
    int card = app.scene == STUDY;
    int confirm = !app.logs && (app.scene == COMPLETE || app.scene == ABOUT);
    int settings = (app.scene == SETTINGS && app.setting != ABOUT_ITEM) ||
                   (app.scene == DETAIL && app.action != START_STUDY);
    int x = NAV_MARGIN;
    if (confirm)
        x = nav_item(x, app.scene == ABOUT ? &icon_cross : &icon_circle,
                     app.scene == ABOUT ? "Back" : "OK");
    else if (app.logs || card_scrollable)
        x = nav_item(x, &icon_vertical, "Scroll");
    else if (!card)
        x = nav_item(x, &icon_vertical, "Move");
    if (deck && (deck->branch || deck->depth)) {
        int expand = deck->branch && !deck->expanded;
        x = nav_item(x, expand ? &icon_right : &icon_left,
                     expand ? "Expand" : deck->expanded ? "Collapse" : "Parent");
    } else if (!app.logs && app.scene == SETTINGS && app.setting == DEBUG_MODE) {
        x = nav_item(x, app.debug ? &icon_right : &icon_left, app.debug ? "Off" : "On");
    } else if (!app.logs && app.scene == DETAIL && app.action == RANDOMIZE) {
        int on = app.decks[app.index].shuffle;
        x = nav_item(x, on ? &icon_left : &icon_right, on ? "Sequential" : "Randomize");
    } else if (!app.logs && app.scene == DETAIL && app.action == PAUSE_DECK) {
        int paused = app.decks[app.index].owner != 0;
        x = nav_item(x, paused ? &icon_right : &icon_left, paused ? "Unpause" : "Pause");
    } else if (app.logs || settings || (card && app.side)) {
        x = nav_item(x, &icon_horizontal, app.logs ? "Page" : settings ? "Change" : "Rate");
    }
    if (!app.logs && !settings && !confirm)
        x = nav_item(x, &icon_circle, card ? (app.side ? "Save" : "Show") : "Open");
    if (!app.logs && !confirm && app.scene != HOME)
        x = nav_item(x, &icon_cross, "Back");
    if (!app.logs && card && app.card.audio[app.side])
        nav_item(x, &icon_triangle, "Play");

    if (!app.debug)
        return;
    pill(SELECT_X, FOOTER_CENTER - 9, SELECT_WIDTH, 18, p.accent);
    centered(SELECT_X + SELECT_WIDTH / 2, FOOTER_CENTER, p.selected, "SELECT");
    label(SELECT_X + SELECT_WIDTH + ICON_GAP, FOOTER_CENTER, p.text,
          app.logs ? "Close" : "Log");
}

static void log_view(void)
{
    int divider = BAR_HEIGHT + ROW_HEIGHT;
    int area_top = divider + 1;
    int height = LOG_ROWS * LOG_HEIGHT;
    int top = area_top + (FOOTER_TOP - area_top - height) / 2;
    int size = logged < LINES ? logged : LINES;
    int last = size > LOG_ROWS ? size - LOG_ROWS : 0;
    int first = logged - size + last - app.offset;
    char gif[64];
    if (gif_stats(gif, sizeof(gif)))
        label(HEADER_RIGHT - text_width(gif), HEADER_CENTER, p.accent, gif);
    label(16, BAR_HEIGHT + ROW_HEIGHT / 2, p.accent, metrics);
    rect(16, divider, 448, 1, p.accent);
    sceGuScissor(16, top, 448, height);
    for (int i = 0; i < LOG_ROWS && i < size; ++i)
        label(16, top + LOG_HEIGHT / 2 + i * LOG_HEIGHT, p.text,
              entries[(first + i) % LINES]);
    sceGuScissor(0, 0, 480, 272);
    if (last)
        scrollbar(top, height, last - app.offset, last, LOG_ROWS);
}

static void header_status(int right)
{
    if (app.scene == DETAIL || app.scene == STUDY) {
        int columns[3];
        right = count_columns(columns);
        draw_counts(&app.decks[app.index].counts, columns, HEADER_CENTER, p.accent);
        for (int j = 1; j < 3; ++j)
            centered((columns[j - 1] + columns[j]) / 2, HEADER_CENTER, p.text, "+");
    }
    if (notice_visible(frame_time)) {
        int left = HEADER_LEFT + text_width(header_title) + GAP;
        int x = right - GAP - text_width(app.notice);
        if (x > NOTICE_X)
            x = NOTICE_X;
        if (x < left)
            x = left;
        if (x >= right)
            return;
        sceGuScissor(x, 0, right - x, BAR_HEIGHT);
        label(x, HEADER_CENTER, p.accent, app.notice);
        sceGuScissor(0, 0, 480, 272);
    }
}

void draw(void)
{
    bitmap_begin();
    frame_time = sceKernelGetSystemTimeWide();
    app.picture_next = 0;
    app.gif_decoded = 0;
    if (app.scene != STUDY || app.layout_dirty)
        picture_reset(&player);
    if (!app.marquee_next)
        marquee_start = frame_time;
    app.marquee_next = 0;
    p = themes[app.theme].colors;
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuScissor(0, 0, 480, 272);
    // GU_SEND has its own scissor state, separate from GU_DIRECT at startup.
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuClearColor(p.bg);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    rect(0, 0, 480, BAR_HEIGHT, p.panel);
    rect(0, BAR_HEIGHT - 1, 480, 1, p.accent);
    rect(0, FOOTER_TOP, 480, BAR_HEIGHT, p.panel);
    rect(0, FOOTER_TOP, 480, 1, p.accent);
    label(HEADER_LEFT, HEADER_CENTER, p.text, header_title);
    int card_scrollable = 0;
    if (app.logs) {
        log_view();
    } else {
        int notice_right = HEADER_RIGHT;
        switch (app.scene) {
        case HOME:
            home();
            break;
        case DECKS:
            notice_right = decks();
            break;
        case DETAIL:
            detail();
            break;
        case SETTINGS:
            options();
            break;
        case ABOUT:
            about();
            break;
        case STUDY:
            card_scrollable = study();
            break;
        case COMPLETE:
            centered(240, 136, p.accent, "Done.");
            break;
        }
        if (app.debug && !player.cache)
            reset_gif_stats();
        header_status(notice_right);
    }
    footer(card_scrollable);
}
