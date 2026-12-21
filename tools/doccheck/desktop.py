#!/usr/bin/env python3
"""Checks desktop/README.md against the flags the PC build parses.

Fails when:
- the code parses a command-line flag that has no row,
- a row names a flag the code doesn't parse,
- a table cell is longer than MAX_CELL characters,
- a "more" link points to a heading desktop/README-details.md doesn't have.

Run from anywhere: python tools/doccheck/desktop.py
"""
import pathlib
import re
import sys

from markdown import broken_links, tables

ROOT = pathlib.Path(__file__).resolve().parents[2]
DOC = ROOT / "desktop/README.md"
DETAILS = ROOT / "desktop/README-details.md"
PARSER = ROOT / "desktop/src/CommandLine.cpp"
MAX_CELL = 350


def code_flags():
    """The flags ParseArgs compares the argument with."""
    return set(re.findall(r'\barg == "(--[a-z0-9-]+)"', PARSER.read_text(errors="replace")))


def doc_flags():
    """(flag, first cell) for each flag in the first cell of a "| Flag | What it does |" table."""
    found = []
    for _, header, rows in tables(DOC.read_text()):
        if header[:2] != ["Flag", "What it does"]:
            continue
        for row in rows:
            found.extend((flag, row[0]) for flag in re.findall(r"--[a-z0-9-]+", row[0]))
    return found


def main():
    errors = []
    text = DOC.read_text()
    in_code = code_flags()
    rows = doc_flags()
    documented = {flag for flag, _ in rows}

    for flag in sorted(in_code - documented):
        errors.append(f"no row for `{flag}`, which the code parses")
    for flag, cell in rows:
        if flag not in in_code:
            errors.append(f"row {cell} names `{flag}`, which the code doesn't parse")

    for heading, _, table_rows in tables(text):
        for row in table_rows:
            for cell in row:
                if len(cell) > MAX_CELL:
                    errors.append(f"{heading}: a cell is {len(cell)} characters, over {MAX_CELL}; move the rest to {DETAILS.name} ({cell[:40]}...)")

    for target in broken_links(text, DETAILS.name, DETAILS.read_text()):
        errors.append(f"link to #{target}, which {DETAILS.name} has no heading for")

    for error in errors:
        print(error)
    if errors:
        return 1
    print(f"OK: {len(in_code)} flags, all documented; all cells under {MAX_CELL} characters")
    return 0


if __name__ == "__main__":
    sys.exit(main())
