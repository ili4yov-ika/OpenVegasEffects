#!/usr/bin/env python3
"""Mark filled Qt TS translations as finished without reformatting the file.

Usage: python tools/finish_nonempty_translations.py <catalog.ts>...

A translation with text loses type="unfinished"; an empty one that is not
obsolete or vanished gains it, so lrelease never ships an empty string. The
file is edited with regular expressions rather than an XML writer so that
lupdate's own layout - and the diff - stay as they are.
"""

from __future__ import annotations

import argparse
from pathlib import Path
import re


# <translation ...>text</translation>, the text possibly holding
# <numerusform> elements; and the self-closed <translation ... />.
PAIRED_TRANSLATION = re.compile(
    r'(<translation\b[^>]*?(?<!/)>)((?:(?!<translation\b).)*?)(</translation>)',
    re.DOTALL,
)
EMPTY_TRANSLATION = re.compile(r'<translation\b([^>]*)/>')
PLURAL_FORM = re.compile(r"<numerusform\b[^>]*?(/>|>.*?</numerusform>)", re.DOTALL)
TAGS = re.compile(r"<[^>]+>")


def finish_nonempty(path: Path) -> int:
    """Fix the type attribute of every translation; returns how many changed."""
    source = path.read_bytes().decode("utf-8")
    changed = 0

    def replace_pair(match: re.Match[str]) -> str:
        nonlocal changed
        opening = match.group(1)
        body = match.group(2)
        forms = [form.group() for form in PLURAL_FORM.finditer(body)]
        has_text = all(TAGS.sub("", part).strip() for part in forms or [body])
        unfinished = 'type="unfinished"' in opening
        terminal = 'type="obsolete"' in opening or 'type="vanished"' in opening
        if has_text and unfinished:
            opening = re.sub(r'\s+type="unfinished"', "", opening, count=1)
            changed += 1
        elif not has_text and not unfinished and not terminal:
            opening = opening[:-1].rstrip() + ' type="unfinished">'
            changed += 1
        return opening + match.group(2) + match.group(3)

    def replace_empty(match: re.Match[str]) -> str:
        nonlocal changed
        attributes = match.group(1)
        if "type=" in attributes:
            return match.group(0)
        changed += 1
        return '<translation' + attributes.rstrip() + ' type="unfinished" />'

    result = PAIRED_TRANSLATION.sub(replace_pair, source)
    result = EMPTY_TRANSLATION.sub(replace_empty, result)
    if result != source:
        path.write_bytes(result.encode("utf-8"))
    return changed


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("catalogues", nargs="+", type=Path)
    args = parser.parse_args()
    for catalogue in args.catalogues:
        changed = finish_nonempty(catalogue)
        print(f"{catalogue}: updated {changed} translation statuses")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
