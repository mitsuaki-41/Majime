// Exercise the PSP study path on a disposable DB produced by majime-import.
#include "store.h"
#include <assert.h>
#include <string.h>

int main(int argc, char **argv)
{
    assert(argc == 2);
    Store s;
    Card card;
    Counts counts;
    int64_t now = day_start(21000) + 3600;
    assert(store_open(&s, argv[1]));
    assert(store_begin_study(&s));
    assert(next_card(&s, 1, now, &counts, 0, &card) == 1);
    assert(counts.fresh == 2 && !counts.learning && !counts.due);
    assert(!strcmp(card.face[0], "morning") && !strcmp(card.face[1], "朝"));
    assert(save_rating(&s, &card, GOOD, now, DEFAULT_RETENTION));
    assert(store_close(&s));

    assert(store_open(&s, argv[1]));
    assert(deck_counts(&s, 1, now, &counts));
    assert(counts.fresh == 1 && counts.learning == 1 && counts.introduced == 1);
    assert(store_close(&s));
    return 0;
}
