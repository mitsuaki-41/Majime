"""Timing, harmonic and gain choices shared by the four Majime SFX themes."""
from fractions import Fraction
from math import isqrt
from pathlib import Path
import re


def core_frequency():
    header = (Path(__file__).resolve().parents[1] / "src/core/frequency.h").read_text()
    parts = dict(re.findall(r"^#define CORE_FREQUENCY_(NUM|DEN) (\d+)$", header, re.M))
    return Fraction(int(parts["NUM"]), int(parts["DEN"]))


CORE_FREQUENCY = core_frequency()
PRIMES = tuple(n for n in range(2, 138) if all(n % k for k in range(2, isqrt(n) + 1)))


def allowed(n):
    if n < 1:
        return False
    for p in PRIMES:
        while n % p == 0:
            n //= p
    return n == 1


def nearest(x):
    """Nearest product of primes up to 137, allowing repeated factors."""
    if x == 0:
        return 0
    if x < 0:
        raise ValueError("expected a nonnegative parameter")
    lo = hi = max(1, round(x))
    while not allowed(lo):
        lo -= 1
    while not allowed(hi):
        hi += 1
    return lo if x - lo <= hi - x else hi


# Times are fractions of the beat, pitches are core harmonics, and
# dimensionless parameters are ratios between two harmonics.
CORE_PERIOD_MS = 1000 / CORE_FREQUENCY
STEP = CORE_PERIOD_MS * Fraction(103 * 3**3, 2**4 * 5**5)


def beat_ms(percent):
    return float(STEP * nearest(percent * 100) / 10000)


def harmonic_hz(target):
    return float(CORE_FREQUENCY * nearest(target / CORE_FREQUENCY))


def ratio(target):
    return nearest(target * 1000) / 1000
