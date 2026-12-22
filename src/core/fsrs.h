#ifndef MAJIME_FSRS_H
#define MAJIME_FSRS_H
#include <stdint.h>

enum { MIN_RETENTION = 70, DEFAULT_RETENTION = 85, MAX_RETENTION = 99 };

enum State { NEW_CARD, LEARN_ONE, LEARN_TWO, REVIEW, RELEARN };
enum Rating { AGAIN = 1, HARD, GOOD, EASY };

typedef struct {
    double stability, difficulty;
    int64_t last, due;
    int state;
} Memory;

// Device-local civil seconds from 1970. Review dates start at 04:00.
static inline int study_day(int64_t now)
{
    return (int)((now - 14400) / 86400);
}

static inline int64_t day_start(int day)
{
    return (int64_t)day * 86400 + 14400;
}

Memory schedule(Memory old, int rating, int64_t now, int retention);
#endif
