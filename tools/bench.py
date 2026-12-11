#!/usr/bin/env python3
"""Append to and query notes/bench.csv (local, git-ignored) without opening the whole file.

  python3 tools/bench.py add device=Fold game="White 2" fps_avg=59.8 fps_1pct_low=52.1 ...
  python3 tools/bench.py show [--where device=Fold] [--cols commit,fps_avg] [--last 10]

add fills date, commit, branch and dirty from git unless they are given. Column names are checked
against the file's header. show matches --where values exactly (case ignored); give --where more
than once to narrow further.
"""
import argparse
import csv
import datetime
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BENCH = ROOT / "notes" / "bench.csv"
DEFAULT_COLS = ["date", "commit", "device", "game", "scene", "renderer", "internal_res", "switches",
                "fps_avg", "fps_1pct_low", "power_w_avg", "battery_temp_c_max", "notes"]


def git(*args):
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True, check=True).stdout.strip()


def read_header():
    if not BENCH.exists():
        sys.exit(f"{BENCH} not found")
    with BENCH.open(newline="") as f:
        return next(csv.reader(f))


def parse_pairs(pairs, header):
    values = {}
    for pair in pairs:
        key, sep, value = pair.partition("=")
        if not sep:
            sys.exit(f"expected column=value, got {pair!r}")
        if key not in header:
            sys.exit(f"unknown column {key!r}. Columns: {', '.join(header)}")
        values[key] = value
    return values


def add(pairs):
    header = read_header()
    row = {
        "date": datetime.datetime.now().strftime("%Y-%m-%d %H:%M"),
        "commit": git("rev-parse", "--short", "HEAD"),
        "branch": git("rev-parse", "--abbrev-ref", "HEAD"),
        "dirty": "y" if git("status", "--porcelain", "--untracked-files=no") else "n",
    }
    row.update(parse_pairs(pairs, header))
    with BENCH.open("a", newline="") as f:
        csv.DictWriter(f, fieldnames=header).writerow(row)
    print(", ".join(f"{k}={v}" for k, v in row.items() if v))


def show(where, cols, last):
    header = read_header()
    filters = parse_pairs(where, header)
    cols = cols.split(",") if cols else DEFAULT_COLS
    unknown = [c for c in cols if c not in header]
    if unknown:
        sys.exit(f"unknown column(s) {', '.join(unknown)}. Columns: {', '.join(header)}")
    with BENCH.open(newline="") as f:
        rows = [r for r in csv.DictReader(f)
                if all(r[k].lower() == v.lower() for k, v in filters.items())]
    rows = rows[-last:] if last else rows
    table = [cols] + [[r[c] for c in cols] for r in rows]
    widths = [max(len(line[i]) for line in table) for i in range(len(cols))]
    for line in table:
        print("  ".join(cell.ljust(w) for cell, w in zip(line, widths)).rstrip())
    print(f"({len(rows)} rows)")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    add_parser = sub.add_parser("add", help="append one row")
    add_parser.add_argument("pairs", nargs="+", metavar="column=value")
    show_parser = sub.add_parser("show", help="print matching rows")
    show_parser.add_argument("--where", action="append", default=[], metavar="column=value")
    show_parser.add_argument("--cols", help="comma-separated columns (default: a short set)")
    show_parser.add_argument("--last", type=int, default=20, help="only the last N matches (0 = all)")
    args = parser.parse_args()
    if args.command == "add":
        add(args.pairs)
    else:
        show(args.where, args.cols, args.last)


if __name__ == "__main__":
    main()
