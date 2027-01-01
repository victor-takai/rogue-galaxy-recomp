"""The game's HD pictures: one file, textures/hd-art.zip, fetched after an install.

The pictures are not in this repository. config/hd-art.json says which file goes
with this version: its address, its size and its SHA-256. The game reads
textures/hd-art.zip before the player's own packs (src/texture_pack.cpp), which are
never touched. Install.bat, Update.bat and install.sh run `setup.py hd-art` once the
game is built and recorded as built, so nothing here can undo an install: without the
file the game draws the disc's pictures, and the next run of any of them tries again.
A file named textures/no-hd-art.txt keeps it from being fetched.
"""

from __future__ import annotations

import contextlib
import hashlib
import http.client
import json
import os
import re
import shutil
import sys
import time
import urllib.request
from pathlib import Path

CHUNK = 1 << 20
ATTEMPTS = 3
TIMEOUT = 30  # seconds without a byte
STALL = 60  # seconds in which less than STALL_BYTES is as good as nothing
STALL_BYTES = 2 << 20
LOCKED = 10  # seconds for an antivirus to let go of the finished file


class Interrupted(Exception):
    """Ctrl+C: the game is built all the same."""


class WrongFile(Exception):
    """The address holds another file: asking again would bring the same."""


def say(text: str) -> None:
    """print, whatever letters the console lacks."""
    encoding = sys.stdout.encoding or "ascii"
    print(text.encode(encoding, "backslashreplace").decode(encoding), flush=True)


def digest(path: Path) -> str:
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def load_source(root: Path) -> dict | None:
    """What config/hd-art.json names, or None while it names no address."""
    source = json.loads((root / "config" / "hd-art.json").read_text(encoding="utf-8"))
    address = os.environ.get("RG_HD_ART_URL") or source["url"]
    return {"url": address, "size": int(source["size"]), "sha256": source["sha256"].lower()} if address else None


def download(url: str, part: Path, size: int) -> bool:
    """url into part, going on from what an earlier try left: True when it did."""
    have = part.stat().st_size if part.is_file() else 0
    if have == size:  # whole, but it could not take its place (the game was open)
        return True
    if have > size:
        part.unlink()
        have = 0
    request = urllib.request.Request(url, headers={"User-Agent": "rogue-galaxy-recompiled"})
    if have:
        request.add_header("Range", f"bytes={have}-")
    with urllib.request.urlopen(request, timeout=TIMEOUT) as answer:
        if answer.status != 206:  # the server sends it from the start
            have = 0
        elif (start := re.match(r"bytes (\d+)-", answer.headers.get("Content-Range", ""))) and int(start[1]) != have:
            raise ConnectionError("the server went on from another place")
        if answer.length is not None and answer.length != size - have:
            raise WrongFile(f"the address holds a file of {(have + answer.length) / 1e6:.0f} MB, not this one")
        resumed = have > 0
        with part.open("ab" if resumed else "wb") as file:
            shown = since = time.monotonic()
            before = have
            while block := answer.read1(CHUNK):
                have += len(block)
                if have > size:
                    raise WrongFile("the address holds a larger file")
                file.write(block)
                now = time.monotonic()
                if now - since >= STALL:
                    if have - before < STALL_BYTES:
                        raise ConnectionError("the connection is too slow")
                    since, before = now, have
                if now - shown >= 5:
                    shown = now
                    say(f"   {have / 1e6:.0f} of {size / 1e6:.0f} MB")
    if have != size:
        raise ConnectionError(f"the connection ended at {have / 1e6:.0f} of {size / 1e6:.0f} MB")
    return resumed


def put(part: Path, target: Path) -> None:
    """part in target's place, waiting a little for a program that has one of them open."""
    until = time.monotonic() + LOCKED
    while True:
        try:
            os.replace(part, target)
            return
        except PermissionError:
            if time.monotonic() >= until:
                raise
            time.sleep(0.5)


@contextlib.contextmanager
def alone(root: Path):
    """One download at a time. On Linux the build container's can outlive the
    window it was started from; on Windows the installers' own lock is enough."""
    if os.name == "nt":
        yield
        return
    import fcntl

    (root / "build").mkdir(exist_ok=True)
    with (root / "build" / "hd-art.lock").open("w") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise OSError("another download of them is still running") from None
        yield


def fetch(root: Path) -> None:
    """textures/hd-art.zip as this version wants it; raises when it could not be had."""
    textures = root / "textures"
    # Explorer makes it no-hd-art.txt.txt while it hides the extensions.
    if any(textures.glob("no-hd-art*")):
        say("== the HD pictures are left out (textures/no-hd-art.txt)")
        return
    source = load_source(root)
    if source is None:
        say("== this version has no HD pictures to fetch")
        return
    target = textures / "hd-art.zip"
    part = textures / "hd-art.zip.part"
    size = source["size"]
    if target.is_file() and target.stat().st_size == size and digest(target) == source["sha256"]:
        say("== the HD pictures are here already")
        return
    say(f"== download the HD pictures ({size / 1e6:.0f} MB)\n"
        "   The game is built: closing this window now only leaves them for another time.")
    textures.mkdir(parents=True, exist_ok=True)
    left = size - (part.stat().st_size if part.is_file() else 0)
    if left > 0 and shutil.disk_usage(textures).free < left + (64 << 20):
        raise OSError("not enough room on the disk")
    for attempt in range(1, ATTEMPTS + 1):
        try:
            resumed = download(source["url"], part, size)
            if digest(part) == source["sha256"]:
                break
            part.unlink()
            if not resumed:
                raise WrongFile("the address holds another file")
            raise ConnectionError("the file arrived damaged")
        except (OSError, http.client.HTTPException) as error:
            if attempt == ATTEMPTS:
                raise
            say(f"   {error}; trying again")
            time.sleep(2)
    put(part, target)
    say("   in textures/hd-art.zip")


def fetch_or_say(root: Path) -> bool:
    """fetch(); False, with the reason said, when it failed."""
    try:
        with alone(root):
            try:
                fetch(root)
            except KeyboardInterrupt:
                raise Interrupted("stopped") from None
        return True
    except Exception as error:
        again = "Install.bat" if os.name == "nt" else "sh install.sh"
        say(f"   the HD pictures could not be fetched: {error}\n"
            f"   The game plays with the disc's own. To try again, run {again} once more.")
        return False
