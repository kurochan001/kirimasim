#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate streams of untagged unions held by other operands (11.4.14.1, #83).

11.4.14.1 turns a stream operand into bits recursively: arrays element by
element, structures and objects member by member, and an untagged union by
its first-declared member; 11.4.14.3 unpacks in the same order. A union is
not a bit-stream type (6.24.3), and slang ee345d42 took a union by its first
member only when it was a whole operand: it rejected a structure, array or
class that holds one, and its constant evaluation of an unpack into a union
failed with an internal error. The slang fork patch "Stream untagged unions
nested in structs, arrays and classes" takes the first member wherever the
recursion meets a union.

kirimasim does not run unpacked unions yet (no SIR layout), so the designs
that run are elaboration tests: slang accepts them with the patch and
rejects them without it. Each writes what a run prints by the standard in a
comment, for the day it runs. Constant evaluation needs no run-time union,
so those cases run and print.

Axes: the place of the union (a structure's member; the element of a fixed,
dynamic, queue or associative array; a class property; inside a nested
stream) x packing and unpacking (no unpacking into an associative array) x
a module's initial procedure, an automatic task, a function, a class method
and a package function. Constant cases: the shapes above and a whole union
(alone, and with a queue) in a constant function whose value sets a
localparam, a parameter, or another constant function. Legal neighbours that
pass without the patch: a whole union packed or unpacked. Illegal neighbours
that stay errors: a tagged union, a union whose first member is real, a
bit-stream cast, $bits, a union as the source of an unpack, and a target
narrower than the first members give.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "values"
VERSION = 1
PREFIX = "stream_union_member"
GENERATOR = f"gen_{PREFIX}_matrix.py"
CONTAINERS = ("initial", "task", "function", "class_method", "package_function")
TYPES = ["typedef union { byte m; int n; } un_t;",
         "typedef struct { byte p; un_t u; byte r; } su_t;",
         "class holder;", "  byte a;", "  un_t u;", "endclass"]
LOCALS = ["su_t s;", "un_t x, fa[1:0], da[], uq[$], au[int];", "holder o;", "byte t;",
          "bit [15:0] r16;", "bit [23:0] r24;"]
# Only the illegal neighbours use these.
EXTRA_TYPES = ["typedef union tagged { byte m; int n; } tu_t;", "typedef struct { tu_t v; } st_t;",
               "typedef union { real v; byte b; } ru_t;", "typedef struct { ru_t v; } sr_t;",
               "typedef bit [23:0] w24_t;"]
