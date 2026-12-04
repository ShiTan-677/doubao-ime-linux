#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Start the installed engine host, type a few keys and check the results.

usage: engine_smoke.py [path to doubao-engine-host]

It expects the default settings (full pinyin). On a machine in use, point
XDG_CONFIG_HOME at a directory holding only doubao-ime-linux/engine.env and
DOUBAO_ENGINE_STATE at a scratch directory, so neither your settings nor
your engine data are involved.
"""
import json
import select
import subprocess
import sys
import time

HOST = sys.argv[1] if len(sys.argv) > 1 else "/usr/libexec/fcitx5-doubao/doubao-engine-host"
READY_TIMEOUT = 300  # the first start sets up a Wine prefix


def main():
    start = time.monotonic()
    host = subprocess.Popen([HOST], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)

    def readline(timeout):
        ready, _, _ = select.select([host.stdout], [], [], timeout)
        return host.stdout.readline() if ready else None

    while True:
        line = readline(max(0.0, READY_TIMEOUT - (time.monotonic() - start)))
        if not line:
            sys.exit(f"FAIL: the engine host did not become ready (exit code {host.poll()})")
        if '"event":"ready"' in line:
            break
    print(f"ready after {time.monotonic() - start:.1f} s")

    sequence = 0

    def request(operation):
        nonlocal sequence
        sequence += 1
        host.stdin.write(f"{sequence} {operation}\n")
        host.stdin.flush()
        while True:
            line = readline(30)
            if line is None or line == "":
                sys.exit(f"FAIL: no reply to {operation}")
            if line.startswith("{"):
                return json.loads(line)

    def type_keys(keys):
        reply = None
        for key in keys:
            reply = request(f"KEY {key} 0")
        return reply

    failures = 0

    def check(name, got, want):
        nonlocal failures
        ok = got == want
        failures += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {name}: got {got!r}, want {want!r}")

    request("FOCUS")
    letters = [ord(c) for c in "NIHAO"]
    reply = type_keys(letters)
    check("nihao shows candidates", reply["candidates_text"].split("\n")[0], "你好")
    check("nihao shows the composition", reply["preedit"].replace("'", ""), "nihao")
    check("space commits", type_keys([0x20])["commit"], "你好")
    type_keys(letters)
    check("enter commits the letters", type_keys([0x0D])["commit"], "nihao")
    type_keys(letters)
    candidates = request("READ")["candidates_text"].split("\n")
    selected = request("SELECT 3")
    # A single character covers only part of the letters; the rest stays composing.
    got = selected["commit"] or selected["preedit"][:len(candidates[3])]
    check("SELECT commits the chosen candidate", got, candidates[3])

    # Settings change in the running engine, through its settings pipe.
    def emoji_shown(on):
        reply = request("SETTINGS " + json.dumps({"keyboard": {
            "enableEmoji": on, "hasUserModifiedEmojiRecommendation": True}}))
        check(f"SETTINGS turns emoji {'on' if on else 'off'}", reply["ok"], True)
        request("RESET")
        shown = type_keys([ord(c) for c in "HAHA"])["candidates_text"].split("\n")
        request("RESET")
        return "😃" in shown

    check("haha offers no emoji with emoji off", emoji_shown(False), False)
    check("haha offers an emoji with emoji on", emoji_shown(True), True)

    host.stdin.write(f"{sequence + 1} QUIT\n")
    host.stdin.close()
    host.wait(timeout=60)
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
