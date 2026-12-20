#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of casts between bit-stream types (6.24.3;
VALUE_SEMANTICS.md 7.4; TEST_SUITE.md, "P17 M4 matrix").

  tools/gen_bitstream_cast_matrix.py           # writes the files
  tools/gen_bitstream_cast_matrix.py --check   # exit 1 if a file differs

The rules, which a small model computes here:
- the source gives its bits from the left: an array from its left bound, a
  structure in declaration order, queues, dynamic arrays and strings from
  element 0, associative arrays in the order of their keys;
- the target takes them in the same order; its 2-state parts turn x and z
  into 0, and a string leaves out bytes of value zero;
- the first dynamically sized part of the target takes what the fixed-size
  parts do not need, and later ones are empty; when its elements are
  dynamically sized too, it gets one of them, or none without bits;
- a number of bits that the target cannot take is an error, which ends the
  run when it is known only there.

The parts, each covering pairs of axes:
- type: the type of the source x the type of the target;
- width: vectors, structures and arrays of many widths x 2 or 4 states;
- count: the number of elements of the dynamic parts x the types;
- place: the code or declaration that holds the cast x the types;
- use: what takes the value of the cast x the types;
- order: operands with side effects, and targets that are their own source;
- bound: bounded queues as targets;
- string: strings and string literals as arrays of bytes, and back;
- misfit: sizes that do not fit at run time, by the types and by the place;
- bits: $bits of dynamically sized data (20.6.2) x the type and the place;
- stream: the same values as operands of streams (11.4.14.1), and casts of
  streams;
- illegal: what 6.24.3 does not allow, known at compile time.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "values"
PREFIX = "bitstream_cast_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

MISFIT = "the source of this bit-stream cast has not the size of its type"


class Random:
    """SplitMix64, so that the values do not depend on Python's version."""

    def __init__(self, name):
        self.state = 0
        for byte in name.encode():
            self.state = (self.state * 257 + byte + 1) % 2**64

    def below(self, limit):
        self.state = (self.state + 0x9E3779B97F4A7C15) % 2**64
        z = self.state
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9 % 2**64
        z = (z ^ (z >> 27)) * 0x94D049BB133111EB % 2**64
        return (z ^ (z >> 31)) % limit

    def bits(self, count, four):
        return "".join("01010101xz"[self.below(10 if four else 8)] for _ in range(count))


# --- Types, with their values as strings of bits ------------------------------------------

class Vec:
    """An integral type. Its value is its bits, the left one first."""

    def __init__(self, width, four=True, signed=False, name=None, cast=""):
        self.width, self.four, self.cast = width, four, cast
        self.name = name or (("logic" if four else "bit") + (" signed" if signed else "")
                             + (f" [{width - 1}:0]" if width > 1 else ""))

    def spell(self, name):
        return f"{self.name} {name}"

    def pack(self, value):
        return value

    def unpack(self, take):
        bits = take.bits(self.width)
        return bits if self.four else two_state(bits)

    def literal(self, value):
        literal = f"{self.width}'b{value}"
        return f"{self.cast}'({literal})" if self.cast else literal

    def fill(self, path, value):
        """The statements that give a variable the value."""
        return [f"{path} = {self.literal(value)};"]

    def show(self, path, depth=0):
        return f'$write(" %b", {path});'

    def text(self, value):
        return " " + value


class String:
    fill = Vec.fill
    """Its value is a Python string without zero characters."""
    width, four = None, False

    def spell(self, name):
        return f"string {name}"

    def pack(self, value):
        return "".join(f"{ord(c):08b}" for c in value)

    def unpack(self, take):
        data = [int(two_state(take.bits(8)), 2) for _ in range(take.elements(8))]
        return "".join(chr(b) for b in data if b)

    def literal(self, value):
        return '"' + "".join(f"\\x{ord(c):02x}" for c in value) + '"'

    def show(self, path, depth=0):
        i = f"i{depth}"
        return (f'$write(" %0d:", {path}.len()); '
                f'for (int {i} = 0; {i} < {path}.len(); {i}++) $write("%h", {path}[{i}]);')

    def text(self, value):
        return f" {len(value)}:" + "".join(f"{ord(c):02x}" for c in value)


class Items:
    """An array of any kind; its value is a list, or a dictionary by key."""
    fill = Vec.fill

    def __init__(self, element):
        self.element, self.four = element, element.four

    def pack(self, value):
        return "".join(self.element.pack(v) for v in value)

    def literal(self, value):
        return "'{" + ", ".join(self.element.literal(v) for v in value) + "}" if value else "{}"

    def text(self, value):
        return f" #{len(value)}" + "".join(self.element.text(v) for v in value)

    def show(self, path, depth=0):
        i = f"i{depth}"
        return (f'$write(" #%0d", {path}.size()); for (int {i} = 0; {i} < {path}.size(); {i}++) '
                f"begin {self.element.show(f'{path}[{i}]', depth + 1)} end")


class Fixed(Items):
    def __init__(self, element, left, right):
        super().__init__(element)
        self.left, self.right = left, right
        self.count = abs(left - right) + 1
        self.width = None if element.width is None else element.width * self.count

    def spell(self, name):
        return self.element.spell(f"{name}[{self.left}:{self.right}]")

    def unpack(self, take):
        return [self.element.unpack(take) for _ in range(self.count)]

    def text(self, value):
        return "".join(self.element.text(v) for v in value)

    def show(self, path, depth=0):
        i = f"i{depth}"
        up = self.left <= self.right
        return (f"for (int {i} = {self.left}; {i} {'<=' if up else '>='} {self.right}; "
                f"{i}{'++' if up else '--'}) begin "
                f"{self.element.show(f'{path}[{i}]', depth + 1)} end")


class Sized(Items):
    """A dynamic array, or a queue with or without a bound."""
    width = None

    def __init__(self, element, dimension):
        super().__init__(element)
        self.dimension = dimension
        self.bound = int(dimension[2:]) if ":" in dimension else None

    def spell(self, name):
        return self.element.spell(f"{name}[{self.dimension}]")

    def fill(self, path, value):
        if not isinstance(self.element, Rec):
            return super().fill(path, value)
        if self.element.name is None:
            return [f"{path}.delete();", *(f"{path}.push_back({self.element.literal(v)});"
                                           for v in value)]
        return [f"{path}.delete();", *(
            f"begin automatic {self.element.name} e = {self.element.literal(v)}; "
            f"{path}.push_back(e); end" for v in value)]

    def unpack(self, take):
        count = take.elements(self.element.width)
        value = [self.element.unpack(take) for _ in range(count)]
        if self.element.width is None:
            take.done = True
        return value if self.bound is None else value[:self.bound + 1]


class Assoc(Items):
    width = None

    def spell(self, name):
        return self.element.spell(f"{name}[int]")

    def pack(self, value):
        return "".join(self.element.pack(value[k]) for k in sorted(value))

    def fill(self, path, value):
        # Not in the order of the keys.
        return [f"{path}.delete();", *(f"{path}[{k}] = {self.element.literal(value[k])};"
                                       for k in sorted(value, reverse=True))]


class Rec:
    """An unpacked structure; its value is the list of its members'."""
    fill = Vec.fill

    def __init__(self, *members, name=None):
        self.name = name
        self.members = [(chr(ord("a") + i), t) for i, t in enumerate(members)]
        self.four = any(t.four for t in members)
        widths = [t.width for t in members]
        self.width = None if None in widths else sum(widths)

    def spell(self, name):
        if self.name:
            return f"{self.name} {name}"
        return "struct { " + " ".join(t.spell(m) + ";" for m, t in self.members) + f" }} {name}"

    def pack(self, value):
        return "".join(t.pack(v) for (_, t), v in zip(self.members, value))

    def unpack(self, take):
        return [t.unpack(take) for _, t in self.members]

    def literal(self, value):
        return ("'{" + ", ".join(f"{m}: {t.literal(v)}" for (m, t), v in zip(self.members, value))
                + "}")

    def show(self, path, depth=0):
        return " ".join(t.show(f"{path}.{m}", depth) for m, t in self.members)

    def text(self, value):
        return "".join(t.text(v) for (_, t), v in zip(self.members, value))


