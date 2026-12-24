"""Numbers out of an entity's text. Map makers type them by hand, and Source reads them like C's atof: as far as it is a number,
0 for the rest ("0," is 0, "-l536" is 0). A strict float() stopped whole maps over one such letter."""
import math, re
_NUM = re.compile(r"[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?")


def atof(s):
    m = _NUM.match(s.strip())
    v = float(m.group(0)) if m else 0.0
    return v if math.isfinite(v) else 0.0


def floats(text, n=3):
    """Exactly n numbers; what is missing is 0."""
    v = [atof(x) for x in str(text or "").replace(",", " ").split()[:n]]
    return v + [0.0] * (n - len(v))
