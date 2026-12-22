#include "pause.h"

int64_t pause_days(int today, int paused_day)
{
    return today > paused_day ? (int64_t)today - paused_day : 0;
}
