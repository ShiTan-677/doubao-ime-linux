#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Check the update check against fake GitHub answers: a newer release, the
same release, an unreachable server, the one-day cache, install.sh --check and
the 关于 page of the settings window.

Needs no Fcitx5 and no network:
    dbus-run-session -- xvfb-run -a python3 tests/update_check.py
"""
import importlib.machinery
import importlib.util
import json
import os
import subprocess
import sys
import tempfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SETTINGS = os.path.join(REPO, "settings", "doubao-ime-settings")
failures = 0


def check(name, ok, detail=""):
    global failures
    failures += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {name}{': ' + detail if detail else ''}")


def release(path, tag, body="修复了若干问题\n\n- 详细说明"):
    with open(path, "w") as f:
        json.dump({"tag_name": tag, "body": body, "html_url": f"https://example.invalid/{tag}"}, f)
    return "file://" + path


def walk_labels(widget):
    from gi.repository import Gtk
    if isinstance(widget, Gtk.Label):
        yield widget
    child = widget.get_first_child()
    while child:
        yield from walk_labels(child)
        child = child.get_next_sibling()


def command(args, env):
    return subprocess.run(args, env={**os.environ, **env}, capture_output=True, text=True, timeout=60)


def main():
    tmp = tempfile.mkdtemp()
    base = {"XDG_CACHE_HOME": os.path.join(tmp, "cache"), "XDG_CONFIG_HOME": os.path.join(tmp, "config"),
            "DOUBAO_CURRENT_VERSION": "0.4.0"}
    newer = release(os.path.join(tmp, "newer.json"), "v0.5.0")
    same = release(os.path.join(tmp, "same.json"), "v0.4.0")
    down = "http://127.0.0.1:9/releases/latest"

    out = command([sys.executable, SETTINGS, "--check-update"], {**base, "DOUBAO_UPDATE_URL": newer})
    check("a newer release is reported", out.returncode == 10 and "0.5.0" in out.stdout, out.stdout.strip())
    out = command([sys.executable, SETTINGS, "--check-update"], {**base, "DOUBAO_UPDATE_URL": same})
    check("the same release is up to date", out.returncode == 0, out.stdout.strip())
    out = command([sys.executable, SETTINGS, "--check-update"],
                  {**base, "DOUBAO_UPDATE_URL": newer, "DOUBAO_CURRENT_VERSION": "0.10.0"})
    check("versions compare as numbers, not text", out.returncode == 0, out.stdout.strip())
    out = command([sys.executable, SETTINGS, "--check-update"],
                  {**base, "DOUBAO_UPDATE_URL": down, "XDG_CACHE_HOME": os.path.join(tmp, "empty")})
    check("an unreachable server is reported, not fatal", out.returncode == 1, out.stderr.strip())
    out = command([os.path.join(REPO, "install.sh"), "--check"], {**base, "DOUBAO_UPDATE_URL": newer})
    check("install.sh --check reports a newer release", out.returncode == 10 and "0.5.0" in out.stdout,
          out.stdout.strip() + out.stderr.strip())

    os.environ.update(base)
    os.environ["DOUBAO_UPDATE_URL"] = newer
    os.environ["DOUBAO_NO_UPDATE_CHECK"] = "1"
    loader = importlib.machinery.SourceFileLoader("doubao_ime_settings", SETTINGS)
    spec = importlib.util.spec_from_loader(loader.name, loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)

    # The window's own check: within a day it does not ask again.
    current, found, ok = module.check_update(force=True)
    check("check_update finds the newer release", ok and found and found["tag"] == "v0.5.0")
    release(os.path.join(tmp, "newer.json"), "v0.6.0")
    _, cached, _ = module.check_update()
    check("a check within a day reuses the last answer", cached and cached["tag"] == "v0.5.0")
    _, fresh, _ = module.check_update(force=True)
    check("checking by hand asks again", fresh and fresh["tag"] == "v0.6.0")
    os.rename(os.path.join(tmp, "newer.json"), os.path.join(tmp, "gone.json"))
    _, kept, ok = module.check_update(force=True)
    check("a failed check is silent and keeps the last answer", not ok and kept and kept["tag"] == "v0.6.0")
    os.rename(os.path.join(tmp, "gone.json"), os.path.join(tmp, "newer.json"))

    # 立即更新 runs install.sh from the checkout recorded in engine.env.
    checkout = os.path.join(tmp, "my repo")
    os.makedirs(os.path.join(checkout, ".git"))
    open(os.path.join(checkout, "install.sh"), "w").close()
    os.makedirs(module.CONFIG)
    quoted = command(["bash", "-c", 'printf %q "$1"', "_", checkout], {}).stdout
    with open(os.path.join(module.CONFIG, "engine.env"), "w") as f:
        f.write(f"DOUBAO_ENGINE_VERSION=v1\nDOUBAO_SOURCE={quoted}\n")
    check("the recorded checkout is found, even with a space", module.install_source() == checkout,
          str(module.install_source()))

    from gi.repository import Adw, GLib

    class NoFcitx(module.Fcitx):
        """Answers as if Fcitx5 were not running, without D-Bus activating it."""

        def get(self, uri):
            return None

    module.Fcitx = NoFcitx
    module.vinput = lambda *args: None
    app = Adw.Application(application_id="io.github.shitan677.DoubaoImeSettings.UpdateTest")
    app.register(None)
    window = module.SettingsWindow(app)
    window.show_update("0.4.0", found, True)
    check("the 关于 page names the new version", "0.5.0" in window.update_row.get_title(),
          window.update_row.get_title())
    check("the 关于 page shows the first line of the notes",
          window.update_row.get_subtitle() == "修复了若干问题", window.update_row.get_subtitle())
    check("立即更新 and 更新说明 appear", window.update_now.get_visible() and window.update_notes.get_visible())
    check("the 关于 tab asks for attention",
          window.stack.get_page(window.stack.get_child_by_name("about")).get_needs_attention())
    window.show_update("0.4.0", None, True, manual=True)
    check("up to date hides the update buttons", not window.update_now.get_visible()
          and window.update_row.get_subtitle() == "已是最新版本")
    window.show_update("0.4.0", None, False, manual=True)
    check("a failed manual check says so", "GitHub" in window.update_row.get_subtitle())

    # After an update the window, still open, shows the new version when it
    # comes back to the front, and drops the 发现新版本 row.
    def settle():
        import time
        end = time.monotonic() + 3
        while time.monotonic() < end:
            GLib.MainContext.default().iteration(False)
            time.sleep(0.01)

    del os.environ["DOUBAO_NO_UPDATE_CHECK"]
    os.environ["DOUBAO_CURRENT_VERSION"] = "0.4.0"
    window.reload()
    settle()
    check("coming back to the window shows a newer release",
          window.update_now.get_visible() and "0.6.0" in window.update_row.get_title(),
          window.update_row.get_title())
    os.environ["DOUBAO_CURRENT_VERSION"] = "0.6.0"
    window.reload()
    settle()
    check("after updating, the window shows the new version", window.version_label.get_label() == "0.6.0",
          window.version_label.get_label())
    check("after updating, 发现新版本 goes away",
          not window.update_now.get_visible() and window.update_row.get_title() == "检查更新",
          window.update_row.get_title())
    os.environ["DOUBAO_CURRENT_VERSION"] = "0.7.1"
    window.stack.set_visible_child_name("voice")
    window.stack.set_visible_child_name("about")
    settle()
    check("opening the 关于 page reads the version again", window.version_label.get_label() == "0.7.1",
          window.version_label.get_label())
    os.environ["DOUBAO_NO_UPDATE_CHECK"] = "1"
    os.environ["DOUBAO_CURRENT_VERSION"] = "0.4.0"

    # 立即更新 opens a confirmation that works on libadwaita 1.1 (Ubuntu 22.04),
    # and its buttons do what they say.
    def buttons(widget):
        from gi.repository import Gtk
        if isinstance(widget, Gtk.Button):
            yield widget
        child = widget.get_first_child()
        while child:
            yield from buttons(child)
            child = child.get_next_sibling()

    def pump():
        for _ in range(20):
            GLib.MainContext.default().iteration(False)

    window.show_update("0.4.0", found, True)
    started = []
    window.run_upgrade = lambda source: started.append(source)
    dialog = window.confirm_upgrade()
    pump()
    labels = [b.get_label() for b in buttons(dialog)]
    check("立即更新 opens a confirmation", dialog is not None and dialog.get_visible(), str(labels))
    check("the confirmation names the download and the restart",
          "450 MB" in "".join(l.get_label() for l in walk_labels(dialog)) if dialog else False)
    next(b for b in buttons(dialog) if b.get_label() == "取消").emit("clicked")
    pump()
    check("取消 closes it without updating", not dialog.get_visible() and not started)
    dialog = window.confirm_upgrade()
    pump()
    next(b for b in buttons(dialog) if b.get_label() == "在终端中更新").emit("clicked")
    pump()
    check("在终端中更新 starts the update from the checkout", started == [checkout], str(started))
    launched = []
    real_popen, real_which = module.subprocess.Popen, module.shutil.which
    try:
        module.shutil.which = lambda name: f"/usr/bin/{name}" if name == "gnome-terminal" else None
        module.subprocess.Popen = lambda args, **kw: launched.append(args)
        module.SettingsWindow.run_upgrade(window, checkout)
    finally:
        module.subprocess.Popen, module.shutil.which = real_popen, real_which
    check("run_upgrade skips duplicate install.sh prompts with --yes",
          bool(launched) and "./install.sh --yes" in launched[0][-1], str(launched))
    os.remove(os.path.join(module.CONFIG, "engine.env"))
    dialog = window.confirm_upgrade()
    pump()
    labels = [b.get_label() for b in buttons(dialog)]
    check("without a recorded checkout it only explains", labels == ["知道了"], str(labels))
    dialog.close()

    # Voice keycaps record a key in place instead of opening Fcitx5's home page.
    check("a lone right Alt is taken on release", module.key_name("Alt_R", released=True) == "Alt_R")
    check("a modifier press alone keeps waiting", module.key_name("Control_R") is None)
    check("a key with modifiers is named like Fcitx5", module.key_name("space", ["Control"]) == "Control+space")
    check("a plain key is taken on press", module.key_name("F9") == "F9")
    check("a modifier released after a combination is not taken twice",
          module.key_name("ISO_Level3_Shift", released=True) is None)

    class FakeFcitx(NoFcitx):
        values = {module.VINPUT_URI: {"TriggerMode": "Both", "TriggerKey": {"0": "Alt_R", "1": "F9"},
                                      "CommandKeys": {"0": "Control_R"}, "MenuKey": {"0": "Shift_R"}}}

        def get(self, uri):
            import copy
            return copy.deepcopy(self.values.get(uri))

        def set(self, uri, values):
            self.values[uri] = values

    window.fcitx = FakeFcitx()
    window.reload()
    check("the keycap shows the current key", window.trigger_caps[0].get_label() == "右 Alt",
          window.trigger_caps[0].get_label())
    recorder = window.change_voice_key("TriggerKey", "语音输入快捷键")
    pump()
    check("clicking a keycap opens the key recorder", recorder.get_visible())
    recorder.finish("Control_R")
    pump()
    keys = FakeFcitx.values[module.VINPUT_URI]["TriggerKey"]
    check("the recorded key is saved to vinput", keys.get("0") == "Control_R", str(keys))
    check("other keys in the list are kept", keys.get("1") == "F9", str(keys))
    check("the mode keycaps show the new key", all(c.get_label() == "右 Ctrl" for c in window.trigger_caps))
    check("the key list shows the new key and the kept one", window.trigger_keys.get_label() == "右 Ctrl、F9",
          window.trigger_keys.get_label())
    recorder = window.change_voice_key("MenuKey", "命令面板快捷键")
    pump()
    recorder.close()
    pump()
    check("closing the recorder changes nothing", FakeFcitx.values[module.VINPUT_URI]["MenuKey"] == {"0": "Shift_R"})
    # Every Adw.ActionRow in a Card must live inside a Gtk.ListBox so focusing
    # it never logs gtk_list_box_row_grab_focus criticals.
    from gi.repository import Gtk

    def walk_rows(widget):
        if isinstance(widget, Gtk.ListBoxRow):
            yield widget
        child = widget.get_first_child()
        while child:
            yield from walk_rows(child)
            child = child.get_next_sibling()

    rows = list(walk_rows(window))
    check("all card rows sit inside a Gtk.ListBox",
          bool(rows) and all(isinstance(r.get_parent(), Gtk.ListBox) for r in rows),
          f"{len(rows)} rows")
    window.stack.set_visible_child_name("about")
    window.present()
    pump()
    window.update_row.grab_focus()
    pump()

    window.destroy()
    GLib.MainContext.default().iteration(False)

    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
