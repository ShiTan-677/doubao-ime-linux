#!/usr/bin/env python3
"""Launch pinned RE tools with per-project state and a reusable tool directory."""

import os
import shutil
import subprocess
import sys
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[1]


def main():
    if len(sys.argv) < 2:
        raise SystemExit("Usage: toolbox/run.py {java|ghidra|jadx|wine|mingw-gcc|innoextract|python|rea|powershell} [arguments]")
    root = Path(os.environ.get("RE_TOOLBOX_ROOT", str(PROJECT / ".tools/reverse"))).resolve()
    command = sys.argv[1]
    paths = {
        "java": "jdk-25.0.4.1+1/bin/java",
        "ghidra": "ghidra_12.1.4_PUBLIC/support/analyzeHeadless",
        "jadx": "jadx/bin/jadx",
        "wine": "wine/opt/wine-stable/bin/wine",
        "mingw-gcc": "mingw/usr/bin/x86_64-w64-mingw32-gcc-posix",
        "innoextract": "bin/innoextract",
        "powershell": "powershell-7.6.7/pwsh",
    }
    state = Path.cwd() / "local-analysis/tool-state" / command
    state.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    if command in {"java", "ghidra", "jadx"}:
        env["JAVA_HOME"] = str(root / "jdk-25.0.4.1+1")
        java_state = str(state).replace("\\", "\\\\").replace('"', '\\"')
        env["JAVA_TOOL_OPTIONS"] = f'-Duser.home="{java_state}"'
    if command == "jadx":
        env.update(JADX_CONFIG_DIR=str(state / "config"), JADX_CACHE_DIR=str(state / "cache"),
                   JADX_TMP_DIR=str(state / "tmp"))
    elif command == "wine":
        env["WINEPREFIX"] = str(state / "prefix")
        env["WINEDLLOVERRIDES"] = "mscoree,mshtml="
    elif command == "python":
        env["PYTHONPATH"] = str(root / "python")
    elif command == "powershell":
        env.update(POWERSHELL_TELEMETRY_OPTOUT="1", POWERSHELL_UPDATECHECK="Off",
                   XDG_CACHE_HOME=str(state / "cache"), XDG_CONFIG_HOME=str(state / "config"),
                   XDG_DATA_HOME=str(state / "data"))
    arguments = sys.argv[2:]
    if command == "python":
        executable = sys.executable
    elif command == "rea":
        dispatcher = root / "rea-6.5.0/node_modules/rea-agents/scripts/rea.mjs"
        if not dispatcher.is_file():
            raise SystemExit(f"Pinned REA not found: {dispatcher}; inspect toolbox/toolchain.lock.json")
        executable = shutil.which("node")
        if executable is None:
            raise SystemExit("REA requires a compatible Node.js runtime on PATH")
        env["JAVA_HOME"] = str(root / "jdk-25.0.4.1+1")
        env["GHIDRA_INSTALL_DIR"] = str(root / "ghidra_12.1.4_PUBLIC")
        arguments = [str(dispatcher), *arguments]
    elif command in paths:
        executable = str(root / paths[command])
        if not Path(executable).is_file():
            raise SystemExit(f"Pinned tool not found: {executable}; inspect toolbox/toolchain.lock.json")
    else:
        raise SystemExit(f"Unknown tool: {command}")
    raise SystemExit(subprocess.call([executable, *arguments], env=env))


if __name__ == "__main__":
    main()
