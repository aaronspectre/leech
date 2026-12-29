"""Compares the keys stub_sender received with what press_keys.py typed."""

import re
import sys

# HID usages for evdev codes 1-83, 86-88, 96-100, 102-111, 119, 125-127.
USAGES = """
29 1e 1f 20 21 22 23 24 25 26 27 2d 2e 2a 2b 14 1a 08 15 17 1c 18 0c 12 13 2f 30 28 e0 04 16 07 09
0a 0b 0d 0e 0f 33 34 35 e1 31 1d 1b 06 19 05 11 10 36 37 38 e5 55 e2 2c 39 3a 3b 3c 3d 3e 3f 40 41
42 43 53 47 5f 60 61 56 5c 5d 5e 57 59 5a 5b 62 63 64 44 45 58 e4 54 46 e6 4a 52 4b 50 4f 4d 51 4e
49 4c 48 e3 e7 65
""".split()


def tap(*usages):
    return [f"{u} down" for u in usages] + [f"{u} up" for u in reversed(usages)]


CTRL, ALT, SHIFT, SUPER = "e0", "e2", "e1", "e3"
expected = [event for usage in USAGES for event in tap(usage)]
expected += tap(ALT, "2b") + tap(SUPER) + tap(SUPER, "0f") + tap(ALT, "3d")
expected += [f"{u} down" for u in (CTRL, ALT, SHIFT)] + ["released 3"]
expected += tap("05")
expected += [f"{u} down" for u in ("1a", CTRL, ALT, SHIFT)] + ["released 4"]

log = open(sys.argv[1]).read()
actual = [
    f"{m[1]} {m[2]}" if m[1] else f"released {m[3]}"
    for m in re.finditer(r"key 0x(\w\w) (down|up)|released (\d+) held", log)
]
for i, (want, got) in enumerate(zip(expected, actual)):
    if want != got:
        sys.exit(f"event {i}: expected {want!r}, got {got!r}")
if len(expected) != len(actual):
    sys.exit(f"expected {len(expected)} events, got {len(actual)}: {actual[len(expected):][:5]}")
print(f"{len(actual)} events as expected")
