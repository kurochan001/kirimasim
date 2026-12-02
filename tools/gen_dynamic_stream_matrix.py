#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of streaming with dynamically sized data (P5.1:
docs/notes/p5-dynamic-streaming-proposal.md; TEST_SUITE.md, "Mechanism
matrix").

  tools/gen_dynamic_stream_matrix.py           # writes the files
  tools/gen_dynamic_stream_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 11.4.14 to 11.4.14.4, 6.24.3; VALUE_SEMANTICS.md 8):
queues, dynamic arrays and strings stream their elements in index order,
element 0 in the most significant bits, a string as a dynamic array of
bytes; << reorders blocks from the right when packing and is inverted
when unpacking. A fixed-size target takes the stream left-aligned with
zeros on the right, and a wider stream is an error; a queue, dynamic
array or string target takes as few elements as hold the stream, zeros
on the right, a string leaving out zero bytes. Unpacking, the first
dynamically sized target takes the bits the fixed-size targets after it
do not need, in whole elements, the targets after it take what follows,
later dynamic targets are left empty, and fewer bits than the fixed-size
targets need is an error.

The axes: packing (the operand: a byte queue, a dynamic array of bits, a
4-state queue of 3-bit values, a string, a queue of strings, a fixed
value and a queue, an empty queue and a fixed value x >>, <<, << 8,
<< 3), each design writing every target that applies (a wider and an
equal fixed value, a string, a byte queue, a dynamic array of bits, a
cast to a queue type); unpacking (the source: a fixed value, a byte
queue, a string x >>, <<, << 8), each design unpacking into one queue, a
fixed value and a queue, a queue and a fixed value, two queues, and a
string and a fixed value; and the two run-time errors. The expected
output is computed here by the rules. All are simulation tests in
tests/suite/values/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "values"
PREFIX = "dynamic_stream_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

OPERATORS = {"right": (">>", 0), "left": ("<<", 1), "left8": ("<< 8", 8), "left3": ("<< 3", 3)}


def bits(value, width):
    return format(value, f"0{width}b")


def text_bits(text):
    return "".join(bits(ord(c), 8) for c in text)


# Packing operands: declarations, statements that fill them, the stream
# operands, the bits they give, and whether they hold X or Z.
OPERANDS = {
    "byte_queue": (["byte bq[$];"], ["bq = '{8'hC7, 8'h3F, 8'h01};"], "bq",
                   bits(0xC73F01, 24), False),
    "bit_array": (["bit ba[];"], ["ba = '{1, 0, 1, 1, 0};"], "ba", "10110", False),
    "logic_queue": (["logic [2:0] lq[$];"], ["lq = '{3'b1x0, 3'b011};"], "lq", "1x0011", True),
    "string": (["string st;"], ['st = "Hi!";'], "st", text_bits("Hi!"), False),
    "string_queue": (["string sq[$];"], ["sq = '{\"ab\", \"\", \"c\"};"], "sq", text_bits("abc"),
                     False),
    "fixed_and_queue": (["byte bq[$];"], ["bq = '{8'hC7, 8'h3F, 8'h01};"], "8'hA5, bq",
                        bits(0xA5C73F01, 32), False),
    "empty_queue": (["byte eq[$];"], [], "eq, 4'b1001", "1001", False),
}


def pack_reorder(stream, k):
    if k == 0:
        return stream
    out, n, j = "", len(stream), 0
    while j * k < n:
        hi = n - j * k
        out += stream[max(0, hi - k):hi]
        j += 1
    return out


def unpack_reorder(stream, k):
    if k == 0:
        return stream
    blocks = [stream[i:i + k] for i in range(0, len(stream), k)]
    return "".join(reversed(blocks))


def two_state(stream):
    return stream.replace("x", "0").replace("z", "0")


