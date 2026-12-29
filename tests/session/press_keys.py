"""Types on the hidden display through mutter's remote desktop interface.

check_keys.py knows what should arrive. Codes are Linux evdev key codes.
"""

import time

from gi.repository import Gio, GLib

NAME = "org.gnome.Mutter.RemoteDesktop"
A, B, G, L, Q, W = 30, 48, 34, 38, 16, 17
CTRL, ALT, SHIFT, SUPER, TAB, F4 = 29, 56, 42, 125, 15, 62

bus = Gio.bus_get_sync(Gio.BusType.SESSION)


def call(path, interface, method, args=None):
    return bus.call_sync(NAME, path, interface, method, args, None, 0, 5000, None)


session = call("/org/gnome/Mutter/RemoteDesktop", NAME, "CreateSession").unpack()[0]
call(session, NAME + ".Session", "Start")


def key(code, down):
    call(session, NAME + ".Session", "NotifyKeyboardKeycode", GLib.Variant("(ub)", (code, down)))
    time.sleep(0.01)


def tap(*codes):
    for code in codes:
        key(code, True)
    for code in reversed(codes):
        key(code, False)


# The compositor announces its keyboard on the first event, which is lost.
tap(A)
time.sleep(0.5)

for code in [*range(1, 84), 86, 87, 88, *range(96, 101), *range(102, 112), 119, 125, 126, 127]:
    tap(code)
tap(ALT, TAB)
tap(SUPER)
tap(SUPER, L)
tap(ALT, F4)

tap(CTRL, ALT, SHIFT, G)  # give the keyboard back
tap(A)  # stays here
tap(CTRL, ALT, SHIFT, G)  # and take it again
tap(B)

key(W, True)  # still held when quitting
for code in (CTRL, ALT, SHIFT, Q):
    key(code, True)
time.sleep(0.3)
