#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Type through a private Fcitx5 the way an application does, over D-Bus.

Run it inside its own session bus, with 豆包拼音 in the Fcitx5 profile:
    dbus-run-session -- python3 tests/fcitx_smoke.py
It starts fcitx5 itself and stops it at the end.
"""
import os
import subprocess
import sys
import time

from gi.repository import Gio, GLib

READY_TIMEOUT = 300  # the first start sets up a Wine prefix
PORTAL = "org.fcitx.Fcitx5"
IC = "org.fcitx.Fcitx.InputContext1"
KEYSYM = {" ": 0x20, ".": 0x2e, "\n": 0xff0d, "\x1b": 0xff1b}


def main():
    env = {k: v for k, v in os.environ.items() if k not in ("DISPLAY", "WAYLAND_DISPLAY")}
    fcitx = subprocess.Popen(["fcitx5"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        sys.exit(run())
    finally:
        fcitx.terminate()
        fcitx.wait(timeout=30)


def run():
    bus = Gio.bus_get_sync(Gio.BusType.SESSION)

    def call(path, iface, method, args=None, reply="()"):
        return bus.call_sync(PORTAL, path, iface, method, args, GLib.VariantType(reply),
                             Gio.DBusCallFlags.NONE, 10000, None).unpack()

    for _ in range(100):
        owner = bus.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                              "NameHasOwner", GLib.Variant("(s)", (PORTAL,)), GLib.VariantType("(b)"),
                              Gio.DBusCallFlags.NONE, 1000, None).unpack()[0]
        if owner:
            break
        time.sleep(0.1)
    else:
        print("FAIL: fcitx5 did not start")
        return 1

    path, _ = call("/org/freedesktop/portal/inputmethod", "org.fcitx.Fcitx.InputMethod1", "CreateInputContext",
                   GLib.Variant("(a(ss))", ([("program", "doubao-smoke-test")],)), "(oay)")
    events = []

    def on_signal(_connection, _sender, _path, _iface, name, params):
        values = params.unpack()
        if name == "CommitString":
            events.append(("commit", values[0]))
        elif name == "UpdateClientSideUI":
            events.append(("candidates", [text for _label, text in values[4]]))

    bus.signal_subscribe(PORTAL, IC, None, path, None, Gio.DBusSignalFlags.NONE, on_signal)
    call(path, IC, "SetCapability", GLib.Variant("(t)", ((1 << 1) | (1 << 4) | (1 << 39),)))
    call(path, IC, "FocusIn")
    call("/controller", "org.fcitx.Fcitx.Controller1", "SetCurrentIM", GLib.Variant("(s)", ("doubao",)))
    context = GLib.MainContext.default()

    def pump(seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            context.iteration(False)
            time.sleep(0.005)

    def press(ch):
        sym = KEYSYM.get(ch, ord(ch))
        for release in (False, True):
            call(path, IC, "ProcessKeyEvent", GLib.Variant("(uuubu)", (sym, 0, 0, release, 0)), "(b)")

    start = time.monotonic()
    while True:
        events.clear()
        press("a")
        pump(0.3)
        if any(kind == "candidates" and value for kind, value in events):
            press("\x1b")
            pump(0.3)
            break
        if time.monotonic() - start > READY_TIMEOUT:
            print("FAIL: the engine did not become ready")
            return 1
        time.sleep(2)
    print(f"engine ready after {time.monotonic() - start:.1f} s")

    failures = 0

    def check(name, keys, want):
        nonlocal failures
        events.clear()
        for ch in keys[:-1]:
            press(ch)
            pump(0.03)
        pump(0.3)
        shown = [value for kind, value in events if kind == "candidates"]
        expected = want(shown[-1]) if callable(want) else want
        events.clear()
        press(keys[-1])
        pump(0.5)
        got = [value for kind, value in events if kind == "commit"]
        ok = got == [expected]
        failures += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {name}: committed {got!r}, want {[expected]!r}")
        press("\x1b")
        pump(0.2)

    check("space commits the first candidate", "nihao ", "你好")
    check("enter commits the letters", "nihao\n", "nihao")
    check("a digit commits the shown candidate", "nihao4", lambda shown: shown[3])
    check("a digit after paging commits from that page", "nihao.1", lambda shown: shown[0])

    # A setting saved in Fcitx5 reaches the running engine without a restart.
    def emoji_shown(on):
        call("/controller", "org.fcitx.Fcitx.Controller1", "SetConfig",
             GLib.Variant("(sv)", ("fcitx://config/inputmethod/doubao",
                                   GLib.Variant("a{sv}", {"Emoji": GLib.Variant("s", str(on))}))))
        pump(0.5)
        events.clear()
        for ch in "haha":
            press(ch)
            pump(0.03)
        pump(0.3)
        shown = [value for kind, value in events if kind == "candidates"]
        press("\x1b")
        pump(0.2)
        return bool(shown) and "😃" in shown[-1]

    for on in (False, True):
        started = time.monotonic()
        got = emoji_shown(on)
        ok = got == on and time.monotonic() - started < 3
        failures += not ok
        print(f"{'ok  ' if ok else 'FAIL'} emoji {'on' if on else 'off'} in the settings applies at once: "
              f"emoji shown {got}, {time.monotonic() - started:.1f} s")
    call(path, IC, "DestroyIC")
    return 1 if failures else 0


if __name__ == "__main__":
    main()
