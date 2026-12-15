#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate streams whose class handles may be null (11.4.14.1, 11.4.14.3, #222).

11.4.14.1 skips a null class handle when a stream is packed, and 11.4.14.3
skips it when one is unpacked, so the bits that a handle gives or takes
are known only at run time. slang ee345d42 counted every handle as the
full width of its class and rejected streams whose other parts fit; the
slang fork patch "Size class handles in streams at run time" counts only
the parts whose size is known.

kirimasim does not run class handles in streams yet (the lowering reports
them as unsupported), so the legal designs are elaboration tests: slang
accepts them with the patch and rejects them without it. Each design
writes what a run prints by the standard in a comment, for the day it
runs.

Axes: the form (unpacking a null handle, a handle and a byte; packing a
null handle between two bytes, also as an object's property and inside a
nested stream; unpacking into a structure that holds a handle and into an
array of handles with << 8; a bit-stream cast; a source wider than the
fixed part) x a module's initial procedure, an automatic task, a function,
a class method and a package function. A legal neighbour that passes
without the patch too: a handle and a queue unpacked from a stream.
Illegal neighbours that stay errors: fixed parts wider than the other side,
and a cast to a width that a handle's 0 or 16 bits cannot give.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "values"
VERSION = 1
PREFIX = "stream_null_handle"
GENERATOR = f"gen_{PREFIX}_matrix.py"
CONTAINERS = ("initial", "task", "function", "class_method", "package_function")
TYPES = ["class C;", "  byte f, g;", "endclass", "class holder;", "  C h;", "endclass",
         "typedef struct { C h; byte b; } s_t;", "typedef bit [15:0] w16_t;",
         "typedef bit [23:0] w24_t;"]
LOCALS = ["C n, h, a[2];", "holder o;", "s_t s;", "byte t;", "byte q[$];", "bit [3:0] r4;",
          "bit [15:0] r16;", "bit [23:0] r24;"]
# tag, description, statements, what a run prints, and whether the pinned
# slang without the patch accepts it too.
LEGAL = [
    ("unpack_first", "unpacking into a null handle, a handle and a byte",
     ["h = new;", "{>>{n, h, t}} = 24'ha53c7e;",
      '$display("%0d %h %h %h", n == null, h.f, h.g, t);'], "1 a5 3c 7e", False),
    ("pack_middle", "packing a null handle between two bytes",
     ["r16 = {>>{8'h11, n, 8'h22}};", '$display("%h", r16);'], "1122", False),
    ("pack_property", "packing a null handle that is an object's property",
     ["o = new;", "r16 = {>>{8'h11, o.h, 8'h22}};", '$display("%h", r16);'], "1122", False),
    ("pack_nested", "packing a null handle inside a nested stream",
     ["r16 = {>>{8'h11, {<<{n}}, 8'h22}};", '$display("%h", r16);'], "1122", False),
    ("unpack_struct", "unpacking into a structure that holds a null handle",
     ["{>>{s}} = 8'h5a;", '$display("%0d %h", s.h == null, s.b);'], "1 5a", False),
    ("unpack_array_slice", "unpacking with << 8 into an array of null handles and a byte",
     ["{<<8{a, t}} = 8'h3c;", '$display("%0d %0d %h", a[0] == null, a[1] == null, t);'],
     "1 1 3c", False),
    ("pack_cast", "a bit-stream cast of a null handle and two bytes",
     ["t = 8'h4b;", "r16 = w16_t'({>>{n, t, t}});", '$display("%h", r16);'], "4b4b", False),
    ("unpack_wider_source", "unpacking a source wider than a null handle and a byte",
     ["{>>{n, t}} = 16'h1234;", '$display("%h", t);'], "12", False),
    ("unpack_with_queue", "unpacking a handle and a queue from a stream",
     ["h = new;", "{>>{h, q}} = {>>{8'h01, 8'h02, 8'h03}};",
      '$display("%h %h %0d %h", h.f, h.g, q.size(), q[0]);'], "01 02 1 03", True),
]
# tag, description, container, statement, the text that names the place
# of the error, the message, and why it is an error.
ILLEGAL = [
    ("unpack_too_narrow", "unpacking into a null handle and a byte from 4 bits", "initial",
     "{>>{n, t}} = 4'h1;", " = 4'h1",
     "streaming operator target size 8 does not fit source size 4",
     "the byte alone needs more bits than the source has (11.4.14.3)"),
    ("pack_too_wide", "packing a null handle and a byte into 4 bits", "task",
     "r4 = {>>{n, t}};", "{>>{n, t}}",
     "streaming operator target size 4 does not fit source size 8",
     "the byte alone is wider than the target (11.4.14.1)"),
    ("cast_never_fits", "a bit-stream cast to 24 bits of a handle and two bytes", "class_method",
     "r24 = w24_t'({>>{n, t, t}});", "'(",
     "streaming concatenation cannot be converted to type 'w24_t' (aka 'bit[23:0]')",
     "the stream has 16 or 32 bits, never the 24 of the type (6.24.3)"),
]