def two_state(bits):
    return bits.replace("x", "0").replace("z", "0")


def layout(t):
    """The bits that `t` needs with its first dynamic part empty, those inside
    the one element of that part, and the width of the elements that take the
    rest (None without a dynamic part)."""
    if t.width is not None:
        return t.width, 0, None
    if isinstance(t, String):
        return 0, 0, 8
    if isinstance(t, (Rec, Fixed)):
        parts = [p for _, p in t.members] if isinstance(t, Rec) else [t.element] * t.count
        fixed, within, element = 0, 0, None
        for part in parts:
            more, inside, inner = layout(part)
            fixed += more
            if element is None:
                within, element = inside, inner
        return fixed, within, element
    fixed, within, element = layout(t.element)
    return (0, 0, fixed) if element is None else (0, fixed + within, element)


class Take:
    """Gives the bits of a source to a target."""

    def __init__(self, source, rest, some):
        self.source, self.at, self.rest, self.some, self.done = source, 0, rest, some, False

    def bits(self, count):
        self.at += count
        return self.source[self.at - count:self.at]

    def elements(self, width):
        """How many elements a dynamically sized part gets."""
        if self.done:
            return 0
        if width is None:
            return 1 if self.some else 0
        self.done = True
        return self.rest // width


def cast(bits, target):
    """The value of a cast, or None when the bits do not fit."""
    fixed, within, element = layout(target)
    spare = len(bits) - fixed
    if spare < 0 or (element is None and spare):
        return None
    rest = spare - within if spare else 0
    if rest < 0 or (element is not None and rest % element):
        return None
    take = Take(bits, rest, spare > 0)
    value = target.unpack(take)
    assert take.at == len(bits) or bounded(target), (len(bits), take.at)
    return value


def bounded(t):
    if isinstance(t, Rec):
        return any(bounded(p) for _, p in t.members)
    return isinstance(t, Items) and (getattr(t, "bound", None) is not None or bounded(t.element))


BYTE, INT = Vec(8, False, True, "byte"), Vec(32, False, True, "int")
SHORT = Vec(16, False, True, "shortint")
L8, B8, L16 = Vec(8), Vec(8, False), Vec(16)

TYPES = {
    "vector": Vec(32),
    "bits": Vec(32, False),
    "bytes": Fixed(BYTE, 0, 3),
    "nibbles": Fixed(Vec(4), 7, 0),
    "shorts": Fixed(SHORT, 1, 0),
    "one": Fixed(INT, 0, 0),
    "grid": Fixed(Fixed(L8, 2, 1), 0, 1),
    "record": Rec(BYTE, L16, L8),
    "odd": Rec(Vec(3), Vec(7, False), Vec(22)),
    "mixed": Rec(Vec(8, name="mode_t", cast="mode_t"), Vec(24, name="pair_t")),
    "nested": Rec(Rec(L8, Fixed(Vec(4), 0, 1)), Vec(16, False)),
    "records": Fixed(Rec(Vec(5), Vec(11)), 0, 1),
    "dyn_byte": Sized(BYTE, ""),
    "dyn_logic": Sized(L8, ""),
    "dyn_word": Sized(Vec(32), ""),
    "dyn_bit": Sized(Vec(1), ""),
    "queue_short": Sized(L16, "$"),
    "queue_byte": Sized(B8, "$"),
    "text": String(),
    "queue_record": Sized(Rec(L8, B8), "$"),
    "dyn_row": Sized(Fixed(L8, 0, 1), ""),
    "frame": Rec(L8, Sized(L8, "$"), L8),
    "frame_odd": Rec(Vec(3), Sized(Vec(12), ""), Vec(5)),
    "two_dynamic": Rec(L8, Sized(L8, ""), Sized(L16, "$"), B8),
    "marked": Rec(L8, String()),
    "queue_queue": Sized(Sized(L8, "$"), "$"),
    "array_queue": Fixed(Sized(L8, "$"), 0, 1),
    "queue_frame": Sized(Rec(L8, Sized(Vec(4), ""), name="piece_t"), "$"),
    # Where an element ends and the next one starts, two bits belong together.
    "joints": Rec(Vec(2), Fixed(Rec(Vec(1), Sized(Vec(3), "$"), Vec(1)), 0, 1), Vec(2)),
    "joints_bit": Rec(Vec(2, False), Fixed(Rec(Vec(1, False), Sized(Vec(3, False), ""),
                                               Vec(1, False)), 0, 1), Vec(2, False)),
    # The fixed-size sources fill this one without its queue.
    "headed": Rec(Vec(32), Sized(Sized(L8, ""), "$")),
    "assoc": Assoc(L16),
    "assoc_record": Assoc(Rec(L8, B8)),
}
# The named types inside them.
NAMED = {
    "mixed": ["typedef enum logic [7:0] { ONE = 1, TWO = 2 } mode_t;",
              "typedef struct packed { logic [10:0] u; logic [12:0] v; } pair_t;"],
    "queue_frame": ["typedef struct { logic [7:0] a; logic [3:0] b[]; } piece_t;"],
}
# An associative array is no target (6.24.3).
TARGETS = [name for name in TYPES if not name.startswith("assoc")]


def alike(a, b):
    """Whether a value of one type can be assigned to the other: such a cast
    converts the elements and takes no bits (6.22.4)."""
    if a is b or isinstance(a, Vec) and isinstance(b, Vec):
        return True
    if not isinstance(a, Items) or not isinstance(b, Items):
        return False
    if isinstance(a.element, Vec) and isinstance(b.element, Vec):
        same = (a.element.width, a.element.four, "signed" in a.element.name) == (
            b.element.width, b.element.four, "signed" in b.element.name)
        return same
    return a.element is b.element or alike(a.element, b.element)


