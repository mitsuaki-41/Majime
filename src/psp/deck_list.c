#include "app.h"
#include "font.h"
#include <string.h>

// Scans can reorder databases. Preserve identity, not the row number.
typedef struct {
    char uuid[33];
    int id;
} DeckKey;

static DeckKey selected, expanded[MAX_DECKS];
static int expanded_count;

static DeckKey key(const Deck *d)
{
    DeckKey result = {.id = d->id};
    strcpy(result.uuid, d->uuid);
    return result;
}

static int matches(const DeckKey *k, const Deck *d)
{
    return k->id == d->id && !strcmp(k->uuid, d->uuid);
}

void deck_list_reset(void)
{
    app.index = -1;
    app.list.fonts = 0;
    app.list.cursor = app.list.top = app.list.size = app.list.has_branches = 0;
    app.action = START_STUDY;
    for (int i = 0; i < app.count; ++i)
        app.decks[i].expanded = 0;
}

void deck_list_snapshot(void)
{
    selected = app.index >= 0 && app.index < app.count ? key(&app.decks[app.index]) : (DeckKey){0};
    expanded_count = 0;
    for (int i = 0; i < app.count; ++i)
        if (app.decks[i].expanded)
            expanded[expanded_count++] = key(&app.decks[i]);
}

static void focus(int row)
{
    DeckList *list = &app.list;
    list->cursor = row;
    app.index = list->size ? list->visible[row] : -1;
    if (row < list->top)
        list->top = row;
    if (row >= list->top + DECK_ROWS)
        list->top = row - DECK_ROWS + 1;
    if (list->top + DECK_ROWS > list->size)
        list->top = list->size > DECK_ROWS ? list->size - DECK_ROWS : 0;
}

// Each package is ordered parent first with contiguous subtrees.
static void rebuild(void)
{
    DeckList *list = &app.list;
    list->size = 0;
    int row = 0;
    for (int i = 0; i < app.count;) {
        Deck *d = &app.decks[i];
        if (i == app.index)
            row = list->size;
        list->visible[list->size++] = i++;
        if (!d->expanded)
            while (i < app.count && app.decks[i].depth > d->depth)
                ++i;
    }
    focus(row);
}

int deck_list_restore(void)
{
    if (app.scene == HOME || app.scene == SETTINGS || app.scene == ABOUT) {
        deck_list_reset();
        return 0;
    }
    app.index = -1;
    app.list.has_branches = 0;
    app.list.fonts = 0;
    for (int i = 0; i < app.count; ++i) {
        Deck *d = &app.decks[i];
        app.list.fonts |= font_flags(d->name);
        d->branch = i + 1 < app.count && app.decks[i + 1].depth > d->depth;
        app.list.has_branches |= d->branch;
        d->expanded = 0;
        if (d->branch)
            for (int j = 0; j < expanded_count; ++j)
                if (matches(&expanded[j], d)) {
                    d->expanded = 1;
                    break;
                }
        if (matches(&selected, d))
            app.index = i;
    }
    int found = app.index >= 0;
    // A deck may have moved under a different parent while suspended.
    if (found) {
        int depth = app.decks[app.index].depth;
        for (int i = app.index - 1; i >= 0 && depth; --i)
            if (app.decks[i].depth < depth) {
                app.decks[i].expanded = 1;
                depth = app.decks[i].depth;
            }
    }
    rebuild();
    return found;
}

// A shallower row ends this sibling group. Skip expanded descendants.
static int sibling(int row, int depth, int step)
{
    const DeckList *list = &app.list;
    for (row += step; row >= 0 && row < list->size; row += step) {
        int next_depth = app.decks[list->visible[row]].depth;
        if (next_depth < depth)
            break;
        if (next_depth == depth)
            return row;
    }
    return -1;
}

int deck_list_move(int dx, int dy)
{
    DeckList *list = &app.list;
    if (!list->size)
        return 0;
    Deck *d = &app.decks[app.index];
    if (dy) {
        // Down on an open parent enters its first child.
        int row = dy > 0 && d->expanded ? list->cursor + 1 :
                  sibling(list->cursor, d->depth, dy);
        if (row < 0) {
            row = list->cursor;
            int next;
            while ((next = sibling(row, d->depth, -dy)) >= 0)
                row = next;
        }
        if (row == list->cursor)
            return 0;
        focus(row);
        return 1;
    }
    if (dx > 0 && d->branch && !d->expanded) {
        int old_size = list->size;
        d->expanded = 1;
        rebuild();
        // Show newly opened rows without scrolling their parent out of view.
        int end = list->cursor + 1 + list->size - old_size;
        if (end > list->top + DECK_ROWS)
            list->top = end - DECK_ROWS < list->cursor ? end - DECK_ROWS : list->cursor;
        return 1;
    }
    if (dx < 0 && d->expanded) {
        d->expanded = 0;
        rebuild();
        return 1;
    }
    if (dx < 0 && d->depth) {
        for (int row = list->cursor - 1; row >= 0; --row)
            if (app.decks[list->visible[row]].depth < d->depth) {
                focus(row);
                return 1;
            }
    }
    return 0;
}
