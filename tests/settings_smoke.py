#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Drive the settings window against a private Fcitx5 and check that it shares
the settings with Fcitx5, reaches the running engine and restores the user
dictionary.

Run it inside its own session bus and display, with 豆包拼音 in the Fcitx5
profile:
    dbus-run-session -- xvfb-run -a python3 tests/settings_smoke.py [path to doubao-ime-settings]
It starts fcitx5 itself and stops it at the end.
"""
import importlib.machinery
import importlib.util
import os
import subprocess
import sys
import time

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gio, GLib  # noqa: E402

SETTINGS = sys.argv[1] if len(sys.argv) > 1 else "/usr/bin/doubao-ime-settings"
READY_TIMEOUT = 300  # the first start sets up a Wine prefix
PORTAL = "org.fcitx.Fcitx5"
IC = "org.fcitx.Fcitx.InputContext1"


def load_window_module():
    loader = importlib.machinery.SourceFileLoader("doubao_ime_settings", SETTINGS)
    spec = importlib.util.spec_from_loader(loader.name, loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


def find_button(widget, label):
    from gi.repository import Gtk
    if isinstance(widget, Gtk.Button) and widget.get_label() == label:
        return widget
    child = widget.get_first_child()
    while child:
        found = find_button(child, label)
        if found:
            return found
        child = child.get_next_sibling()
    return None


def main():
    # Only the window needs the display; Fcitx5 runs without one, as in fcitx_smoke.py.
    env = {k: v for k, v in os.environ.items() if k not in ("DISPLAY", "WAYLAND_DISPLAY")}
    log = open("/tmp/settings-smoke-fcitx5.log", "w+")
    fcitx = subprocess.Popen(["fcitx5", "--disable=vinput"], env=env, stdout=log, stderr=subprocess.STDOUT)
    result = 1
    try:
        result = run()
    finally:
        fcitx.terminate()
        fcitx.wait(timeout=30)
        if result:
            log.seek(0)
            print("--- fcitx5 log ---")
            print(log.read()[-6000:])
    sys.exit(result)


def run():
    bus = Gio.bus_get_sync(Gio.BusType.SESSION)
    context = GLib.MainContext.default()

    def call(path, iface, method, args=None, reply="()"):
        return bus.call_sync(PORTAL, path, iface, method, args, GLib.VariantType(reply),
                             Gio.DBusCallFlags.NONE, 10000, None).unpack()

    def pump(seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            context.iteration(False)
            time.sleep(0.005)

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
                   GLib.Variant("(a(ss))", ([("program", "doubao-settings-test")],)), "(oay)")
    shown = []

    def on_signal(_connection, _sender, _path, _iface, name, params):
        if name == "UpdateClientSideUI":
            shown.append([text for _label, text in params.unpack()[4]])

    bus.signal_subscribe(PORTAL, IC, None, path, None, Gio.DBusSignalFlags.NONE, on_signal)
    call(path, IC, "SetCapability", GLib.Variant("(t)", ((1 << 1) | (1 << 4) | (1 << 39),)))
    call(path, IC, "FocusIn")
    call("/controller", "org.fcitx.Fcitx.Controller1", "SetCurrentIM", GLib.Variant("(s)", ("doubao",)))

    def press(sym):
        for release in (False, True):
            call(path, IC, "ProcessKeyEvent", GLib.Variant("(uuubu)", (sym, 0, 0, release, 0)), "(b)")

    def candidates(letters):
        shown.clear()
        for ch in letters:
            press(ord(ch))
            pump(0.03)
        pump(0.3)
        press(0xff1b)
        pump(0.2)
        return next((c for c in reversed(shown) if c), [])

    start = time.monotonic()
    while not candidates("a"):
        if time.monotonic() - start > READY_TIMEOUT:
            print("FAIL: the engine did not become ready")
            return 1
        time.sleep(2)
    print(f"engine ready after {time.monotonic() - start:.1f} s")

    failures = 0

    def check(name, ok, detail=""):
        nonlocal failures
        failures += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {name}{': ' + detail if detail else ''}")

    _, description = call("/controller", "org.fcitx.Fcitx.Controller1", "GetConfig",
                          GLib.Variant("(s)", ("fcitx://config/inputmethod/doubao",)), "(va(sa(sssva{sv})))")
    options = {item[0]: item for item in description[0][1]}
    external = options.get("SettingsWindow")
    check("the Fcitx5 page offers the settings window", bool(external) and external[1] == "External",
          str(external and external[4]))
    check("the Fcitx5 page shows nothing else", set(options) == {"SettingsWindow"}, str(sorted(options)))

    os.environ["DOUBAO_NO_UPDATE_CHECK"] = "1"  # tests/update_check.py covers it
    module = load_window_module()
    app = Adw.Application(application_id="io.github.shitan677.DoubaoImeSettings.Test")
    app.register(None)
    window = module.SettingsWindow(app)
    pump(0.5)
    fcitx = module.Fcitx()

    # The 模糊拼音 and 表情和颜文字设置 rows open their own sheets.
    for name, sheet in (("模糊拼音", window.fuzzy_sheet), ("表情和颜文字推荐", window.expression_sheet)):
        sheet.present()
        pump(0.3)
        check(f"the {name} sheet opens", sheet.dialog is not None)
        sheet.dialog.close()
        pump(0.2)

    # A switch in the window changes Fcitx5's settings and the running engine.
    window.emoji.set_active(False)
    pump(1.0)
    check("emoji off in the window is saved in Fcitx5", fcitx.get(module.DOUBAO_URI).get("Emoji") == "False")
    got = candidates("haha")
    check("emoji off in the window reaches the engine", got and "😃" not in got, str(got[:4]))
    window.emoji.set_active(True)
    pump(1.0)
    got = candidates("haha")
    check("emoji on in the window reaches the engine", "😃" in got, str(got[:4]))

    # A change made in Fcitx5 shows in the window.
    fcitx.update(module.DOUBAO_URI, ["Fuzzy", "L_N"], "True")
    window.reload()
    check("a change made in Fcitx5 shows in the window", window.fuzzy["L_N"].get_active())
    window.fuzzy["L_N"].set_active(False)
    pump(0.5)
    check("a fuzzy pinyin box writes the nested option",
          fcitx.get(module.DOUBAO_URI)["Fuzzy"].get("L_N") == "False")

    # Back up the user dictionary, change it, and restore the backup.
    dictionary = module.user_dict_dir()
    os.makedirs(dictionary, exist_ok=True)
    marker = os.path.join(dictionary, "settings-test-marker")
    window.backup()
    backups = sorted(f for f in os.listdir(module.BACKUPS) if f.endswith(".tar.gz"))
    check("backup writes an archive", bool(backups))
    with open(marker, "w") as f:
        f.write("added after the backup\n")
    time.sleep(1.1)  # backups are named by the second
    # Go through the confirmation, as a user would; it must open on Ubuntu
    # 22.04's libadwaita 1.1.
    dialog = window.choose_restore()
    pump(0.3)
    check("从备份恢复 opens its confirmation", dialog is not None and dialog.get_visible())
    restore_button = find_button(dialog, "恢复")
    check("the confirmation has a 恢复 button", restore_button is not None)
    restore_button.emit("clicked")
    start = time.monotonic()
    while os.path.exists(module.RESTORE) and time.monotonic() - start < 60:
        pump(0.5)
    check("restore is applied when the engine restarts", not os.path.exists(module.RESTORE))
    check("restore brings back the backed-up dictionary", not os.path.exists(marker))
    start = time.monotonic()
    while not candidates("nihao") and time.monotonic() - start < 60:
        time.sleep(1)
    check("the engine types again after the restore", candidates("nihao")[:1] == ["你好"])
    newest = sorted(f for f in os.listdir(module.BACKUPS) if f.endswith(".tar.gz"))
    check("restore first backs up the current dictionary", len(newest) == len(backups) + 1)

    window.destroy()
    call(path, IC, "DestroyIC")
    return 1 if failures else 0


if __name__ == "__main__":
    main()