def value_of(t, r, total):
    """A value of type `t` with `total` bits, or None."""
    if isinstance(t, Vec):
        return r.bits(total, t.four) if total == t.width else None
    if isinstance(t, Assoc):
        count = total // t.element.width
        if count * t.element.width != total:
            return None
        bits = [r.bits(t.element.width, t.four) for _ in range(count)]
        # Keys on both sides of zero.
        return {3 * k - count: cast(b, t.element) for k, b in enumerate(bits)}
    if isinstance(t, String) or isinstance(t, Rec) and isinstance(t.members[-1][1], String):
        head = t.members[0][1].width if isinstance(t, Rec) else 0
        if total < head or (total - head) % 8:
            return None
        text = "".join(chr(1 + r.below(255)) for _ in range((total - head) // 8))
        return [r.bits(head, True), text] if head else text
    value = cast(r.bits(total, t.four), t)
    # A 2-state part has no x or z to give.
    return value


# --- The tests --------------------------------------------------------------------------------

class Design:
    """One test: its declarations and statements, and what it prints."""

    def __init__(self, name, title, clauses="6.24.3"):
        self.name, self.title, self.clauses = name, title, clauses
        self.types, self.before, self.decls, self.code = [], [], [], []
        self.modules, self.expected, self.errors, self.exit = [], [], [], 0
        self.package = False  # Whether the types and `before` are in a package.
        self.warnings = []

    def type(self, name):
        if name not in self.types:
            self.types.append(name)
        return f"{name}_t"

    def print(self, label, t, path, value, into=None):
        """Prints a value, and records what it has to be."""
        lines = [f'$write("{label}:"); {t.show(path)} $display();']
        (self.code if into is None else into).extend(lines)
        self.expected.append(f"{label}:{t.text(value)}")

    def say(self, label, form, value, expected):
        self.code.append(f'$display("{label}: {form}", {value});')
        self.expected.append(f"{label}: {expected}")

    def body(self):
        types = []
        for t in TYPES:
            if t in self.types:
                types += [*NAMED.get(t, []), f"typedef {TYPES[t].spell(t + '_t')};"]
        before = [*types, *self.before]
        if self.package:
            before = ["package p;", *(f"  {b}" for b in before), "endpackage", "import p::*;"]
        initial = ["  initial begin", *(f"    {c}" for c in self.code), "  end"] if self.code else []
        return [*before, "module top;", *(f"  {d}" for d in self.decls), *initial,
                "endmodule", *self.modules]


def fits(source, target, totals, seed):
    """The first number of bits that both types can have, with the values."""
    for total in totals:
        value = value_of(source, Random(f"{seed} {total}"), total)
        if value is None:
            continue
        # The types decide what is left of the bits: a string has no zero byte.
        bits = source.pack(value)
        result = cast(bits, target)
        if result is not None and len(bits) == total:
            return value, result
    return None


def pairs(names, totals=(32,), seed=""):
    """(source, target, value, result) of the pairs that fit."""
    for source, target in names:
        found = fits(TYPES[source], TYPES[target], totals, f"{seed} {source} {target}")
        assert found, (source, target)
        yield source, target, *found


def type_files():
    for source in TYPES:
        d = Design(f"type_{source}", f"casts from the type '{source}' to every other one")
        d.decls.append(f"{d.type(source)} x;")
        for target in TARGETS:
            s, t = TYPES[source], TYPES[target]
            if alike(s, t):
                continue
            # With two dynamic types, a larger value as well.
            totals = [(32, 48, 64)] + ([(96, 80, 64)] if s.width is None and t.width is None else [])
            for k, sizes in enumerate(totals):
                found = fits(s, t, sizes, f"type {source} {target} {k}")
                if found is None:
                    continue
                value, result = found
                d.code += [*s.fill("x", value), f"{target} = {d.type(target)}'(x);"]
                d.print(target, t, target, result)
            d.decls.append(f"{d.type(target)} {target};")
        yield d


def width_files():
    for width in (1, 7, 8, 9, 31, 33, 63, 64, 65, 127, 128, 129, 200):
        for four in (True, False):
            d = Design(f"width_{width}_{'logic' if four else 'bit'}",
                       f"{width} bits of {'4' if four else '2'}-state types", "6.24.3 6.11.1")
            low = max(1, width // 3)
            types = {
                "vec": Vec(width, four),
                "rec": Rec(Vec(width - low, four), Vec(low, False)) if width > 1
                else Rec(Vec(1, four)),
                "each": Fixed(Vec(1, four), width - 1, 0),
                "all": Sized(Vec(1, four), "$"),
                "whole": Sized(Vec(width, four), ""),
                "mixed": Fixed(Vec(width, not four), 0, 0),
            }
            d.before = [f"typedef {t.spell(n + '_t')};" for n, t in types.items()]
            d.decls = [f"{n}_t {n};" for n in types]
            for source, target in (("vec", "rec"), ("rec", "vec"), ("vec", "each"), ("each", "rec"),
                                   ("vec", "all"), ("all", "vec"), ("all", "rec"), ("rec", "all"),
                                   ("rec", "whole"), ("whole", "rec"), ("each", "whole"),
                                   ("whole", "all"), ("rec", "mixed"), ("mixed", "vec")):
                s, t = types[source], types[target]
                value = cast(Random(f"{width} {four} {source} {target}").bits(width, s.four), s)
                d.code += [f"{source} = {s.literal(value)};", f"{target} = {target}_t'({source});"]
                d.print(f"{source} to {target}", t, target, cast(s.pack(value), t))
            yield d


def count_files():
    """From no bits at all to more than any loop is unrolled for."""
    for count in (0, 1, 2, 3, 63, 64, 65, 130):
        d = Design(f"count_{count}", f"{count} bytes in the dynamically sized parts")
        bits = 8 * count
        for source, target in (("dyn_byte", "dyn_logic"), ("dyn_byte", "queue_short"),
                               ("dyn_byte", "dyn_word"), ("queue_short", "dyn_byte"),
                               ("dyn_byte", "dyn_bit"), ("dyn_bit", "dyn_byte"),
                               ("text", "dyn_byte"), ("dyn_byte", "text"),
                               ("dyn_logic", "queue_queue"), ("queue_queue", "dyn_byte"),
                               ("dyn_byte", "queue_record"), ("queue_record", "dyn_byte"),
                               ("dyn_byte", "dyn_row"), ("dyn_row", "dyn_byte"),
                               ("dyn_byte", "frame"), ("frame", "dyn_byte"),
                               ("frame", "two_dynamic"), ("two_dynamic", "frame"),
                               ("dyn_byte", "array_queue"), ("array_queue", "dyn_byte"),
                               ("dyn_byte", "queue_frame"), ("queue_frame", "dyn_byte"),
                               ("dyn_byte", "marked"), ("assoc", "dyn_byte")):
            s, t = TYPES[source], TYPES[target]
            found = fits(s, t, (bits,), f"count {source} {target}")
            if found is None:
                continue
            value, result = found
            d.code += [*s.fill(source, value), f"{target} = {d.type(target)}'({source});"]
            d.type(source)
            d.print(f"{source} to {target}", t, target, result)
        d.type("frame")
        d.decls = [f"{n}_t {n};" for n in TYPES if n in d.types]
        # The same from a source whose size is known when compiling.
        whole, frame = Vec(bits + 16), TYPES["frame"]
        value = Random(f"count whole {count}").bits(whole.width, True)
        d.decls.append(f"logic [{whole.width - 1}:0] whole;")
        d.code += [f"whole = {whole.literal(cast(value, whole))};", "frame = frame_t'(whole);"]
        d.print("whole to frame", frame, "frame", cast(value, frame))
        yield d


FIXED = [("record", "vector"), ("vector", "record"), ("bytes", "record"), ("nested", "nibbles"),
         ("records", "bits"), ("odd", "shorts")]
DYNAMIC = [("frame", "dyn_byte"), ("dyn_byte", "frame"), ("queue_short", "records"),
           ("nested", "queue_byte"), ("text", "dyn_byte"), ("dyn_word", "text"), ("assoc", "bytes"),
           ("dyn_logic", "vector"), ("two_dynamic", "frame"), ("dyn_byte", "dyn_row")]


def place_files():
    def design(name, title, clauses, names, build):
        d = Design(f"place_{name}", f"{title}, with many types", f"6.24.3 {clauses}".strip())
        for k, (source, target, value, result) in enumerate(pairs(names, (32, 48), name)):
            s, t = TYPES[source], TYPES[target]
            build(d, k, d.type(source), d.type(target), lambda path: s.fill(path, value),
                  lambda path, into=None: d.print(f"{source} to {target}", t, path, result, into))
        return d

    def initial(d, k, s, t, fill, show):
        d.decls.append(f"{s} x{k}; {t} y{k};")
        d.code += [*fill(f"x{k}"), f"y{k} = {t}'(x{k});"]
        show(f"y{k}")
    yield design("initial", "an initial procedure", "9.2.1", FIXED + DYNAMIC, initial)

    def automatic(d, k, s, t, fill, show):
        d.code += ["begin", f"  automatic {s} x;", *fill("x"), "  begin",
                   f"    automatic {t} y = {t}'(x);"]
        show("y")
        d.code += ["  end", "end"]
    yield design("automatic", "automatic variables and their initial values", "6.21",
                 FIXED + DYNAMIC, automatic)

    def assignment(form, wait):
        def build(d, k, s, t, fill, show):
            d.decls.append(f"{s} x{k}, z{k}; {t} y{k};")
            d.code += [*fill(f"x{k}"), f"y{k} {form} {t}'(x{k});"]
            if wait:
                # The value of the cast was taken before.
                d.code += [f"x{k} = z{k};", wait]
            show(f"y{k}")
        return build
    yield design("nonblocking", "a nonblocking assignment", "10.4.2", FIXED + DYNAMIC,
                 assignment("<=", "#1;"))
    yield design("nonblocking_delay", "a nonblocking assignment with a delay", "10.4.2 9.4.5",
                 FIXED + DYNAMIC, assignment("<= #1", "#2;"))
    yield design("delay", "a blocking assignment with a delay", "10.4.1 9.4.5", FIXED + DYNAMIC,
                 assignment("= #1", ""))

    def process(header):
        def build(d, k, s, t, fill, show):
            d.decls += [f"{s} x{k}; {t} y{k};", header.format(y=f"y{k}", cast=f"{t}'(x{k})", k=k)]
            d.code += [*fill(f"x{k}"), f"go[{k}] = 1; #1;"]
            show(f"y{k}")
            if "bit [31:0] go;" not in d.decls:
                d.decls.insert(0, "bit [31:0] go;")
        return build
    yield design("always", "an always procedure with an event", "9.2.2.1", FIXED + DYNAMIC,
                 process("always @(posedge go[{k}]) {y} = {cast};"))
    yield design("always_ff", "an always_ff procedure", "9.2.2.4", FIXED + DYNAMIC,
                 process("always_ff @(posedge go[{k}]) {y} <= {cast};"))
    yield design("always_comb", "an always_comb procedure", "9.2.2.2", FIXED,
                 process("always_comb {y} = {cast};"))
    yield design("continuous", "a continuous assignment", "10.3", FIXED,
                 process("assign {y} = {cast};"))

    def function(d, k, s, t, fill, show):
        d.decls += [f"function automatic {t} f{k}({s} x);", f"  return {t}'(x);", "endfunction",
                    f"{s} x{k}; {t} y{k};"]
        d.code += [*fill(f"x{k}"), f"y{k} = f{k}(x{k});"]
        show(f"y{k}")
    yield design("function", "a function that returns the cast of its argument", "13.4.1",
                 FIXED + DYNAMIC, function)

    def static_function(d, k, s, t, fill, show):
        d.decls += [f"function static {t} f{k}({s} x);", f"  f{k} = {t}'(x);", "endfunction",
                    f"{s} x{k}; {t} y{k};"]
        d.code += [*fill(f"x{k}"), f"y{k} = f{k}(x{k});"]
        show(f"y{k}")
    yield design("static_function", "a static function that assigns its result", "13.4.1",
                 FIXED + DYNAMIC, static_function)

    def task(d, k, s, t, fill, show):
        d.decls += [f"task automatic t{k}(input {s} x, output {t} y);", f"  #1 y = {t}'(x);",
                    "endtask", f"{s} x{k}; {t} y{k};"]
        d.code += [*fill(f"x{k}"), f"t{k}(x{k}, y{k});"]
        show(f"y{k}")
    yield design("task", "an output argument of a task", "13.3", FIXED + DYNAMIC, task)

    def method(d, k, s, t, fill, show):
        d.before += [f"class box{k};", f"  static function {t} make({s} x);",
                     f"    return {t}'(x);", "  endfunction", f"  function void give({s} x, "
                     f"output {t} y);", f"    y = {t}'(x);", "  endfunction", "endclass"]
        d.decls.append(f"{s} x{k}; {t} y{k}, z{k}; box{k} o{k} = new;")
        d.code += [*fill(f"x{k}"), f"y{k} = box{k}::make(x{k}); o{k}.give(x{k}, z{k});"]
        show(f"y{k}")
        show(f"z{k}")
    yield design("method", "methods of a class", "8.6 8.10", FIXED + DYNAMIC, method)

    def package(d, k, s, t, fill, show):
        d.package = True
        d.before.append(f"function automatic {t} f{k}({s} x); return {t}'(x); endfunction")
        d.decls.append(f"{s} x{k}; {t} y{k};")
        d.code += [*fill(f"x{k}"), f"y{k} = p::f{k}(x{k});"]
        show(f"y{k}")
    yield design("package", "functions of a package", "26.2", FIXED + DYNAMIC, package)

    def fork(d, k, s, t, fill, show):
        d.decls.append(f"{s} x{k}; {t} y{k};")
        d.code += [*fill(f"x{k}"), f"fork y{k} = {t}'(x{k}); join"]
        show(f"y{k}")
    yield design("fork", "a branch of a fork", "9.3.2", FIXED + DYNAMIC, fork)

    def final(d, k, s, t, fill, show):
        d.decls += [f"{s} x{k}; {t} y{k};", "final begin"]
        lines = []
        show(f"y{k}", lines)
        d.decls += [*(f"  {n}" for n in fill(f"x{k}")), f"  y{k} = {t}'(x{k});", *(f"  {n}" for n in lines), "end"]
    yield design("final", "final procedures", "9.2.3", FIXED + DYNAMIC, final)

    def generate(d, k, s, t, fill, show):
        d.decls += [f"if (1) begin : g{k}", f"  {s} x; {t} y;", "  initial begin",
                    f"    #{k + 1};", *(f"    {n}" for n in fill("x")), f"    y = {t}'(x);",
                    "  end", "end"]
        d.code.append(f"#{1 if k else 2};")
        show(f"g{k}.y")
    yield design("generate", "a generate block, read by its name", "27.5", FIXED + DYNAMIC, generate)

    def variable(d, k, s, t, fill, show):
        d.decls += [f"function automatic {s} make{k}();", f"  {s} x;",
                    *(f"  {n}" for n in fill("x")), "  return x;", "endfunction",
                    f"{t} y{k} = {t}'(make{k}());"]
        show(f"y{k}")
    yield design("variable", "the initial value of a static variable", "6.8 10.5",
                 FIXED + DYNAMIC, variable)

    def interface(d, k, s, t, fill, show):
        d.before += [f"interface bus{k};", f"  {s} x; {t} y;",
                     f"  task automatic go(); y = {t}'(x); endtask", "endinterface"]
        d.decls.append(f"bus{k} b{k}();")
        d.code += [*fill(f"b{k}.x"), f"b{k}.go();"]
        show(f"b{k}.y")
    yield design("interface", "a task of an interface", "25.7", FIXED + DYNAMIC, interface)

    def port(d, k, s, t, fill, show):
        lines = []
        show("y", lines)
        d.modules += [f"module sub{k}(input var {t} y);", f"  always @(top.go) if (top.go == {k + 1}) "
                      "begin", *(f"    {n}" for n in lines), "  end", "endmodule"]
        if not d.decls:
            d.decls.append("int go = 0;")
        d.decls += [f"{s} x{k};", f"sub{k} s{k}(.y({t}'(x{k})));"]
        d.code += [*fill(f"x{k}"), f"#1 go = {k + 1}; #1;"]
    yield design("port", "the connection of an input port", "23.3.3", FIXED, port)

    d = Design("place_parameter", "constant expressions", "6.24.3 11.2.1 6.20")
    for k, (source, target, value, result) in enumerate(pairs(
            [("bytes", "vector"), ("vector", "bytes"), ("nibbles", "shorts"), ("grid", "bits"),
             ("shorts", "nibbles"), ("bits", "grid")], (32,), "parameter")):
        s, t = TYPES[source], TYPES[target]
        d.decls += [f"localparam {d.type(source)} X{k} = {s.literal(value)};",
                    f"localparam {d.type(target)} Y{k} = {target}_t'(X{k});"]
        d.print(f"{source} to {target}", t, f"Y{k}", result)
    yield d


def use_files():
    """What takes the value of a cast."""
    d = Design("use_element", "elements and members as targets", "6.24.3 7.2 7.4")
    for k, (source, target, value, result) in enumerate(pairs(FIXED + DYNAMIC, (32, 48), "elem")):
        s, t = TYPES[source], TYPES[target]
        d.decls += [f"{d.type(source)} x{k};", f"{d.type(target)} a{k}[2];",
                    f"struct {{ int n; {target}_t m; }} r{k};"]
        d.code += [*s.fill(f"x{k}", value), f"a{k}[1] = {target}_t'(x{k});",
                   f"r{k}.m = {target}_t'(x{k});"]
        d.print(f"{source} to {target}, element", t, f"a{k}[1]", result)
        d.print(f"{source} to {target}, member", t, f"r{k}.m", result)
    yield d

    d = Design("use_chain", "casts of casts", "6.24.3 6.24.1")
    for k, (source, target, value, result) in enumerate(pairs(
            [p for p in FIXED + DYNAMIC if p[0] != "assoc" and p[1] != "text"], (32, 48), "chain")):
        s, t = TYPES[source], TYPES[target]
        d.decls.append(f"{d.type(source)} x{k}; {d.type(target)} y{k};")
        again = cast(t.pack(result), s)
        d.code += [*s.fill(f"x{k}", value),
                   f"y{k} = {target}_t'({source}_t'({target}_t'(x{k})));"]
        d.print(f"{source} to {target}", t, f"y{k}", cast(s.pack(again), t))
    yield d

    d = Design("use_conditional", "branches of a conditional", "6.24.3 11.4.11")
    d.decls.append("bit c;")
    for k, (source, target, value, result) in enumerate(pairs(FIXED + DYNAMIC, (32, 48), "cond")):
        s, t = TYPES[source], TYPES[target]
        d.decls.append(f"{d.type(source)} x{k}; {d.type(target)} y{k}, z{k};")
        d.code += [*s.fill(f"x{k}", value), f"c = 1; y{k} = c ? {target}_t'(x{k}) : z{k};",
                   f"c = 0; z{k} = c ? z{k} : {target}_t'(x{k});"]
        d.print(f"{source} to {target}, first", t, f"y{k}", result)
        d.print(f"{source} to {target}, second", t, f"z{k}", result)
    yield d

    d = Design("use_argument", "input arguments of a task", "6.24.3 13.5")
    for k, (source, target, value, result) in enumerate(pairs(FIXED + DYNAMIC, (32, 48), "arg")):
        s, t = TYPES[source], TYPES[target]
        lines = []
        d.print(f"{source} to {target}", t, "y", result, lines)
        d.decls += [f"task automatic show{k}(int n, {d.type(target)} y);",
                    *(f"  {n}" for n in lines), "endtask", f"{d.type(source)} x{k};"]
        d.code += [*s.fill(f"x{k}", value), f"show{k}(1, {target}_t'(x{k}));"]
    yield d

    d = Design("use_compare", "operands of comparisons", "6.24.3 11.4.5 11.4.6")
    for k, (source, target, value, result) in enumerate(pairs(
            [("bits", "bytes"), ("shorts", "bits"), ("bytes", "shorts"), ("queue_byte", "bytes"),
             ("text", "dyn_byte"), ("queue_byte", "bits"), ("bits", "one")], (32,), "compare")):
        s, t = TYPES[source], TYPES[target]
        d.decls.append(f"{d.type(source)} x{k}; {d.type(target)} y{k};")
        d.code += [*s.fill(f"x{k}", value), f"y{k} = {t.literal(result)};"]
        d.say(f"{source} to {target}", "%b%b", f"{target}_t'(x{k}) == y{k}, "
              f"{target}_t'(x{k}) != y{k}", "10")
    yield d

    d = Design("use_join", "items of an array concatenation, and of new", "6.24.3 10.10 7.5.1")
    d.decls += [f"{d.type('record')} x; {d.type('dyn_byte')} d; byte f[6]; byte q[$];"]
    value, result = fits(TYPES["record"], TYPES["dyn_byte"], (32,), "join")
    shown = ["%0d" % (int(b, 2) - 256 * int(b[0])) for b in result]
    d.code += [f"x = {TYPES['record'].literal(value)};", "q = {8'd1, dyn_byte_t'(x), 8'd2};"]
    d.say("queue", "%p", "q", "'{1, " + ", ".join(shown) + ", 2}")
    d.code.append(f"f = {{{d.type('bytes')}'(x), 8'd3, 8'd4}};")
    d.say("array", "%p", "f", "'{" + ", ".join(shown) + ", 3, 4}")
    d.code.append("d = new[6](dyn_byte_t'(x));")
    d.say("new", "%p", "d", "'{" + ", ".join(shown) + ", 0, 0}")
    d.say("print", "%p", "bytes_t'(x)", "'{" + ", ".join(shown) + "}")
    yield d

    d = Design("use_expression", "operands of other operators", "6.24.3 11.3")
    d.decls.append(f"{d.type('bytes')} x; {d.type('dyn_byte')} d; bit [31:0] total;")
    d.code += ["x = '{1, 2, 3, 4};", "d = '{0, 0, 1, 0};"]
    d.say("sum", "%h", "int'(x) + int'(d)", "01020404")
    d.code.append("case (int'(x)) 32'h01020304: total = 1; default: total = 2; endcase")
    d.say("case", "%0d", "total", "1")
    d.say("inside", "%b", "int'(d) inside {[250:260]}", "1")
    d.code.append("if (int'(d) > 255) total = 7;")
    d.say("if", "%0d", "total", "7")
    d.code.append("total = 0; foreach (x[i]) total += int'(d) >> i;")
    d.say("loop", "%0d", "total", str(256 + 128 + 64 + 32))
    d.say("shift", "%h", "16'(int'(x) >> 8)", "0203")
    yield d

    d = Design("use_class", "class properties and queues of the type", "6.24.3 8.5 7.10")
    d.before += ["class box;", "  dyn_byte_t d; record_t r; int i; queue_byte_t q;", "endclass"]
    for name in ("dyn_byte", "record", "queue_byte"):
        d.type(name)
    d.decls += ["box o = new; record_t x; record_t list[$]; dyn_byte_t many[$]; byte m[int][];"]
    value, result = fits(TYPES["record"], TYPES["dyn_byte"], (32,), "class")
    bits = TYPES["record"].pack(value)
    d.code += [f"x = {TYPES['record'].literal(value)};", "o.d = dyn_byte_t'(x);",
               "o.r = record_t'(32'h01020304);", "o.i = int'(x);", "o.q = queue_byte_t'(x);",
               "list.push_back(record_t'(32'h0a0b0c0d));", "many.push_back(dyn_byte_t'(x));",
               "m[3] = dyn_byte_t'(x);"]
    d.print("dynamic", TYPES["dyn_byte"], "o.d", result)
    d.print("record", TYPES["record"], "o.r", cast(f"{0x01020304:032b}", TYPES["record"]))
    d.say("vector", "%b", "o.i", two_state(bits))
    d.print("queue", TYPES["queue_byte"], "o.q", cast(bits, TYPES["queue_byte"]))
    d.print("pushed record", TYPES["record"], "list[0]", cast(f"{0x0a0b0c0d:032b}",
                                                              TYPES["record"]))
    d.print("pushed array", TYPES["dyn_byte"], "many[0]", result)
    d.print("element", TYPES["dyn_byte"], "m[3]", result)
    yield d


def order_files():
    d = Design("order_once", "the operand is evaluated once", "6.24.3 11.3.5")
    for name in ("record", "bytes", "dyn_byte", "frame"):
        d.type(name)
    d.decls += ["int calls = 0, at = 0; bytes_t b; dyn_byte_t y; frame_t f; int v;",
                "record_t list[3] = '{'{1, 2, 3}, '{4, 5, 6}, '{7, 8, 9}};",
                "function automatic record_t next();", "  calls++; next = '{calls, calls, calls};",
                "endfunction", "function automatic dyn_byte_t many();",
                "  calls++; many = '{calls, 1, 2, 3};", "endfunction"]
    for label, code, show, expected in (
            ("vector", "v = int'(next());", "$sformatf(\"%h\", v)", "01000101"),
            ("array", "b = bytes_t'(next());", "$sformatf(\"%p\", b)", "'{2, 0, 2, 2}"),
            ("dynamic", "y = dyn_byte_t'(next());", "$sformatf(\"%p\", y)", "'{3, 0, 3, 3}"),
            ("structure", "f = frame_t'(many());", "$sformatf(\"%p\", f)", "'{a:4, b:'{1, 2}, c:3}"),
            ("array again", "b = bytes_t'(many());", "$sformatf(\"%p\", b)", "'{5, 1, 2, 3}"),
            ("index", "b = bytes_t'(list[at++]);", "$sformatf(\"%p\", b)", "'{1, 0, 2, 3}"),
            ("next index", "v = int'(list[at++]);", "$sformatf(\"%h\", v)", "04000506"),
            ("dynamic index", "y = dyn_byte_t'(list[at++]);", "$sformatf(\"%p\", y)",
             "'{7, 0, 8, 9}")):
        d.code.append(code)
        d.say(label, "%s", show, expected)
    d.say("calls", "%0d %0d", "calls, at", "5 3")
    yield d

    d = Design("order_itself", "a target that is its own source", "6.24.3 10.4.1")
    for name in ("queue_byte", "frame", "bytes", "grid", "two_dynamic"):
        d.type(name)
    d.decls.append("queue_byte_t q; frame_t f; bytes_t b; two_dynamic_t t; int v;")
    d.code += ["q = '{1, 2, 3, 4};", "q = queue_byte_t'(frame_t'(q));"]
    d.say("queue", "%p", "q", "'{1, 2, 3, 4}")
    d.code += ["b = '{1, 2, 3, 4};", "b = bytes_t'({b[3], b[2], b[1], b[0]});"]
    d.say("array", "%p", "b", "'{4, 3, 2, 1}")
    d.code += ["f = '{9, '{1, 2}, 8};", "f = frame_t'({f.c, f.b[1], f.b[0], f.a});"]
    d.say("structure", "%p", "f", "'{a:8, b:'{2, 1}, c:9}")
    d.code += ["f.b = {f.a, f.b, f.c};", "f = frame_t'(two_dynamic_t'(f));"]
    d.say("grown", "%p", "f", "'{a:8, b:'{8, 2, 1, 9}, c:9}")
    d.code += ["v = 1; v = int'(bytes_t'(v)) + int'(bytes_t'(v));"]
    d.say("vector", "%0d", "v", "2")
    yield d


def bound_files():
    d = Design("bound", "bounded queues drop what lies beyond the bound", "6.24.3 7.10.5")
    d.before = ["typedef byte three_t[$:2];", "typedef struct { byte a; byte b[$:1]; } head_t;",
                "typedef struct { byte a, b, c, d; } four_t;", "typedef byte loose_t[$];"]
    d.decls.append("three_t q; head_t h; four_t x = '{1, 2, 3, 4}; loose_t l;")
    for label, code, show, expected, warn in (
            ("queue", "q = «q»three_t'(x);", "q", "'{1, 2, 3}", "q"),
            ("member", "h = «h»head_t'(x);", "h", "'{a:1, b:'{2, 3}}", "h"),
            ("inner cast", "l = loose_t'(«l»three_t'(x));", "l", "'{1, 2, 3}", "l"),
            ("exact", "q = three_t'(24'h010203);", "q", "'{1, 2, 3}", None)):
        d.code.append(code)
        d.say(label, "%p", show, expected)
        if warn:
            d.warnings.append(warn)
    yield d


def codes(text):
    """The bytes of a text as %p prints them."""
    return ", ".join(str(ord(c)) for c in text)


def string_files():
    d = Design("string", "strings as arrays of bytes, and back", "6.24.3 6.16")
    d.before = ["typedef byte four_t[4];", "typedef byte dyn_t[];", "typedef byte unsigned queue_t[$];",
                "typedef logic [7:0] logic_t[];", "typedef shortint two_t[2];"]
    d.decls += ["string s, u; four_t f; dyn_t d; queue_t q; logic_t l; two_t h;",
                "function automatic string twice(string x); return {x, x}; endfunction"]
    d.code.append("s = \"abcd\";")
    for label, code, show, expected in (
            ("fixed", "f = four_t'(s);", "f", codes("abcd")),
            ("dynamic", "d = dyn_t'(s);", "d", codes("abcd")),
            ("queue", "q = queue_t'(s);", "q", codes("abcd")),
            ("4-state", "l = logic_t'(s);", "l", codes("abcd")),
            ("halves", "h = two_t'(s);", "h", f"{0x6162}, {0x6364}"),
            ("of a call", "d = dyn_t'(twice(\"ab\"));", "d", codes("abab")),
            ("of a concatenation", "d = dyn_t'(string'({s, \"!\"}));", "d", codes("abcd!")),
            ("of a method", "f = four_t'(s.toupper());", "f", codes("ABCD")),
            ("empty", "u = \"\"; d = dyn_t'(u);", "d", ""),
            ("a literal, fixed", "f = four_t'(\"wxyz\");", "f", codes("wxyz")),
            ("a literal, dynamic", "d = dyn_t'(\"hello\");", "d", codes("hello")),
            ("a literal, queue", "q = queue_t'(\"abc\");", "q", codes("abc"))):
        d.code.append(code)
        d.say(label, "%p", show, f"'{{{expected}}}")
    d.code += ["f = '{97, 0, 98, 99};", "d = '{120, 0, 121};", "q = '{0, 0};"]
    for label, value, expected in (("from fixed", "string'(f)", "abc"), ("from dynamic", "string'(d)", "xy"),
                                   ("from zeros", "string'(q)", ""), ("from slice", "string'(f[2:3])", "bc")):
        d.code.append(f"s = {value};")
        d.say(label, "%0d<%s>", "s.len(), s", f"{len(expected)}<{expected}>")
    yield d


def misfit_files():
    def design(name, title, clauses=""):
        d = Design(f"misfit_{name}", f"a size that does not fit: {title}", f"6.24.3 {clauses}".strip())
        d.exit = 2
        d.decls.append('final $display("final ran");')
        d.expected.append("final ran")
        return d

    # By the types: what the source has, and what the target would take.
    for name, title, source, bits, target in (
            ("fewer", "too few bytes for a vector", "dyn_byte", 24, "vector"),
            ("more", "too many bytes for a vector", "dyn_byte", 40, "vector"),
            ("empty", "no bytes for a structure", "dyn_byte", 0, "record"),
            ("element", "three bytes for elements of two", "dyn_byte", 24, "queue_short"),
            ("members", "fewer bytes than the members of a structure", "dyn_byte", 8, "frame"),
            ("member_element", "a rest that is no whole element", "dyn_byte", 40, "frame_odd"),
            ("record_element", "a rest that is no whole structure", "queue_byte", 24,
             "queue_record"),
            ("row", "a rest that is no whole row", "queue_byte", 24, "dyn_row"),
            ("inner", "fewer bits than the members of the one element", "dyn_bit", 4,
             "queue_frame"),
            ("bit", "one bit too many", "dyn_bit", 33, "bytes"),
            ("text", "a string that is too short", "text", 24, "bytes"),
            ("array", "an array of queues with too much", "array_queue", 48, "record"),
            ("assoc", "an associative array with too little", "assoc", 16, "bits")):
        s = TYPES[source]
        value = value_of(s, Random(name), bits)
        assert value is not None and cast(s.pack(value), TYPES[target]) is None, name
        d = design(name, title)
        d.decls.append(f"{d.type(source)} x; {d.type(target)} y;")
        d.code += [*s.fill("x", value), f"«y»y = {target}_t'(x);",
                   '$display("not reached");']
        d.errors.append(("y", "top", 0))
        yield d

    # By the place: an array of three bytes for a vector or a structure.
    def place(name, title, clauses, decls, code, scope="top", time=0, before=(), printed=()):
        d = design(name, title, clauses)
        d.expected[:0] = printed
        for used in ("dyn_logic", "record", "vector", "bytes"):
            d.type(used)
        d.before += before
        d.decls += ["dyn_logic_t x = '{1, 2, 3}; record_t y; vector_t v; int n;", *decls]
        d.code += [*code, '$display("not reached");']
        d.errors.append(("y", scope, time))
        return d
    yield place("nonblocking", "a nonblocking assignment", "10.4.2", [],
                ["#1;", "«y»y <= record_t'(x);", "#1;"], time=1)
    yield place("argument", "an argument", "13.5",
                ["task automatic t(record_t r); $display(\"not called\"); endtask"],
                ["«y»t(record_t'(x));"])
    yield place("function", "a returned value", "13.4.1",
                ["function automatic record_t f(dyn_logic_t d);", "  «y»return record_t'(d);",
                 "endfunction"], ["y = f(x);"])
    yield place("method", "a class method", "8.6", ["box o = new;"], ["v = o.f(x);"],
                before=["class box;", "  function int f(dyn_logic_t d);", "    «y»return int'(d);",
                        "  endfunction", "endclass"], scope="$unit")
    yield place("conditional", "the branch that is taken", "11.4.11", ["bit c = 1;"],
                ["y = c ? y : record_t'(x);", '$display("the other branch");',
                 "«y»y = c ? record_t'(x) : y;"], printed=["the other branch"])
    yield place("comparison", "an operand of a comparison", "11.4.5", [],
                ["«y»n = bytes_t'(x) == bytes_t'(32'd0);"])
    yield place("item", "an item of a concatenation", "10.10", ["byte q[$];"],
                ["«y»q = {8'd1, bytes_t'(x)};"])
    yield place("always_comb", "an always_comb procedure", "9.2.2.2",
                ["bit go;", "always_comb if (go) «y»v = vector_t'(x);"], ["#1 go = 1; #1;"], time=1)
    yield place("stream", "a stream", "11.4.14", ["record_t r;"],
                ["r = record_t'({>>{x, 8'd4}});", "«y»y = record_t'({<<8{x}});"])
    yield place("stream_row", "a stream that has no whole number of rows", "11.4.14",
                ["typedef byte rows_t[][2]; rows_t r;"], ["«y»r = rows_t'({>>{x}});"])


def bits_files():
    """The number of bits that a cast would take (20.6.2)."""
    dynamic = [name for name, t in TYPES.items() if t.width is None]
    d = Design("bits_type", "$bits of values of every dynamically sized type", "20.6.2 6.24.3")
    for name in dynamic:
        t = TYPES[name]
        d.decls.append(f"{d.type(name)} {name};")
        for total in (0, 8, 32, 56, 64, 96):
            value = value_of(t, Random(f"bits {name} {total}"), total)
            if value is None:
                continue
            d.code += t.fill(name, value)
            d.say(f"{name} of {total}", "%0d", f"$bits({name})", len(t.pack(value)))
    yield d

    d = Design("bits_place", "$bits of parts of values, in many places", "20.6.2 6.24.3")
    for name in ("frame", "two_dynamic", "queue_queue", "dyn_byte", "text"):
        d.type(name)
    d.before += ["class box;", "  dyn_byte_t d = new[3];", "  function int size(); return $bits(d); "
                 "endfunction", "endclass"]
    d.decls += ["frame_t f = '{1, '{2, 3}, 4}; two_dynamic_t t[2]; queue_queue_t q;",
                "dyn_byte_t d; text_t s = \"abc\"; box o = new; int n, k = 1; wire [31:0] w;",
                "assign w = $bits(s);", "function automatic int count(dyn_byte_t x); "
                "return $bits(x) / 8; endfunction",
                "task automatic show(int x); $display(\"argument: %0d\", x); endtask"]
    d.code += ["d = new[5]; t[1].b = new[2]; t[1].c = '{1, 2, 3}; q = '{'{1, 2}, '{3}, '{4, 5, 6}};"]
    for label, value, expected in (
            ("member", "$bits(f.b)", 16), ("structure", "$bits(f)", 32), ("element", "$bits(t[1])", 80),
            ("empty element", "$bits(t[0])", 16), ("member of it", "$bits(t[1].c)", 48),
            ("array", "$bits(t)", 96), ("inner queue", "$bits(q[2])", 24), ("queues", "$bits(q)", 48),
            ("element of none", "$bits(q[7])", 0), ("property", "$bits(o.d)", 24),
            ("method", "o.size()", 24), ("function", "count(d)", 5), ("string", "$bits(s)", 24),
            ("chosen", "$bits(t[k].b)", 16), ("expression", "$bits(d) * 2 + $bits(s)", 104),
            ("signed", "-$bits(d) < 0", 1), ("constant", "$bits(dyn_byte_t'(32'd0))", 32)):
        d.say(label, "%0d", value, expected)
    d.code.append("if ($bits(d) == 40) n = $bits(d) >> 3;")
    d.say("condition", "%0d", "n", 5)
    d.code += ["s = \"abcdef\"; #1;"]
    d.say("continuous", "%0d", "w", 48)
    d.code.append("show($bits(q) + 1);")
    d.expected.append("argument: 49")
    yield d


def stream_files():
    """Operands of streams give their bits as the sources of casts do."""
    names = [n for n, t in TYPES.items() if t.width is None]
    for block, title in ((None, ">>"), (8, "<< 8"), (3, "<< 3")):
        d = Design(f"stream_{'right' if block is None else f'left{block}'}",
                   f"operands of {title} of every dynamically sized type", "11.4.14.1 6.24.3")
        d.decls.append(f"{d.type('dyn_bit')} y;")
        form = "{>>{%s}}" if block is None else "{<<%d{%s}}" % (block, "%s")

        def stream(bits):
            if block is None:
                return bits
            # From the right, the leftmost block may be short (11.4.14.2).
            cuts = [bits[max(0, e - block):e] for e in range(len(bits), 0, -block)]
            return "".join(cuts)
        for name in names:
            t = TYPES[name]
            value = next(v for v in (value_of(t, Random(f"stream {name} {block}"), total)
                                     for total in (48, 64, 32)) if v is not None)
            d.decls.append(f"{d.type(name)} {name};")
            d.code += [*t.fill(name, value), f"y = {form % name};"]
            d.print(name, TYPES["dyn_bit"], "y", list(stream(t.pack(value))))
        # Several operands, and a stream in a stream.
        bits = {}
        for name in ("frame", "assoc", "text"):
            value = value_of(TYPES[name], Random(f"several {name} {block}"), 32)
            bits[name] = TYPES[name].pack(value)
            d.code += TYPES[name].fill(name, value)
        d.code.append(f"y = {form % 'frame, 5´b10110, assoc, text'};".replace("´", "'"))
        d.print("several", TYPES["dyn_bit"], "y",
                list(stream(bits["frame"] + "10110" + bits["assoc"] + bits["text"])))
        d.code.append(f"y = {form % 'frame, {<<4{assoc}}'};")
        inner = bits["assoc"]
        d.print("stream in it", TYPES["dyn_bit"], "y", list(stream(
            bits["frame"] + "".join(inner[e - 4:e] for e in range(len(inner), 0, -4)))))
        yield d

    d = Design("stream_cast", "casts of streams to unpacked types", "11.4.14 6.24.3")
    d.decls += [f"{d.type('record')} r; {d.type('dyn_byte')} x; {d.type('two_dynamic')} t;"]
    value = value_of(TYPES["dyn_byte"], Random("stream cast"), 32)
    bits = TYPES["dyn_byte"].pack(value)
    d.code += TYPES["dyn_byte"].fill("x", value)
    for target in ("record", "nested", "bytes", "records", "frame", "two_dynamic", "queue_record",
                   "queue_queue", "array_queue", "queue_frame", "dyn_row"):
        t = TYPES[target]
        d.decls.append(f"{d.type(target)} {target};")
        for label, form, given in (
                ("right", "{>>{x}}", bits), ("left", "{<<8{x}}", "".join(
                    bits[e - 8:e] for e in range(32, 0, -8))),
                ("parts", "{>>{x[3], x[0], x[1:2]}}", bits[24:] + bits[:24])):
            d.code.append(f"{target} = {target}_t'({form});")
            d.print(f"{target}, {label}", t, target, cast(given, t))
    yield d


ILLEGAL = [
    # name, why, clauses, declarations, the statement with «» where the error
    # is, the error.
    ("fixed_sizes", "both sizes are fixed and differ (6.24.3)", "6.24.3",
     ["typedef struct { byte a, b, c; } three_t;", "three_t x; int y;"], "y = int«»'(x);",
     "value of type 'three_t' cannot be converted to type 'int'"),
    ("fixed_target", "the sizes of the structures differ (6.24.3)", "6.24.3",
     ["typedef struct { byte a, b, c; } three_t;", "typedef struct { byte a, b; } two_t;",
      "three_t x; two_t y;"], "y = two_t«»'(x);",
     "value of type 'three_t' cannot be converted to type 'two_t'"),
    ("element", "seven bits are no whole element (6.24.3)", "6.24.3",
     ["typedef byte dyn_t[];", "bit [6:0] x; dyn_t y;"], "y = dyn_t«»'(x);",
     "value of type 'bit[6:0]' cannot be converted to type 'dyn_t' (aka 'byte$[]')"),
    ("members", "the members alone take more bits (6.24.3)", "6.24.3",
     ["typedef struct { int a; byte b[]; } head_t;", "bit [15:0] x; head_t y;"],
     "y = head_t«»'(x);",
     "value of type 'bit[15:0]' cannot be converted to type 'head_t'"),
    ("associative", "an associative array is no target (6.24.3)", "6.24.3",
     ["typedef byte map_t[int];", "int x; map_t y;"], "y = map_t«»'(x);",
     "value of type 'int' cannot be converted to type 'map_t' (aka 'byte$[int]')"),
    ("associative_member", "nor is a structure with one (6.24.3)", "6.24.3",
     ["typedef struct { int n; byte m[int]; } rec_t;", "bit [63:0] x; rec_t y;"],
     "y = rec_t«»'(x);",
     "value of type 'bit[63:0]' cannot be converted to type 'rec_t'"),
    ("associative_unpack", "nor does it take a part of a stream (11.4.14.3)", "11.4.14.3 6.24.3",
     ["byte m[int]; int x;"], "{>>{«»m}} = x;",
     "stream expression type 'byte$[int]' is not a bit-stream type"),
    ("class_target", "a class is no target (6.24.3)", "6.24.3 8.16",
     ["class box; int n; endclass", "int x; box y;"], "y = box«»'(x);",
     "value of type 'int' cannot be converted to type 'box'"),
    ("class_local", "a class with a local member is no source from outside (6.24.3)",
     "6.24.3 8.18", ["class box; local int n; endclass", "box x = new; int y;"],
     "y = int'(«»x);",
     "cannot use class type 'box' as a bit-stream because it has local or protected "
     "members that are not accessible in this context"),
    ("real_member", "a real is not of a bit-stream type (6.24.3)", "6.24.3",
     ["typedef struct { real r; } rec_t;", "rec_t x; bit [63:0] y;"], "y = 64«»'(x);",
     "cannot change width or signedness of non-integral expression (type is 'rec_t')"),
    ("bits_call", "a call that returns dynamically sized data is no argument of $bits (20.6.2)",
     "20.6.2", ["typedef byte dyn_t[];", "function automatic dyn_t f(); return {}; endfunction"],
     "$display(«»$bits(f()));", "$bits cannot use a function call with a dynamically sized return "
     "type (IEEE 1800-2023 20.6.2)"),
    ("bits_type", "nor is the name of such a type (20.6.2)", "20.6.2", ["typedef byte dyn_t[];"],
     "$display($bits(«»dyn_t));",
     "array query function '$bits' cannot be called on a dynamically sized type identifier"),
    ("event_member", "an event is not of a bit-stream type (6.24.3)", "6.24.3",
     ["typedef struct { event e; int n; } rec_t;", "rec_t x; int y;"], "y = int«»'(x);",
     "value of type 'rec_t' cannot be converted to type 'int'"),
]


def generated():
    yield from type_files()
    yield from width_files()
    yield from count_files()
    yield from place_files()
    yield from use_files()
    yield from order_files()
    yield from bound_files()
    yield from string_files()
    yield from misfit_files()
    yield from bits_files()
    yield from stream_files()


def header(name, title, clauses, extra, four=False, kind="simulation"):
    return ["/*", f":name: {PREFIX}{name}", f":description: {title}", ":tags: values streaming",
            f":type: {kind}", f":lrm: 1800-2023 {clauses}", ":oracle: spec", ":spec_check: ai",
            f":fourstate: {'yes' if four else 'no'}", ":nondeterministic: no",
            f":generator: gen_bitstream_cast_matrix.py@{VERSION}", ":top_module: top", *extra,
            "*/", "// Generated by tools/gen_bitstream_cast_matrix.py; change the generator, "
            "not this file."]


def design_files(d):
    name = PREFIX + d.name
    extra = [f":expected_stdout: @{name}.expected"]
    if d.exit:
        extra.append(f":expected_exit: {d.exit}")
    if d.errors or d.warnings:
        extra.append(f":expected_stderr: @{name}.stderr")
    body = d.body()
    four = any("x" in line or "z" in line for line in d.expected if ":" in line)
    lines, marks = [], {}
    for number, line in enumerate(header(d.name, d.title, d.clauses, extra, four) + body, 1):
        if "«" in line:
            start, end = line.index("«"), line.index("»")
            marks[line[start + 1:end]] = (number, start + 1)
            line = line[:start] + line[end + 1:]
        lines.append(line)
    yield f"{name}.sv", "\n".join(lines) + "\n"
    yield f"{name}.expected", "\n".join(d.expected) + "\n"
    if d.errors or d.warnings:
        yield f"{name}.stderr", "".join(
            [f"{name}.sv:{marks[m][0]}:{marks[m][1]}: warning: queue operation exceeds its "
             "declared bound\n" for m in d.warnings]
            + [f"{name}.sv:{marks[m][0]}: error: {MISFIT} [{scope} @ {time}ns]\n"
               for m, scope, time in d.errors])


def files():
    out = {}
    for d in generated():
        for name, text in design_files(d):
            assert name not in out, name
            out[name] = text
    for name, why, clauses, decls, statement, error in ILLEGAL:
        body = ["module top;", *(f"  {d}" for d in decls), f"  initial {statement}", "endmodule"]
        extra = [f":should_fail_because: {why}", ":expected_error: @"]
        text = header(f"illegal_{name}", f"illegal: {why}", clauses, extra, False,
                      "elaboration") + body
        line = next(n for n, t in enumerate(text, 1) if "«»" in t)
        column = text[line - 1].index("«»") + 1
        text[line - 1] = text[line - 1].replace("«»", "")
        text[text.index(":expected_error: @")] = f":expected_error: {line}:{column}: error: {error}"
        out[f"{PREFIX}illegal_{name}.sv"] = "\n".join(text) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in SUITE.glob(PREFIX + "*")} if SUITE.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = SUITE / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(SUITE / name)
        if not args.check:
            (SUITE / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
