#!/usr/bin/env python3
"""Download the public packages linked by Doubao IME's official website.

This does not install or execute a package. Proprietary files stay in the
ignored local-samples directory; only download metadata is recorded in docs.
"""

import argparse
import hashlib
import json
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime
from pathlib import Path
from zoneinfo import ZoneInfo

ROOT = Path(__file__).resolve().parents[1]
API = "https://shurufa.doubao.com/api/v1/app/download_url?platform="


def download(platform):
    with urllib.request.urlopen(API + platform, timeout=30) as response:
        info = json.load(response)
    if info.get("code") != 0:
        raise RuntimeError(f"{platform}: official endpoint returned an error")
    release = info["data"]
    url = release.get("url")
    if not url:
        return {"platform": platform, "status": "no_public_package", "release": release}
    parsed = urllib.parse.urlsplit(url)
    if parsed.scheme != "https" or parsed.hostname != "lf-wave.doubaocdn.com":
        raise RuntimeError(f"{platform}: review new download host before continuing")
    name = Path(urllib.parse.unquote(parsed.path)).name
    if not name or name in {".", ".."}:
        raise ValueError("invalid package name")
    destination = ROOT / "local-samples" / platform / name
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = destination.with_suffix(destination.suffix + ".partial")
    digest = hashlib.sha256()
    size = 0
    request = urllib.request.Request(url, headers={"User-Agent": "Doubao-IME-local-research/1"})
    try:
        with urllib.request.urlopen(request, timeout=45) as response, temporary.open("wb") as output:
            if urllib.parse.urlsplit(response.url).hostname != parsed.hostname:
                raise RuntimeError("unexpected download redirect")
            expected = response.headers.get("Content-Length")
            while chunk := response.read(1024 * 1024):
                size += len(chunk)
                if size > 1024 * 1024 * 1024:
                    raise RuntimeError("package exceeds the 1 GiB research limit")
                digest.update(chunk)
                output.write(chunk)
            if expected is not None and size != int(expected):
                raise RuntimeError("incomplete download")
        temporary.replace(destination)
    finally:
        temporary.unlink(missing_ok=True)
    result = {
        "platform": platform,
        "status": "downloaded_not_executed",
        "source_page": "https://shurufa.doubao.com/pc",
        "source_api": API + platform,
        "release": release,
        "path": str(destination.relative_to(ROOT)),
        "size": size,
        "sha256": digest.hexdigest(),
        "accessed_at": datetime.now(ZoneInfo("Asia/Shanghai")).isoformat(),
    }
    print(f"{platform}: {size:,} bytes, SHA-256 {result['sha256']}", flush=True)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platforms", nargs="*", choices=("windows", "macos", "android", "ios"),
                        default=["windows", "macos", "android"])
    arguments = parser.parse_args()
    with ThreadPoolExecutor(max_workers=3) as executor:
        records = list(executor.map(download, arguments.platforms))
    target = ROOT / "local-samples/manifest.json"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(records, ensure_ascii=False, indent=2) + "\n")


if __name__ == "__main__":
    main()
