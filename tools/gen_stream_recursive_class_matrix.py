#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate streams of classes whose members lead back to them (11.4.14.1, #177).

11.4.14.1 streams a class handle by streaming its object's members in
turn, those of a base class first, and skips a null handle; only an
object hierarchy that has cycles has an undefined result. A class with a
member of its own type, such as a list node, therefore streams a chain of
objects that a null handle ends. slang ee345d42 rejected every class whose
member types lead back to it as not a bit-stream type; the slang fork
patch "Stream classes whose members lead back to them" accepts them in
streams, and keeps rejecting them in bit-stream casts, $bits and as the
source of an unpacking, where 6.24.3 gives them no size.

kirimasim does not run class handles in streams yet (the lowering reports
them as unsupported), so the legal designs are elaboration tests: slang
accepts them with the patch and rejects them without it. Each design
writes what a run prints by the standard in a comment, for the day it
runs.

Axes: the form (packing one node; packing and unpacking a chain of two;
two classes that lead to each other, with << 4; a structure and an array
that hold nodes; a derived class whose base leads back to itself; a node
inside a nested stream; unpacking into a node that is an object's
property) x a module's initial procedure, an automatic task, a function,
a class method and a package function. A legal neighbour that passes
without the patch too: a class whose members do not lead back to it.
Illegal neighbours that stay errors: a member that cannot be streamed,
local members, a bit-stream cast, $bits, and a node as the source of an
unpacking.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "values"
VERSION = 1
PREFIX = "stream_recursive_class"
GENERATOR = f"gen_{PREFIX}_matrix.py"
CONTAINERS = ("initial", "task", "function", "class_method", "package_function")
TYPES = ["class node;", "  bit [7:0] payload;", "  node next;", "endclass",
         "class holder;", "  node item;", "endclass",
         "typedef class pb;", "class pa;", "  byte x;", "  pb b;", "endclass",
         "class pb;", "  bit [3:0] y;", "  pa a;", "endclass",
         "class base;", "  base link;", "  byte v;", "endclass",
         "class leaf extends base;", "  byte w;", "endclass",
         "class flat;", "  byte f;", "endclass",
         "class bad;", "  real r;", "  bad next;", "endclass",
         "class sealed;", "  local bit [7:0] v;", "  sealed next;", "endclass",
         "typedef struct { node n; byte b; } s_t;"]
LOCALS = ["node a, c, arr[2];", "holder o;", "pa p;", "pb q;", "leaf l;", "flat fl;", "bad bd;",
          "sealed sl;", "s_t s;", "bit [7:0] r8;", "bit [11:0] r12;", "bit [15:0] r16;",
          "bit [23:0] r24;"]
# tag, description, statements, what a run prints, and whether the pinned
# slang without the patch accepts it too.
LEGAL = [
    ("pack_one", "packing one node whose link is null",
     ["a = new;", "a.payload = 8'h2a;", "r8 = {>>{a}};", '$display("%h", r8);'], "2a", False),
    ("pack_chain", "packing a chain of two nodes into a wider target",
     ["a = new;", "c = new;", "a.payload = 8'h11;", "c.payload = 8'h22;", "a.next = c;",
      "r24 = {>>{a}};", '$display("%h", r24);'], "112200", False),
    ("unpack_chain", "unpacking into a chain of two nodes",
     ["a = new;", "c = new;", "a.next = c;", "{>>{a}} = 16'hbeef;",
      '$display("%h %h", a.payload, c.payload);'], "be ef", False),
    ("pack_mutual", "packing two classes that lead to each other, with << 4",
     ["p = new;", "q = new;", "p.x = 8'h5c;", "q.y = 4'h9;", "p.b = q;", "r12 = {<<4{p}};",
      '$display("%h", r12);'], "9c5", False),
    ("pack_struct_array", "packing a structure and an array that hold nodes",
     ["s.n = new;", "s.n.payload = 8'h0a;", "s.b = 8'h0b;", "arr[1] = new;",
      "arr[1].payload = 8'h0c;", "r24 = {>>{s, arr}};", '$display("%h", r24);'],
     "0a0b0c", False),
    ("pack_derived", "packing a derived class whose base leads back to itself",
     ["l = new;", "l.v = 8'h33;", "l.w = 8'h44;", "r16 = {>>{l}};", '$display("%h", r16);'],
     "3344", False),
    ("pack_nested", "packing a node inside a nested stream",
     ["a = new;", "a.payload = 8'h01;", "r16 = {>>{8'h01, {<<{a}}}};", '$display("%h", r16);'],
     "0180", False),
    ("unpack_property", "unpacking into a node that is an object's property",
     ["o = new;", "o.item = new;", "{>>{o.item}} = 8'h99;", '$display("%h", o.item.payload);'],
     "99", False),
    ("pack_flat", "packing a class whose members do not lead back to it",
     ["fl = new;", "fl.f = 8'h6d;", "r8 = {>>{fl}};", '$display("%h", r8);'], "6d", True),
]
# tag, description, container, statement, the text that names the place
# of the error (and whether the error is after its first character), the
# message, and why it is an error.
ILLEGAL = [
    ("member_real", "packing a node whose class has a real member", "initial",
     "r8 = {>>{bd}};", "bd}", False,
     "stream expression type 'bad' is not a bit-stream type",
     "a real member cannot be streamed (11.4.14.1)"),
    ("local_member", "packing a node whose class has a local member", "task",
     "r8 = {>>{sl}};", "sl}", False,
     "cannot use class type 'sealed' as a bit-stream because it has local or protected "
     "members that are not accessible in this context",
     "its local member is not accessible here (11.4.14.1)"),
    ("cast", "a bit-stream cast of a node", "function",
     "r8 = byte'(a);", "'(", False,
     "value of type 'node' cannot be converted to type 'byte'",
     "a bit-stream cast needs a size, which a chain of nodes does not have (6.24.3)"),
    ("bits", "$bits of a node", "class_method",
     "r8 = $bits(a);", "a);", False,
     "$bits argument type 'node' is not a bit-stream type and so has no well-defined size "
     "in bits",
     "$bits takes the bit-stream types of 6.24.3, and a chain of nodes has no size (20.6.2)"),
    ("unpack_source", "unpacking a node as the source", "package_function",
     "{>>{r8}} = a;", " = a", True,
     "source type 'node' of streaming concatenation is not a bit-stream type",
     "the source of an unpacking is not a stream, so it needs a bit-stream type (11.4.14.3)"),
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
    return ["/*", f":name: {name}", f":description: {description} (#177)",
            ":tags: values stream class", ":type: elaboration", ":lrm: 1800-2023 11.4.14.1",
            ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            ":issue: 177", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"] + extra + [
            "*/", f"// Generated by tools/{GENERATOR}; edit the generator."]


def legal(tag, description, statements, prints, container):
    name = f"{PREFIX}_{tag}_{container}"
    where = container.replace("_", " ")
    lines = header(name, f"{description[0].upper()}{description[1:]}, in a {where}", [])
    lines += [f"// kirimasim does not run class handles in streams yet; a run prints: {prints}"]
    return {name + ".sv": "\n".join(lines + design(container, statements)) + "\n"}


def illegal(tag, description, container, statement, needle, after, message, reason):
    name = f"{PREFIX}_{tag}"
    probe = header(name, description, [":should_fail_because: x", ":expected_error: x"])
    lines = probe + design(container, [statement])
    number = next(i for i, line in enumerate(lines, 1) if line.strip() == statement)
    column = lines[number - 1].index(needle) + 1 + (1 if after else 0)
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
