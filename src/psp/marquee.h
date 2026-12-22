#ifndef MAJIME_MARQUEE_H
#define MAJIME_MARQUEE_H

#include <stdint.h>

typedef struct {
    int offset;       // Pixels to the left of the viewport.
    int repeat;       // Start of the following copy, relative to the viewport.
    uint64_t delay;   // Microseconds until the next change, zero for static labels.
} Marquee;

static inline Marquee marquee_frame(int width, int viewport, uint64_t elapsed)
{
    if (width <= viewport)
        return (Marquee){0, viewport, 0};

    enum { GAP_PX = 24, PIXEL_US = 40000, HOLD_US = 1000000 };
    int stride = width + GAP_PX;
    uint64_t period = HOLD_US + (uint64_t)stride * PIXEL_US;
    uint64_t phase = elapsed % period;
    int offset = phase > HOLD_US ? (int)((phase - HOLD_US) / PIXEL_US) : 0;
    uint64_t next = HOLD_US + (uint64_t)(offset + 1) * PIXEL_US;
    return (Marquee){offset, stride - offset, next - phase};
}

#endif
