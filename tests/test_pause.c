#include <assert.h>
#include "pause.h"

int main(void)
{
    assert(pause_days(99, 100) == 0);
    assert(pause_days(100, 100) == 0);
    int64_t shift = pause_days(103, 100);
    assert(shift == 3);
    assert(97 + shift == 100);
    assert(100 + shift == 103);
    assert(105 + shift == 108);
    return 0;
}