EXTRA_LOCALS = ["st_t st;", "sr_t sr;"]
STRUCT = ["s.p = 8'h0a;", "s.u.m = 8'h0b;", "s.r = 8'h0c;"]
# tag, description, statements, what a run prints, and whether the pinned
# slang without the patch accepts it too.
LEGAL = [
    ("pack_struct", "packing a structure with a union member",
     STRUCT + ["r24 = {>>{s}};", '$display("%h", r24);'], "0a0b0c", False),
    ("unpack_struct", "unpacking into a structure with a union member",
     ["{>>{s}} = 24'ha1b2c3;", '$display("%h %h %h", s.p, s.u.m, s.r);'], "a1 b2 c3", False),
    ("pack_fixed", "packing a fixed-size array of unions",
     ["fa[1].m = 8'he1;", "fa[0].m = 8'he0;", "r16 = {>>{fa}};", '$display("%h", r16);'],
     "e1e0", False),
    ("unpack_fixed_slices", "unpacking with << 8 into a fixed-size array of unions",
     ["{<<8{fa}} = 16'hbeef;", '$display("%h %h", fa[1].m, fa[0].m);'], "ef be", False),
    ("pack_dynamic", "packing a dynamic array of unions",
     ["da = new[2];", "da[0].m = 8'h44;", "da[1].m = 8'h55;", "r16 = {>>{da}};",
      '$display("%h", r16);'], "4455", False),
    ("unpack_dynamic", "unpacking into a dynamic array of unions",
     ["{>>{da}} = 24'h010203;",
      '$display("%0d %h %h %h", da.size(), da[0].m, da[1].m, da[2].m);'], "3 01 02 03", False),
    ("pack_queue", "packing a queue of unions",
     ["x.m = 8'h66;", "uq.push_back(x);", "x.m = 8'h77;", "uq.push_back(x);",
      "r16 = {>>{uq}};", '$display("%h", r16);'], "6677", False),
    ("unpack_queue", "unpacking into a queue of unions",
     ["{>>{uq}} = 24'h414243;",
      '$display("%0d %h %h %h", uq.size(), uq[0].m, uq[1].m, uq[2].m);'], "3 41 42 43", False),
    ("pack_associative", "packing an associative array of unions in index order",
     ["au[7].m = 8'h77;", "au[2].m = 8'h22;", "r16 = {>>{au}};", '$display("%h", r16);'],
     "2277", False),
    ("pack_property", "packing an object with a union property",
     ["o = new;", "o.a = 8'h31;", "o.u.m = 8'h32;", "r16 = {>>{o}};", '$display("%h", r16);'],
     "3132", False),
    ("unpack_property", "unpacking into an object with a union property",
     ["o = new;", "{>>{o}} = 16'h3334;", '$display("%h %h", o.a, o.u.m);'], "33 34", False),
    ("pack_nested", "packing a structure with a union member inside a nested stream",
     STRUCT + ["r24 = {<<8{{>>{s}}}};", '$display("%h", r24);'], "0c0b0a", False),
    ("unpack_nested", "unpacking into a byte and a nested stream of an array of unions",
     ["{>>{t, {<<8{fa}}}} = 24'h010203;", '$display("%h %h %h", t, fa[1].m, fa[0].m);'],
     "01 03 02", False),
    ("pack_whole", "packing a whole union and a byte",
     ["x.m = 8'h5a;", "r16 = {>>{x, 8'hc3}};", '$display("%h", r16);'], "5ac3", True),
    ("unpack_whole", "unpacking into a whole union",
     ["{>>{x}} = 8'h5a;", '$display("%h", x.m);'], "5a", True),
]
# Constant functions: tag, description, the body, the value it returns,
# and whether the pinned slang without the patch evaluates it too.
CONSTANT = [
    ("pack_struct", "packing a structure with a union member",
     ["su_t s;", "bit [23:0] r;"] + STRUCT + ["r = {>>{s}};", "return r;"], "000a0b0c", False),
    ("unpack_struct", "unpacking into a structure with a union member",
     ["su_t s;", "{>>{s}} = 24'ha1b2c3;", "return {s.p, s.u.m, s.r};"], "00a1b2c3", False),
    ("pack_fixed", "packing a fixed-size array of unions",
     ["un_t a[1:0];", "bit [15:0] r;", "a[1].m = 8'he1;", "a[0].m = 8'he0;",
      "r = {>>{a}};", "return r;"], "0000e1e0", False),
    ("unpack_queue", "unpacking into a queue of unions",
     ["un_t q[$];", "{>>{q}} = 24'h414243;",
      "return {8'(q.size()), q[0].m, q[1].m, q[2].m};"], "03414243", False),
    ("unpack_whole", "unpacking into a whole union",
     ["un_t u;", "{>>{u}} = 8'h5a;", "return u.m;"], "0000005a", False),
    ("unpack_whole_queue", "unpacking into a whole union and a queue of bytes",
     ["un_t u;", "byte q[$];", "{>>{u, q}} = {>>{8'h01, 8'h02, 8'h03}};",
      "return {u.m, q[0], q[1], 8'(q.size())};"], "01020302", False),
    ("pack_whole", "packing a whole union and a byte",
     ["un_t u;", "bit [15:0] r;", "u.m = 8'h5a;", "r = {>>{u, 8'hc3}};", "return r;"],
     "00005ac3", True),
]
PLACES = ("localparam", "parameter", "function")
# tag, description, container, statement, the text that names the place
# of the error, the message, the clause, and why it is an error.
ILLEGAL = [
    ("tagged", "streaming a structure that holds a tagged union", "initial",
     "t = {>>{st}};", "st}", "stream expression type 'st_t' is not a bit-stream type",
     "11.4.14.1", "a tagged union is not streamed by a member; 11.4.14.1 makes it an error"),
    ("first_member_real", "streaming a structure that holds a union whose first member is real",
     "task", "t = {>>{sr}};", "sr}", "stream expression type 'sr_t' is not a bit-stream type",
     "11.4.14.1", "the first member, a real, is not a type that a stream can take (11.4.14.1)"),
    ("cast", "a bit-stream cast of a structure with a union member", "function",
     "r24 = w24_t'(s);", "'(",
     "value of type 'su_t' cannot be converted to type 'w24_t' (aka 'bit[23:0]')",
     "6.24.3", "a union is not a bit-stream type, so neither is a structure holding one (6.24.3)"),
    ("bits", "$bits of a structure with a union member", "class_method",
     "r24 = $bits(s);", "s)",
     "$bits argument type 'su_t' is not a bit-stream type and so has no well-defined size in bits",
     "20.6.2 6.24.3", "$bits takes only bit-stream types, and a union is not one (20.6.2, 6.24.3)"),
    ("unpack_source", "a structure with a union member as the source of an unpack",
     "package_function", "{>>{r24}} = s;", " = ",
     "source type 'su_t' of streaming concatenation is not a bit-stream type", "11.4.14.3 6.24.3",
     "the source of an unpack is a stream or a bit-stream type, and a union is not one"
     " (11.4.14.3, 6.24.3)"),
    ("pack_too_wide", "packing a structure with a union member into 16 bits", "initial",
     "r16 = {>>{s}};", "{>>",
     "streaming operator target size 16 does not fit source size 24", "11.4.14.1",
     "the union gives the 8 bits of its first member, so the stream has 24 bits (11.4.14.1)"),
]


