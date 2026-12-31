#!/usr/bin/env python3
"""Finds values in the memory of a GBA game, in the .mem files that companion-play writes, or in its ROM.

  search.py find FILE=TEST [FILE=TEST ...] [--bits 8|16|32] [--max N]
  search.py list FILE NUMBER NUMBER [NUMBER ...] [--bits 8|16] [--max N]
  search.py word FILE LETTERS [--max N]

find: the addresses that pass the test in every file. A TEST is
  a number     the value is this, decimal or from 0x on hexadecimal
  any          no test, only something for the next file to be compared with
  changed, same, up, down
               against the file before; up and down take the values as unsigned
Example, for HP seen as 100, then less, then 60:
  search.py find a.mem=100 b.mem=down c.mem=60

list: the places with these numbers in this order. They can be apart, as in a list of items
that also have other fields: it tries all distances up to 32 bytes and prints the one it found.
Example, for items with the IDs 1, 1, 5 and 9:
  search.py list a.mem 1 1 5 9

word: the places of a word in letters of the game's own, one byte each, whose numbers go up from
A to Z or from a to z. Take the part of a word that is all small or all capital letters, with 4
or more of them and best with equal ones. It also prints which number the first letter of the
alphabet has there. Example, for Cannon:
  search.py word game.gba annon

Values are little endian, of 16 bits if --bits is not given. The 16 and 32 bit ones are only looked for at even addresses and at
multiples of 4, the only places where the GBA reads them whole.
The exit code is 0 if something was found, 1 if nothing was and 2 for wrong input.
"""
import argparse
import struct
import sys
from array import array
from pathlib import Path

# The parts of a .mem file: name, address, size
REGIONS = [("main RAM", 0x02000000, 0x40000), ("internal RAM", 0x03000000, 0x8000)]
MEMORY_SIZE = sum(size for _, _, size in REGIONS)
ROM_ADDRESS = 0x08000000
ROM_MAX_SIZE = 0x2000000
# A byte of the header that is the same in all GBA ROMs
ROM_MARK = (0xB2, 0x96)
FORMATS = {8: "B", 16: "H", 32: "I"}
LONGEST_STEP = 32
MAX_PLACES = 100000
SHORTEST_WORD = 4
COMPARISONS = {
    "any": lambda old, new: True,
    "changed": lambda old, new: new != old,
    "same": lambda old, new: new == old,
    "up": lambda old, new: new > old,
    "down": lambda old, new: new < old,
}


def fail(message):
    print(f"search.py: {message}", file=sys.stderr)
    sys.exit(2)


def read_regions(path):
    """(name, address, bytes) for each part of a memory file or a ROM."""
    try:
        size = Path(path).stat().st_size
        if size != MEMORY_SIZE and size > ROM_MAX_SIZE:
            fail(f"{path} is too large for a .mem file or a GBA ROM")
        data = Path(path).read_bytes()
    except OSError as error:
        fail(f"cannot read {path}: {error.strerror}")
    if len(data) == MEMORY_SIZE:
        regions, start = [], 0
        for name, address, size in REGIONS:
            regions.append((name, address, data[start:start + size]))
            start += size
        return regions
    if len(data) > ROM_MARK[0] and data[ROM_MARK[0]] == ROM_MARK[1]:
        return [("ROM", ROM_ADDRESS, data)]
    return fail(f"{path} is neither a whole .mem file of companion-play ({MEMORY_SIZE} bytes) nor a GBA ROM")


