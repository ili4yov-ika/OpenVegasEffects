#!/usr/bin/env python3
"""Fill a source-synchronized Qt TS catalog from an extracted reference TS.

The destination catalog defines the set of messages that belongs to this
project.  The reference may contain many more plugin strings, so only exact
context matches or source strings with one unambiguous translation are copied.

Usage: python tools/merge_ts_translations.py <destination.ts> <reference.ts>

Translations already present in the destination are kept; the file is
rewritten with ElementTree's indentation, so review the diff before
committing it.
"""

from __future__ import annotations

import argparse
from collections import defaultdict
from pathlib import Path
import xml.etree.ElementTree as ET


def message_key(context: str, message: ET.Element) -> tuple[str, str, str, bool]:
    """Keep plural and plain messages separate even when their sources match."""
    return (
        context,
        message.findtext("source", default=""),
        message.findtext("comment", default=""),
        message.get("numerus") == "yes",
    )


def translation_xml(message: ET.Element) -> str:
    """Keep plural forms and significant whitespace intact during a merge."""
    translation = message.find("translation")
    if translation is None or translation.get("type") in {"obsolete", "vanished", "unfinished"}:
        return ""
    forms = translation.findall("numerusform")
    if bool(forms) != (message.get("numerus") == "yes"):
        return ""
    if not all("".join(form.itertext()).strip() for form in forms or [translation]):
        return ""
    translation.tail = None
    return ET.tostring(translation, encoding="unicode")


def load_reference(path: Path):
    """Index the reference: translations by full key, and by source text.

    A source text translated differently in different contexts is left out
    of the second index - guessing between them would be wrong half the time.
    """
    root = ET.parse(path).getroot()
    exact = {}
    by_source = defaultdict(set)
    for context in root.findall("context"):
        name = context.findtext("name", default="")
        for message in context.findall("message"):
            xml = translation_xml(message)
            key = message_key(name, message)
            if not key[1] or not xml:
                continue
            exact[key] = xml
            by_source[key[1], key[3]].add(xml)
    unambiguous = {
        source: next(iter(values))
        for source, values in by_source.items()
        if len(values) == 1
    }
    return exact, unambiguous


def merge(destination: Path, reference: Path) -> tuple[int, int, int]:
    """Fill the destination's empty translations; returns the counts filled
    by exact key, by unambiguous source text, and in total."""
    exact, unambiguous = load_reference(reference)
    tree = ET.parse(destination)
    root = tree.getroot()
    exact_count = fallback_count = 0

    for context in root.findall("context"):
        name = context.findtext("name", default="")
        for message in context.findall("message"):
            translation = message.find("translation")
            if translation is not None and (translation.get("type") in {"obsolete", "vanished"}
                                            or "".join(translation.itertext()).strip()):
                continue

            key = message_key(name, message)
            xml = exact.get(key)
            if xml:
                exact_count += 1
            else:
                xml = unambiguous.get((key[1], key[3]))
                if xml:
                    fallback_count += 1
            if not xml:
                continue

            if translation is None:
                message.append(ET.fromstring(xml))
            else:
                message[list(message).index(translation)] = ET.fromstring(xml)

    if not exact_count and not fallback_count:
        return 0, 0, 0
    ET.indent(tree, space="    ")
    xml = ET.tostring(root, encoding="unicode")
    destination.write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n<!DOCTYPE TS>\n' + xml + "\n",
        encoding="utf-8",
    )
    return exact_count, fallback_count, exact_count + fallback_count


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("destination", type=Path)
    parser.add_argument("reference", type=Path)
    args = parser.parse_args()
    exact, fallback, total = merge(args.destination, args.reference)
    print(f"{args.destination}: imported {total} translations "
          f"({exact} exact-context, {fallback} unambiguous-source)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
