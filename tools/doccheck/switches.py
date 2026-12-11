#!/usr/bin/env python3
"""Checks docs/debug-switches.md against the code.

Fails when:
- the code reads a debug switch that has no row,
- a row names a switch the code doesn't read,
- a "What it does" cell is longer than MAX_CELL characters,
- a "more" link points to a heading debug-switches-details.md doesn't have.

Run from anywhere: python tools/doccheck/switches.py
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
DOC = ROOT / "docs/debug-switches.md"
DETAILS = ROOT / "docs/debug-switches-details.md"
MAX_CELL = 350

# Where the code names a switch: the C++ reads and bool table, and the Kotlin reads.
CODE_PATTERNS = [
    (ROOT / "app/src/main/cpp", "*.cpp", r'\bread(?:Bool)?\("([a-z0-9]+)"'),
    (ROOT / "app/src/main/cpp", "*.cpp", r'\{ "([a-z0-9]+)", &GPU::'),
    (ROOT / "app/src/main/cpp", "*.cpp", r'debugPinThreadToCpus\("([a-z0-9]+)"'),
    (ROOT / "app/src/main/java", "*.kt", r'DebugSwitches\.read\w*\("([a-z0-9]+)"'),
]


def code_switches():
    names = set()
    for folder, glob, pattern in CODE_PATTERNS:
        for path in folder.rglob(glob):
            names.update(re.findall(pattern, path.read_text(errors="replace")))
    return names


def split_row(line):
    """Cells of a Markdown table row; `\\|` stays inside a cell."""
    cells = re.split(r"(?<!\\)\|", line.strip())
    return [cell.strip() for cell in cells[1:-1]]


def doc_rows():
    """(switch, what it does) for each row of a "| Switch | Default | What it does |" table."""
    rows = []
    in_table = False
    for line in DOC.read_text().splitlines():
        if not line.startswith("|"):
            in_table = False
            continue
        cells = split_row(line)
        if cells[:3] == ["Switch", "Default", "What it does"]:
            in_table = True
            continue
        if in_table and not set(cells[0]) <= set("-"):
            rows.append((cells[0].strip("`"), cells[2]))
    return rows


def anchor(heading):
    return re.sub(r"[^a-z0-9 -]", "", heading.lower()).strip().replace(" ", "-")


def main():
    errors = []
    rows = doc_rows()
    documented = [name for name, _ in rows]
    in_code = code_switches()

    for name in sorted(in_code - set(documented)):
        errors.append(f"no row for `{name}`, which the code reads")
    for name in sorted(set(documented) - in_code):
        errors.append(f"row for `{name}`, which the code doesn't read")
    for name in sorted({n for n in documented if documented.count(n) > 1}):
        errors.append(f"more than one row for `{name}`")
    for name, text in rows:
        if len(text) > MAX_CELL:
            errors.append(f"`{name}`: cell is {len(text)} characters, over {MAX_CELL}; move the rest to {DETAILS.name}")

    headings = {anchor(h) for h in re.findall(r"^#+ (.+)$", DETAILS.read_text(), re.M)}
    for target in re.findall(r"debug-switches-details\.md#([\w-]+)", DOC.read_text()):
        if target not in headings:
            errors.append(f"link to #{target}, which {DETAILS.name} has no heading for")

    for error in errors:
        print(error)
    if errors:
        return 1
    print(f"OK: {len(rows)} switches, all read by the code, all cells under {MAX_CELL} characters")
    return 0


if __name__ == "__main__":
    sys.exit(main())
