#ifndef MAJIME_CALENDAR_H
#define MAJIME_CALENDAR_H

#include <limits.h>
#include <stdlib.h>

typedef struct {
    int year, start, days, today;
    int totals[366];
    int quartiles[3];
    int quartiles_dirty;
} Calendar;

// Use the same local, 04:00-based day number as the scheduler.
static inline Calendar calendar_for(int day)
{
    Calendar c = {.year = 1970};
    for (;;) {
        int leap = c.year % 4 == 0 && (c.year % 100 != 0 || c.year % 400 == 0);
        c.days = 365 + leap;
        if (day < c.start + c.days)
            break;
        c.start += c.days;
        ++c.year;
    }
    c.today = day - c.start;
    return c;
}

// Merge all databases and live ratings without counting a day twice.
static inline void calendar_add(Calendar *c, int index, int count)
{
    if (index < 0 || index > c->today || count <= 0)
        return;
    if (count > INT_MAX - c->totals[index])
        count = INT_MAX - c->totals[index];
    c->totals[index] += count;
    c->quartiles_dirty = 1;
}

static inline int compare_day_totals(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b; // Both counts are non-negative.
}

static inline void calendar_update_quartiles(Calendar *c)
{
    int sorted[366], days = 0;
    for (int i = 0; i <= c->today; ++i)
        if (c->totals[i] > 0)
            sorted[days++] = c->totals[i];
    if (days) {
        qsort(sorted, days, sizeof(sorted[0]), compare_day_totals);
        // First value of each higher band. Tied days always share a color.
        for (int i = 1; i <= 3; ++i)
            c->quartiles[i - 1] = sorted[days * i / 4];
    }
    c->quartiles_dirty = 0;
}

static inline int calendar_level(Calendar *c, int index)
{
    int n = c->totals[index];
    if (!n)
        return 0;
    // Only the first active cell after a history change needs a new scale.
    if (c->quartiles_dirty)
        calendar_update_quartiles(c);
    return 1 + (n >= c->quartiles[0]) + (n >= c->quartiles[1]) + (n >= c->quartiles[2]);
}

#endif
