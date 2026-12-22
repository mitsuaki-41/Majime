#ifndef MAJIME_PAUSE_H
#define MAJIME_PAUSE_H

#include <stdint.h>

// Only elapsed study days count. Pre-existing overdue days stay overdue.
int64_t pause_days(int today, int paused_day);

#endif