def read_values(path, bits):
    """The values of each part of a file, by the part's address."""
    parts = {}
    for _, address, data in read_regions(path):
        values = array(FORMATS[bits])
        values.frombytes(data[:len(data) // values.itemsize * values.itemsize])
        if sys.byteorder == "big":
            values.byteswap()
        parts[address] = values
    return parts


def parse_number(text, bits):
    try:
        number = int(text, 0)
    except ValueError:
        fail(f"{text!r} is not a number")
    if not 0 <= number < 1 << bits:
        fail(f"{text} does not fit in {bits} bits without a sign")
    return number


def parse_test(text, bits, is_first):
    path, separator, test = text.rpartition("=")
    if not separator or not path:
        fail(f"{text!r} is not FILE=TEST; see --help")
    if test not in COMPARISONS:
        wanted = parse_number(test, bits)
        return path, lambda old, new: new == wanted
    if is_first and test != "any":
        fail(f"the first file has none before it for {test!r}; give it a number or any")
    return path, COMPARISONS[test]


def get_region(address):
    return next((name for name, start, size in REGIONS if start <= address < start + size), "ROM")


def print_results(lines, limit):
    for line in lines[:limit]:
        print(line)
    if len(lines) > limit:
        print(f"... and {len(lines) - limit} more (--max)")


def find_first(parts, test, width):
    """The values that pass, in a list for the ones of the next files, by their address."""
    return {start + i * width: [value] for start, values in parts.items() for i, value in enumerate(values) if test(None, value)}


def find_next(left, parts, test, width):
    still_left = {}
    for address, seen in left.items():
        start = max(start for start in parts if start <= address)
        value = parts[start][(address - start) // width]
        if test(seen[-1], value):
            still_left[address] = seen + [value]
    return still_left


def find(args):
    tests = [parse_test(text, args.bits, index == 0) for index, text in enumerate(args.tests)]
    left, sizes = {}, None
    for path, test in tests:
        parts = read_values(path, args.bits)
        if sizes is None:
            left = find_first(parts, test, args.bits // 8)
        elif sizes != {start: len(values) for start, values in parts.items()}:
            fail(f"{path} is not of the same kind and size as the files before it")
        else:
            left = find_next(left, parts, test, args.bits // 8)
        sizes = {start: len(values) for start, values in parts.items()}
        print(f"{path}: {len(left)} left")
    print_results([f"0x{address:08X}  {get_region(address):12}  {' '.join(map(str, seen))}" for address, seen in left.items()], args.max)
    return len(left)


def find_list(data, numbers, bits):
    """(offset, distance) of each place, with distances of whole numbers up to LONGEST_STEP."""
    width = bits // 8
    wanted = [struct.pack(f"<{FORMATS[bits]}", number) for number in numbers]
    # It looks for the rarest one first, as a memory has far too many zeros to try each
    rarest = min(range(len(wanted)), key=lambda i: data.count(wanted[i]))
    places = []
    found = data.find(wanted[rarest])
    while found >= 0:
        for step in range(width, LONGEST_STEP + 1, width):
            offset = found - rarest * step
            if offset >= 0 and offset % width == 0 and all(data[offset + i * step:offset + i * step + width] == number for i, number in enumerate(wanted)):
                places.append((offset, step))
        if len(places) > MAX_PLACES:
            fail(f"more than {MAX_PLACES} places have these numbers; take more of them, or ones that are not all the same")
        found = data.find(wanted[rarest], found + 1)
    return sorted(places)


def search_list(args):
    if len(args.numbers) < 2:
        fail("a list needs at least two numbers")
    numbers = [parse_number(number, args.bits) for number in args.numbers]
    lines = []
    for name, address, data in read_regions(args.file):
        lines += [f"0x{address + offset:08X}  {name:12}  every {step} bytes" for offset, step in find_list(data, numbers, args.bits)]
    print(f"{args.file}: {len(lines)} found")
    print_results(lines, args.max)
    return len(lines)


def search_word(args):
    word = args.letters
    if len(word) < SHORTEST_WORD or not word.isascii() or not word.isalpha() or not (word.islower() or word.isupper()):
        fail(f"{word!r} is not at least {SHORTEST_WORD} letters from a to z or from A to Z")
    first_letter = "a" if word.islower() else "A"
    numbers = [ord(letter) - ord(first_letter) for letter in word]
    places = []
    for name, address, data in read_regions(args.file):
        for first in range(256 - max(numbers)):
            wanted = bytes(first + number for number in numbers)
            offset = data.find(wanted)
            while offset >= 0:
                places.append((address + offset, name, first))
                if len(places) > MAX_PLACES:
                    fail(f"more than {MAX_PLACES} places look like {word!r}; take a longer word with other letters")
                offset = data.find(wanted, offset + 1)
    print(f"{args.file}: {len(places)} found")
    print_results([f"0x{address:08X}  {name:12}  {first_letter} is {first}" for address, name, first in sorted(places)], args.max)
    return len(places)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    find_parser = commands.add_parser("find", help="values that pass a test in each file")
    find_parser.add_argument("tests", nargs="+", metavar="FILE=TEST")
    find_parser.add_argument("--bits", type=int, choices=(8, 16, 32), default=16, help="of a value, 16 if not given")
    find_parser.set_defaults(run=find)
    list_parser = commands.add_parser("list", help="numbers that follow each other")
    list_parser.add_argument("file", metavar="FILE")
    list_parser.add_argument("numbers", nargs="+", metavar="NUMBER")
    list_parser.add_argument("--bits", type=int, choices=(8, 16), default=16, help="of each number, 16 if not given")
    list_parser.set_defaults(run=search_list)
    word_parser = commands.add_parser("word", help="a word in the game's own letters")
    word_parser.add_argument("file", metavar="FILE")
    word_parser.add_argument("letters", metavar="LETTERS")
    word_parser.set_defaults(run=search_word)
    for command in (find_parser, list_parser, word_parser):
        command.add_argument("--max", type=int, default=40, metavar="N", help="how many addresses to print, 40 if not given")
    args = parser.parse_args()
    if args.max < 0:
        parser.error("--max can't be below 0")
    return 0 if args.run(args) else 1


if __name__ == "__main__":
    sys.exit(main())
