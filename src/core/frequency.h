#ifndef MAJIME_FREQUENCY_H
#define MAJIME_FREQUENCY_H

#include <stdint.h>

// Shared with tools/sfx_tuning.py. Keep the frequency in Hz as an exact ratio.
#define CORE_FREQUENCY_NUM 27
#define CORE_FREQUENCY_DEN 50

// Count in 1/CORE_FREQUENCY_NUM microseconds until the final deadline.
// 54 UI cycles then last exactly 100 seconds, even after missed frames.
enum {
    CORE_PERIOD_TICKS = 1000000 * CORE_FREQUENCY_DEN,
    UI_PERIOD_TICKS = CORE_PERIOD_TICKS
};

static inline unsigned ui_phase(uint64_t elapsed_us)
{
    return elapsed_us * CORE_FREQUENCY_NUM % UI_PERIOD_TICKS;
}

static inline unsigned delay_us(unsigned ticks)
{
    return (ticks + CORE_FREQUENCY_NUM - 1) / CORE_FREQUENCY_NUM;
}

#endif