def elements(stream, width):
    count = -(-len(stream) // width)
    padded = stream.ljust(count * width, "0")
    return [padded[i * width:(i + 1) * width] for i in range(count)]


def string_of(stream):
    return "".join(chr(int(b, 2)) for b in elements(stream, 8) if int(b, 2) != 0)


def pack_design(operand, operator):
    declarations, fills, items, stream, four = OPERANDS[operand]
    text, k = OPERATORS[operator]
    stream = pack_reorder(stream, k)
    n = len(stream)
    lines = ["module top;", "  typedef bit bit_q_t[$];"] + [f"  {d}" for d in declarations]
    lines += ["  logic [63:0] wide;", f"  logic [{n - 1}:0] exact;"]
    if not four:
        lines += ["  string s;", "  byte bytes[$];", "  bit bs[];", "  bit cq[$];"]
    lines += ["  initial begin"] + [f"    {f}" for f in fills]
    expected = []
    s = f"{{{text} {{{items}}}}}"
    lines.append(f'    wide = {s}; $display("%b", wide);')
    expected.append(stream.ljust(64, "0"))
    lines.append(f'    exact = {s}; $display("%b", exact);')
    expected.append(stream)
    if not four:
        lines.append(f'    s = {s}; for (int i = 0; i < s.len(); i++) $write("%h ", s[i]); '
                     '$display("| %0d", s.len());')
        value = string_of(stream)
        expected.append("".join(f"{ord(c):02x} " for c in value) + f"| {len(value)}")
        lines.append(f'    bytes = {s}; foreach (bytes[i]) $write("%h ", bytes[i]); '
                     '$display("| %0d", bytes.size());')
        bs = elements(two_state(stream), 8)
        expected.append("".join(f"{int(b, 2):02x} " for b in bs) + f"| {len(bs)}")
        lines.append(f'    bs = {s}; foreach (bs[i]) $write("%b", bs[i]); '
                     '$display(" | %0d", bs.size());')
        expected.append(f"{two_state(stream)} | {n}")
        lines.append(f'    cq = bit_q_t\'({s}); foreach (cq[i]) $write("%b", cq[i]); '
                     '$display(" | %0d", cq.size());')
        expected.append(f"{two_state(stream)} | {n}")
    lines += ["  end", "endmodule"]
    return lines, expected


# Unpacking sources: the declaration and fill, and the bits.
SOURCES = {
    "fixed": ([], "48'h414243444546", text_bits("ABCDEF")),
    "byte_queue": (["byte src[$];", "initial src = '{8'h41, 8'h42, 8'h43, 8'h44, 8'h45, 8'h46};"],
                   "src", text_bits("ABCDEF")),
    "string": (["string src = \"ABCDEF\";"], "src", text_bits("ABCDEF")),
}
# Unpacking target lists: (name, kind, width) with kind fixed, queue or string.
TARGETS = {
    "one_queue": [("qa", "queue", 8)],
    "fixed_queue": [("f16", "fixed", 16), ("qa", "queue", 8)],
    "queue_fixed": [("qa", "queue", 8), ("f12", "fixed", 12)],
    "two_queues": [("qa", "queue", 8), ("qb", "queue", 8)],
    "string_fixed": [("ts", "string", 8), ("f4", "fixed", 4)],
}


def unpack(source, targets, k):
    fixed = sum(w for _, kind, w in targets if kind == "fixed")
    spare = len(source) - fixed
    share = None
    used = fixed
    for _, kind, w in targets:
        if kind != "fixed":
            share = spare // w
            used = fixed + share * w
            break
    stream = unpack_reorder(source[:used], k)
    position, first, out = 0, True, {}
    for name, kind, w in targets:
        if kind == "fixed":
            out[name] = stream[position:position + w]
            position += w
            continue
        count = share if first else 0
        first = False
        out[name] = [stream[position + i * w:position + (i + 1) * w] for i in range(count)]
        position += count * w
    return out


def show(name, kind):
    if kind == "fixed":
        return f'$write("%b ", {name});'
    if kind == "string":
        return (f'for (int i = 0; i < {name}.len(); i++) $write("%h", {name}[i]); '
                f'$write(" #%0d ", {name}.len());')
    return f'foreach ({name}[i]) $write("%h", {name}[i]); $write(" #%0d ", {name}.size());'


def expected_show(kind, value):
    if kind == "fixed":
        return f"{value} "
    if kind == "string":
        kept = [b for b in value if int(b, 2) != 0]
        return "".join(f"{int(b, 2):02x}" for b in kept) + f" #{len(kept)} "
    return "".join(f"{int(b, 2):02x}" for b in value) + f" #{len(value)} "


def unpack_design(source, operator):
    declarations, value, source_bits = SOURCES[source]
    text, k = OPERATORS[operator]
    lines = ["module top;", "  byte qa[$], qb[$];", "  string ts;", "  bit [15:0] f16;",
             "  bit [11:0] f12;", "  bit [3:0] f4;"] + [f"  {d}" for d in declarations]
    lines += ["  initial begin", "    #1;"]
    expected = []
    for name, targets in TARGETS.items():
        items = ", ".join(t for t, _, _ in targets)
        lines.append(f"    {{{text} {{{items}}}}} = {value};")
        lines.append("    " + " ".join(show(t, kind) for t, kind, _ in targets) +
                     f' $display("| {name}");')
        out = unpack(source_bits, targets, k)
        expected.append("".join(expected_show(kind, out[t]) for t, kind, _ in targets) +
                        f"| {name}")
    lines += ["  end", "endmodule"]
    return lines, expected


def error_design(kind):
    lines = ["module top;", "  byte bq[$], b3[$];", "  int x;", "  initial begin",
             "    bq = '{8'h01, 8'h02, 8'h03, 8'h04, 8'h05}; b3 = '{8'h01, 8'h02, 8'h03};"]
    if kind == "wider":
        lines.append("    x = {>> {bq}};")
        message = "stream is wider than its target"
    else:
        lines.append("    {>> {x, bq}} = b3;")
        message = "stream has fewer bits than its targets need"
    lines += ['    $display("not reached");', "  end", '  final $display("final ran");',
              "endmodule"]
    return lines, message


def header(name, description, extra=()):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: values streaming",
            ":type: simulation", ":lrm: 1800-2023 11.4.14 11.4.14.4 6.24.3", ":oracle: spec",
            ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
            f":generator: gen_dynamic_stream_matrix.py@{VERSION}", ":top_module: top",
            *extra, "*/",
            "// Generated by tools/gen_dynamic_stream_matrix.py; change the generator, not this "
            "file."]


