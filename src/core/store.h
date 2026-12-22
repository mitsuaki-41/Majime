#ifndef MAJIME_STORE_H
#define MAJIME_STORE_H
#include <sqlite3.h>
#include "fsrs.h"
#include "answers.h"
#include "calendar.h"

typedef struct {
    int id, revision, audio[2];
    Memory memory;
    char face[2][65536];
} Card;

typedef struct {
    int fresh, learning, due, limit, introduced;
} Counts;

enum { NEW_STEP = 6, DEFAULT_NEW = 6, MAX_NEW = 996 };
enum { NEW_BATCH = 12 };
enum { LEARN_AHEAD = 20 * 60 };
typedef struct {
    int ids[NEW_BATCH], size;
} NewBatch;

typedef struct {
    Counts counts;
    NewBatch fresh;
    int *mixed_ids;
    int slot, shuffled, uncached_due;
    int deck, changes, card, revision;
    int64_t as_of, expires;
} QueueCache;

typedef struct {
    sqlite3 *db;
    char uuid[33], error[64];
    QueueCache queue;
    AnswerLog answers;
    int has_shuffle, has_animations;
    uint32_t shuffle_seed;
} Store;

int store_open(Store *s, const char *path);
int store_close(Store *s);
int store_begin_study(Store *s);
int set_shuffle(Store *s, int deck, int enabled);
int set_new_limit(Store *s, int deck, int limit);
typedef void (*CountVisitor)(int deck, const Counts *counts, void *data);
int all_deck_counts(Store *s, int64_t now, CountVisitor visit, void *data, int64_t *expires);
int deck_counts(Store *s, int deck, int64_t now, Counts *counts);
int next_card(Store *s, int deck, int64_t now, Counts *counts, int previous, Card *card);
int save_rating(Store *s, const Card *card, int rating, int64_t now, int retention);
int set_pause(Store *s, int deck, int pause, int64_t now);
int still_current(Store *s, const Card *card);
int history(Store *s, Calendar *calendar);
#endif
