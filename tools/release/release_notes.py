#!/usr/bin/env python3
"""The release page's text, from the version's section of CHANGELOG.md.

    python tools/release/release_notes.py VERSION [--out FILE] [--changelog FILE]
    python tools/release/release_notes.py VERSION --issues [--changelog FILE]

With --issues it writes nothing and prints the issues the version's entries
link, one a line, each with the entry that names it first: on release day each
gets "This is in VERSION" and is closed, open or already closed
(CONTRIBUTING.md: issues close when a release ships the fix, not at the
merge). The "Known issues" subsection is left out, since what it names is not
fixed; read the rest too, as an entry can name an issue it does not fix (0.2.0's
log line about #17).

Otherwise it writes build/release/RogueGalaxy-<version>-notes.md, for
`gh release create v<version> ... --notes-file`. The CHANGELOG's lines are
wrapped by hand, and GitHub's release page keeps every single newline as a
break, so the lines of a paragraph or list item are joined. Relative links
become links into the repository at the version's tag (v<version>), so they
keep pointing at what that release shipped, and the version's picture goes
on top: docs/images/releases/<version>.jpg (what is new in it) when the tag
holds it, or the F1 menu's when the version has none. Run it on the tagged
CHANGELOG:
`git show v<version>:CHANGELOG.md > FILE` and `--changelog FILE`.
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
REPO = "https://github.com/victor-takai/rogue-galaxy-recomp"
RAW = "https://raw.githubusercontent.com/victor-takai/rogue-galaxy-recomp"
PICTURE = "docs/images/menu-game.jpg"
RELEASE_PICTURE = "docs/images/releases/{version}.jpg"


def section(text: str, version: str) -> list[str]:
    """The lines under `## <version>`, up to the next `## ` heading."""
    match = re.search(rf"^## {re.escape(version)}(?=[\s(]|$)", text, re.MULTILINE)
    if not match:
        sys.exit(f"no '## {version}' section in the changelog")
    newline = text.find("\n", match.end())
    start = len(text) if newline < 0 else newline + 1
    following = re.search(r"^## ", text[start:], re.MULTILINE)
    end = start + following.start() if following else len(text)
    return text[start:end].splitlines()


def unwrap(lines: list[str]) -> str:
    """Join the continuation lines of each paragraph and list item."""
    blocks: list[str] = []
    for line in lines:
        stripped = line.strip()
        starts_item = bool(re.match(r"^(- |\d+\. |### |\*\*)", stripped))
        if not stripped:
            blocks.append("")
        elif blocks and blocks[-1] and not starts_item and not blocks[-1].startswith("### "):
            blocks[-1] += " " + stripped
        else:
            blocks.append(stripped)
    return "\n".join(blocks).strip() + "\n"


def absolute_links(body: str, tag: str) -> str:
    """Relative Markdown links, anchors kept, into the repository at the tag."""
    return re.sub(r"\]\((?!https?://|#)([^)#]+)(#[^)]*)?\)",
                  lambda m: f"]({REPO}/blob/{tag}/{m.group(1)}{m.group(2) or ''})", body)


LINK = re.compile(r"\[[^\]]*\]\(([^)\s]+)\)")
ISSUE_URL = re.compile(rf"(?:{re.escape(REPO)}/|^(?:\.\./)+)issues/(\d+)/?(?:#.*)?$")


def entry_issues(entry: str) -> list[int]:
    """This repository's issues one entry names: its links to them (full or
    relative), plain URLs, and a bare #N outside any link."""
    numbers = [int(hit.group(1)) for link in LINK.finditer(entry)
               if (hit := ISSUE_URL.search(link.group(1)))]
    rest = LINK.sub("", entry)
    numbers += [int(n) for n in re.findall(rf"{re.escape(REPO)}/issues/(\d+)", rest)]
    numbers += [int(n) for n in re.findall(r"(?<![\w/&])#(\d+)\b", rest)]
    return numbers


def linked_issues(lines: list[str]) -> list[tuple[int, str, str]]:
    """(number, subsection, entry) for each issue the section's entries name,
    in order, once each, outside its "Known issues"."""
    found: dict[int, tuple[int, str, str]] = {}
    heading = ""
    for entry in unwrap(lines).splitlines():
        if entry.startswith("### "):
            heading = entry[4:].strip()
        elif heading.lower() != "known issues":
            for number in entry_issues(entry):
                found.setdefault(number, (number, heading, entry))
    return list(found.values())


def git_ok(*args: str) -> bool:
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True).returncode == 0


def picture_for(version: str, tag: str) -> str:
    """The release page's top picture, linked at the tag: the version's own
    when the tag holds it, else the F1 menu's. Looked up in the tag, not the
    working tree, as the link points there (a picture added after the tag,
    or named in another case, would show broken)."""
    own = RELEASE_PICTURE.format(version=version)
    tagged = git_ok("rev-parse", "--verify", "--quiet", f"refs/tags/{tag}")
    if not tagged:
        print(f"no tag {tag} yet: a preview, the picture looked up in the working tree",
              file=sys.stderr)
    if git_ok("cat-file", "-e", f"{tag}:{own}") if tagged else (ROOT / own).is_file():
        return (f'<p align="center"><img src="{RAW}/{tag}/{own}" '
                f'alt="What is new in {version}"></p>\n\n')
    if tagged and (ROOT / own).is_file():
        sys.exit(f"{own} is not in {tag}: commit it before tagging, or move it away")
    return (f'<p align="center"><img src="{RAW}/{tag}/{PICTURE}" '
            f'width="70%" alt="The F1 menu\'s Game page"></p>\n\n')


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("version", help="the version, as its CHANGELOG heading has it (0.2.0)")
    parser.add_argument("--changelog", type=Path, default=ROOT / "CHANGELOG.md")
    parser.add_argument("--out", type=Path, help="default build/release/RogueGalaxy-<version>-notes.md")
    parser.add_argument("--issues", action="store_true",
                        help="print the issues the section links instead of writing the notes")
    args = parser.parse_args()
    if args.issues and args.out:
        parser.error("--issues writes no notes: leave out --out")

    tag = "v" + args.version
    text = args.changelog.read_text(encoding="utf-8")
    if args.issues:
        for number, heading, entry in linked_issues(section(text, args.version)):
            words = entry.removeprefix("- ")
            words = words if len(words) <= 70 else words[:67] + "..."
            print(f"#{number} {REPO}/issues/{number}  ({heading or 'top'}) {words}")
        return 0
    body = absolute_links(unwrap(section(text, args.version)), tag)
    picture = picture_for(args.version, tag)
    out =args.out or ROOT / "build" / "release" / f"RogueGalaxy-{args.version}-notes.md"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(picture + body, encoding="utf-8", newline="\n")
    print(out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