def files():
    out = {}
    for operand, operator in itertools.product(OPERANDS, OPERATORS):
        name = f"{PREFIX}pack_{operand}_{operator}"
        lines, expected = pack_design(operand, operator)
        text = header(name, f"streaming {operand.replace('_', ' ')} with "
                      f"{OPERATORS[operator][0]} into fixed and dynamically sized targets",
                      [f":expected_stdout: @{name}.expected"]) + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    for source, operator in itertools.product(SOURCES, ("right", "left", "left8")):
        name = f"{PREFIX}unpack_{source}_{operator}"
        lines, expected = unpack_design(source, operator)
        text = header(name, f"unpacking a {source.replace('_', ' ')} with "
                      f"{OPERATORS[operator][0]} into dynamically sized targets",
                      [f":expected_stdout: @{name}.expected"]) + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    for kind in ("wider", "fewer"):
        name = f"{PREFIX}error_{kind}"
        lines, message = error_design(kind)
        text = header(name, f"a run-time error: {lines and message}",
                      [":expected_stdout: final ran", ":expected_exit: 2",
                       f":expected_stderr: @{name}.stderr"]) + lines
        line = next(i for i, l in enumerate(text, 1) if "{>> {" in l)
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.stderr"] = f"{name}.sv:{line}: error: {message} [top @ 0ns]\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in OUT.glob(PREFIX + "*")} if OUT.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = OUT / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(OUT / name)
        if not args.check:
            (OUT / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
