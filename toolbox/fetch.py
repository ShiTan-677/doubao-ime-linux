#!/usr/bin/env python3
"""Fetch a pinned tool archive, resume with bounded HTTP ranges, verify SHA-256.

No installer, postinstall script, hook, or target application is executed.
"""

import argparse
import hashlib
import json
import shutil
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def fetch(spec, cache, workers=6):
    url, size, expected = spec["url"], int(spec["size"]), spec["sha256"]
    parsed = urllib.parse.urlsplit(url)
    if parsed.scheme != "https" or len(expected) != 64 or size <= 0:
        raise ValueError("tool lock must provide HTTPS URL, size and SHA-256")
    name = Path(urllib.parse.unquote(parsed.path)).name
    if not name or name in {".", ".."}:
        raise ValueError("invalid archive filename")
    cache.mkdir(parents=True, exist_ok=True)
    archive = cache / name
    prefix = archive.stat().st_size if archive.exists() else 0
    if prefix == size and sha256(archive) == expected:
        return archive
    if prefix >= size:
        raise ValueError("existing archive fails its lock; preserve it and inspect before retrying")
    parts = cache / (name + ".parts")
    parts.mkdir(exist_ok=True)
    ranges = [(start, min(start + 8 * 1024 * 1024, size) - 1)
              for start in range(prefix, size, 8 * 1024 * 1024)]

    def get(bounds):
        start, end = bounds
        target = parts / f"{start:012d}.part"
        request = urllib.request.Request(url, headers={"Range": f"bytes={start}-{end}"})
        for attempt in range(3):
            try:
                with urllib.request.urlopen(request, timeout=45) as response:
                    if response.status != 206 or response.headers.get("Content-Range") != f"bytes {start}-{end}/{size}":
                        raise ValueError("publisher did not honor the requested range")
                    with target.open("wb") as output:
                        shutil.copyfileobj(response, output, length=1024 * 1024)
                if target.stat().st_size != end - start + 1:
                    raise ValueError("incomplete download range")
                return target
            except Exception:
                if attempt == 2:
                    raise

    with ThreadPoolExecutor(max_workers=workers) as executor:
        completed = list(executor.map(get, ranges))
    assembled = archive.with_suffix(archive.suffix + ".assembled")
    with assembled.open("wb") as output:
        if prefix:
            with archive.open("rb") as stream:
                shutil.copyfileobj(stream, output)
        for part in completed:
            with part.open("rb") as stream:
                shutil.copyfileobj(stream, output)
    if assembled.stat().st_size != size or sha256(assembled) != expected:
        raise ValueError("assembled archive does not match its publisher checksum")
    assembled.replace(archive)
    for part in completed:
        part.unlink()
    parts.rmdir()
    print(f"Verified {spec.get('name', name)}: {expected}", flush=True)
    return archive


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("spec", type=Path, help="JSON object with url, size and sha256")
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("--workers", type=int, default=6, choices=range(1, 9))
    args = parser.parse_args()
    print(fetch(json.loads(args.spec.read_text()), args.cache, args.workers))


if __name__ == "__main__":
    main()
