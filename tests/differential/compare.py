"""Duplicate-preserving comparison with one-to-one tolerant floating-point matching."""
import math
from collections import defaultdict


def equal(a, b):
    if a is None or b is None:
        return a is b
    if isinstance(b, float):
        return (isinstance(a, (int, float)) and math.isfinite(a) and math.isfinite(b)
                and abs(a-b) <= 1e-9 + 1e-8 * max(abs(a), abs(b)))
    return type(a) is type(b) and a == b


def check(actual, expected, ordered):
    if len(actual) != len(expected):
        raise AssertionError(f"row counts {len(actual)} and {len(expected)}")

    def same(a, b):
        return len(a) == len(b) and all(equal(x, y) for x, y in zip(a, b))

    if ordered:
        for i, (a, b) in enumerate(zip(actual, expected)):
            if not same(a, b):
                raise AssertionError((i, a, b))
        return

    floats = {i for row in expected for i, x in enumerate(row) if isinstance(x, float)}

    def group(rows):
        result = defaultdict(list)
        for row in rows:
            key = tuple((i, x) for i, x in enumerate(row) if i not in floats or x is None)
            result[key].append(row)
        return result

    left, right = group(actual), group(expected)
    if left.keys() != right.keys():
        raise AssertionError("different exact keys or NULL positions")
    for key, aa in left.items():
        bb = right[key]
        if len(aa) != len(bb):
            raise AssertionError(("multiplicity", key))
        matches = {}

        def assign(i, seen):
            for j, row in enumerate(bb):
                if j not in seen and same(aa[i], row):
                    seen.add(j)
                    if j not in matches or assign(matches[j], seen):
                        matches[j] = i
                        return True
            return False

        if not all(assign(i, set()) for i in range(len(aa))):
            raise AssertionError(("unmatched", aa, bb))
