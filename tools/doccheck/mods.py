#!/usr/bin/env python3
"""Checks MODS.md against the Lua API the code registers.

Fails when:
- a `melon` function or field has no row,
- a row names a function or field the code doesn't have,
- a table cell is longer than MAX_CELL characters,
- a "more" link points to a heading docs/mods-details.md doesn't have.

Run from anywhere: python tools/doccheck/mods.py
"""
import pathlib
import re
import sys

from markdown import broken_links, tables

ROOT = pathlib.Path(__file__).resolve().parents[2]
DOC = ROOT / "MODS.md"
DETAILS = ROOT / "docs/mods-details.md"
SCRIPTING = ROOT / "app/src/main/cpp/scripting"
MAX_CELL = 350


def registered_tables():
    """luaL_Reg table name -> its function names, from every scripting source."""
    found = {}
    for path in SCRIPTING.glob("*.cpp"):
        text = path.read_text(errors="replace")
        for name, body in re.findall(r"luaL_Reg\s+([\w:]+)\[\]\s*=\s*\{(.*?)\n\s*\};", text, re.S):
            found[name] = re.findall(r'\{\s*"(\w+)"', body)
    return found


def api_members():
    """(functions, fields): full names such as melon.screen.sun, from how LuaEngine.cpp builds `melon`.

    It replays the Lua stack: luaL_newlib, newLibrary and lua_createtable push a table,
    and lua_setfield with a literal name pops one into the table under it.
    """
    text = (SCRIPTING / "LuaEngine.cpp").read_text()
    start = text.index("luaL_newlib(L, melonFunctions)")
    end = text.index('lua_setglobal(L, "melon")', start)
    # A GBA game's list is a part of the DS one, so `isGba ? gbaList : dsList` counts as the DS list
    ops = re.finditer(r'(?:luaL_newlib|newLibrary)\(L, (?:isGba \? \w+ : )?([\w:]+)\)|(lua_createtable)\(|lua_setfield\(L, -2, "(\w+)"\)', text[start:end])

    nodes = []  # [symbol, parent index, name]
    stack = []
    for op in ops:
        symbol, created, field = op.groups()
        if field:
            child = stack.pop()
            nodes[child][1], nodes[child][2] = stack[-1], field
        else:
            nodes.append([symbol, None, None])
            stack.append(len(nodes) - 1)

    def path(index):
        _, parent, name = nodes[index]
        return "melon" if parent is None else path(parent) + "." + name

    tables_by_name = registered_tables()
    functions, fields = set(), set()
    for index, (symbol, parent, _) in enumerate(nodes):
        if symbol:
            functions.update(path(index) + "." + f for f in tables_by_name[symbol])
        elif parent is not None:
            fields.add(path(index))
    return functions, fields


def documented():
    """(full name, row) for each name in the first cell of a Function table under a `melon...` heading."""
    names = []
    for heading, header, rows in tables(DOC.read_text()):
        if not heading.startswith("melon") or header[0] != "Function":
            continue
        for row in rows:
            for token in re.findall(r"`([A-Za-z_]\w*(?:\.\w+)*(?:\.\*)?)", row[0]):
                names.append((heading + "." + token, row[0]))
    return names


def main():
    errors = []
    functions, fields = api_members()
    members = functions | fields
    names = documented()
    exact = {name for name, _ in names if not name.endswith(".*")}
    wildcards = {name[:-2] for name, _ in names if name.endswith(".*")}

    def covered(member):
        return member in exact or any(member.startswith(w + ".") for w in wildcards)

    for member in sorted(members):
        if not covered(member):
            errors.append(f"no row for `{member}`, which the code registers")
    for name, cell in names:
        base = name[:-2] if name.endswith(".*") else name
        has_children = any(m.startswith(base + ".") for m in members)
        if (name.endswith(".*") and not has_children) or (not name.endswith(".*") and name not in members):
            errors.append(f"row `{cell}` names `{name}`, which the code doesn't register")

    for heading, _, rows in tables(DOC.read_text()):
        for row in rows:
            for cell in row:
                if len(cell) > MAX_CELL:
                    errors.append(f"{heading}: a cell is {len(cell)} characters, over {MAX_CELL}; move the rest to {DETAILS.name} ({cell[:40]}...)")

    for target in broken_links(DOC.read_text(), "docs/mods-details.md", DETAILS.read_text()):
        errors.append(f"link to #{target}, which {DETAILS.name} has no heading for")

    for error in errors:
        print(error)
    if errors:
        return 1
    print(f"OK: {len(members)} melon functions and fields, all documented; all cells under {MAX_CELL} characters")
    return 0


if __name__ == "__main__":
    sys.exit(main())