def design(container, statements, types=TYPES, locals_=LOCALS):
    """The lines of a design that runs the statements in the container."""
    body = ["    " + line for line in locals_ + statements]
    if container == "package_function":
        return (["package p;"] + ["  " + line for line in types]
                + ["  function automatic void run();"] + body
                + ["  endfunction", "endpackage", "module top;", "  initial p::run();", "endmodule"])
    lines = list(types)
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


def constant_design(place, body):
    """A constant function f with the body, whose value P prints."""
    function = (["  function automatic bit [31:0] f();"] + ["    " + line for line in body]
                + ["  endfunction"])
    lines = TYPES[:2]
    if place == "parameter":
        lines += ["module top #(parameter bit [31:0] P = f());"] + function
    elif place == "function":
        lines += ["module top;"] + function + ["  function automatic bit [31:0] g();",
                                               "    return f();", "  endfunction",
                                               "  localparam bit [31:0] P = g();"]
    else:
        lines += ["module top;"] + function + ["  localparam bit [31:0] P = f();"]
    return lines + ['  initial $display("%h", P);', "endmodule"]


def header(name, description, kind, lrm, extra):
    return ["/*", f":name: {name}", f":description: {description} (#83)",
            ":tags: values stream union", f":type: {kind}", f":lrm: 1800-2023 {lrm}",
            ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            ":issue: 83", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"] + extra + [
            "*/", f"// Generated by tools/{GENERATOR}; edit the generator."]


def sentence(description, where):
    return f"{description[0].upper()}{description[1:]}, in {where}"


def legal(tag, description, statements, prints, container):
    name = f"{PREFIX}_{tag}_{container}"
    where = "a " + container.replace("_", " ")
    lines = header(name, sentence(description, where), "elaboration", "11.4.14.1 11.4.14.3", [])
    lines += [f"// kirimasim does not run unpacked unions yet; a run prints: {prints}"]
    return {name + ".sv": "\n".join(lines + design(container, statements)) + "\n"}


def constant(tag, description, body, value, place):
    name = f"{PREFIX}_constant_{tag}_{place}"
    where = {"localparam": "a constant function that sets a localparam",
             "parameter": "a constant function that sets a parameter",
             "function": "a constant function called by another one"}[place]
    lines = header(name, sentence(description, where), "simulation", "11.4.14.1 11.4.14.3",
                   [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"])
    return {name + ".sv": "\n".join(lines + constant_design(place, body)) + "\n",
            name + ".expected": value + "\n", name + ".stderr": ""}


def illegal(tag, description, container, statement, needle, message, lrm, reason):
    name = f"{PREFIX}_{tag}"
    types, locals_ = TYPES + EXTRA_TYPES, LOCALS + EXTRA_LOCALS
    probe = header(name, description, "elaboration", lrm,
                   [":should_fail_because: x", ":expected_error: x"])
    lines = probe + design(container, [statement], types, locals_)
    number = next(i for i, line in enumerate(lines, 1) if line.strip() == statement)
    column = lines[number - 1].index(needle) + 1 + (1 if needle.startswith(" ") else 0)
    extra = [f":should_fail_because: {reason}",
             f":expected_error: {number}:{column}: error: {message}"]
    where = "a " + container.replace("_", " ")
    lines = header(name, sentence(description, where), "elaboration", lrm, extra)
    return {name + ".sv": "\n".join(lines + design(container, [statement], types, locals_)) + "\n"}


def files():
    out = {}
    for tag, description, statements, prints, _ in LEGAL:
        for container in CONTAINERS:
            out.update(legal(tag, description, statements, prints, container))
    for tag, description, body, value, _ in CONSTANT:
        for place in PLACES:
            out.update(constant(tag, description, body, value, place))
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
