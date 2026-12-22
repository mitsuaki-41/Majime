#include "fsrs.h"
#include <math.h>

// FSRS-6 default weights, calibrated at 90% recall. No interval fuzz.
// https://github.com/open-spaced-repetition/fsrs4anki/wiki/The-Algorithm
static const double w[] = {
    0.212, 1.2931, 2.3065, 8.2956, 6.4133, 0.8334, 3.0194, 0.001,
    1.8722, 0.1666, 0.796, 1.4835, 0.0614, 0.2629, 1.6483, 0.6014,
    1.8729, 0.5425, 0.0912, 0.0658, 0.1542
};

static double initial_difficulty(int rating)
{
    return w[4] + 1 - exp(w[5] * (rating - 1));
}

static double stability(double s, double d, int days, int rating)
{
    if (days <= 0) {
        double factor = exp(w[17] * (rating - GOOD + w[18])) * pow(s, -w[19]);
        return s * (rating == AGAIN ? factor : fmax(1, factor));
    }
    double factor = pow(0.9, -1 / w[20]) - 1;
    double r = pow(1 + factor * days / s, -w[20]);
    if (rating == AGAIN) {
        double forgotten = w[11] * pow(d, -w[12]) * (pow(s + 1, w[13]) - 1)
                           * exp(w[14] * (1 - r));
        return fmin(forgotten, s / exp(w[17] * w[18]));
    }
    double multiplier = rating == HARD ? w[15] : rating == EASY ? w[16] : 1;
    return s * (1 + exp(w[8]) * (11 - d) * pow(s, -w[9])
                * (exp(w[10] * (1 - r)) - 1) * multiplier);
}

Memory schedule(Memory old, int rating, int64_t now, int retention)
{
    Memory next = {.last = now, .state = REVIEW};
    double d = old.difficulty;
    if (old.state == NEW_CARD) {
        next.stability = w[rating - 1];
        d = initial_difficulty(rating);
    } else {
        int days = study_day(now) - study_day(old.last);
        next.stability = fmax(0.001, stability(old.stability, d, days, rating));
        d -= w[6] * (rating - GOOD) * (10 - d) / 9;
        d = w[7] * initial_difficulty(EASY) + (1 - w[7]) * d;
    }
    next.difficulty = fmin(10, fmax(1, d));

    // Learning steps 1m, 10m. Relearning step 10m.
    int seconds = 0;
    if (old.state <= LEARN_TWO && rating != EASY) {
        if (rating == AGAIN) {
            next.state = LEARN_ONE;
            seconds = 60;
        } else if (rating == HARD || old.state != LEARN_TWO) {
            next.state = rating == HARD && old.state != LEARN_TWO ? LEARN_ONE : LEARN_TWO;
            seconds = next.state == LEARN_ONE ? 330 : 600;
        }
    } else if (rating == AGAIN || (old.state == RELEARN && rating == HARD)) {
        next.state = RELEARN;
        seconds = rating == AGAIN ? 600 : 900;
    }
    // Invert the forgetting curve at the requested probability. The model's
    // definition of stability stays anchored at 90%, independent of this goal.
    double days = next.stability;
    if (!seconds && retention != 90) {
        double exponent = -1 / w[20];
        days *= (pow(retention / 100.0, exponent) - 1) / (pow(0.9, exponent) - 1);
    }
    int interval = (int)fmin(36500, fmax(1, round(days)));
    next.due = seconds ? now + seconds : day_start(study_day(now) + interval);
    return next;
}