def design(container, statements):
    """The lines of a design that runs the statements in the container."""
    body = ["    " + line for line in LOCALS + statements]
    if container == "package_function":
        return (["package p;"] + ["  " + line for line in TYPES]
                + ["  function automatic void run();"] + body
                + ["  endfunction", "endpackage", "module top;", "  initial p::run();", "endmodule"])
    lines = list(TYPES)
    if container == "class_method":
        return (lines + ["class runner;", "  function void run();"] + body
                + ["  endfunction", "endclass", "module top;", "  initial begin",
                   "    runner x;", "    x = new;", "    x.run();", "  end", "endmodule"])
    if container in ("task", "function"):
        opening = "task automatic run();" if container == "task" else "function automatic void run();"
        return (lines + ["module top;", "  " + opening] + body
                + ["  endtask" if container == "task" else "  endfunction", "  initial run();",
                   "endmodule"])
    return lines + ["module top;", "  initial begin"] + body + ["  end", "endmodule"]


def header(name, description, extra):
    return ["/*", f":name: {name}", f":description: {description} (#222)",
            ":tags: values stream class", ":type: elaboration",
            ":lrm: 1800-2023 11.4.14.1 11.4.14.3", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no", ":issue: 222",
            f":generator: {GENERATOR}@{VERSION}", ":top_module: top"] + extra + [
            "*/", f"// Generated by tools/{GENERATOR}; edit the generator."]


def legal(tag, description, statements, prints, container):
    name = f"{PREFIX}_{tag}_{container}"
    where = container.replace("_", " ")
    lines = header(name, f"{description[0].upper()}{description[1:]}, in a {where}", [])
    lines += [f"// kirimasim does not run class handles in streams yet; a run prints: {prints}"]
    return {name + ".sv": "\n".join(lines + design(container, statements)) + "\n"}


def illegal(tag, description, container, statement, needle, message, reason):
    name = f"{PREFIX}_{tag}"
    probe = header(name, description, [":should_fail_because: x", ":expected_error: x"])
    lines = probe + design(container, [statement])
    number = next(i for i, line in enumerate(lines, 1) if statement in line)
    column = lines[number - 1].index(needle) + 1 + (1 if needle.startswith(" ") else 0)
    extra = [f":should_fail_because: {reason}",
             f":expected_error: {number}:{column}: error: {message}"]
    where = container.replace("_", " ")
    lines = header(name, f"{description[0].upper()}{description[1:]}, in a {where}", extra)
    return {name + ".sv": "\n".join(lines + design(container, [statement])) + "\n"}


def files():
    out = {}
    for tag, description, statements, prints, _ in LEGAL:
        for container in CONTAINERS:
            out.update(legal(tag, description, statements, prints, container))
    for case in ILLEGAL:
        out.update(illegal(*case))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    bad = False
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"{name}: run tools/{GENERATOR}", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
