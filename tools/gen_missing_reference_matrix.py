#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix test of references to elements that a fixed-size
array does not have of TEST_SUITE.md ("Mechanism matrix") in
tests/suite/arrays/.

  tools/gen_missing_reference_matrix.py           # writes the files
  tools/gen_missing_reference_matrix.py --check   # exit 1 if a file differs from what it would write

A `ref` argument whose actual is such an element (13.5.2) reads the default
of the element's type and ignores writes, as the element itself does (7.4.5;
SIR_SPEC.md 5.8 and 8). So does a method called on an element that is a
queue or another container, which reaches it by reference too.

The axes: the type of the element; where the array is (a variable of a
module, a package, an interface, a class and an object, an automatic
variable, an argument by reference that is a variable or a property, one of
two dimensions); and the index (one inside, and below, above, unknown and one
whose low bits name an element). Each line has the value on entry, after a
write of the whole or a part, after a write through the reference passed on,
through a `const ref` argument, and the elements of the array at the end.

The expected outputs follow from the rules above, computed below. A
person checks them once for all the tests made from them (TEST_SUITE.md,
"Sampling by people").
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "arrays"
NAME = "missing_reference_matrix"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name: (the type; the elements 0 and 1 and what they show; the default; a
# write and what element 1 shows then; a write through the reference passed
# on, and the same; how a value v is shown)
TYPES = {
    "number": ("int", "10", "11", "10", "11", "0", "x = 5;", "5", "x += 2;", "7",
               '$sformatf("%0d", v)'),
    "vector": ("logic [7:0]", "8'h1a", "8'h1b", "1a", "1b", "xx", "x[3:0] = 4'h5;", "15",
               "x[7] = 1'b1;", "95", '$sformatf("%h", v)'),
    "wide": ("logic [99:0]", "100'h1a", "100'h1b", "0" * 23 + "1a", "0" * 23 + "1b", "x" * 25,
             "x = 100'h5;", "0" * 24 + "5", "x[99:96] = 4'hc;", "c" + "0" * 23 + "5",
             '$sformatf("%h", v)'),
    "wide_two_state": ("bit [99:0]", "100'h1a", "100'h1b", "0" * 23 + "1a", "0" * 23 + "1b",
                       "0" * 25, "x = 100'h5;", "0" * 24 + "5", "x++;", "0" * 24 + "6",
                       '$sformatf("%h", v)'),
    "real": ("real", "1.5", "2.5", "1.5", "2.5", "0.0", "x = 3.5;", "3.5", "x = x * 2.0;", "7.0",
             '$sformatf("%0.1f", v)'),
    "shortreal": ("shortreal", "1.5", "2.5", "1.5", "2.5", "0.0", "x = 3.5;", "3.5", "x += 1.0;",
                  "4.5", '$sformatf("%0.1f", v)'),
    "string": ("string", '"s0"', '"s1"', "<s0>", "<s1>", "<>", 'x = "new";', "<new>",
               'x = {x, "er"};', "<newer>", '$sformatf("<%s>", v)'),
    "handle": ("item", "item::made(10)", "item::made(11)", "10", "11", "null", "x = item::made(5);",
               "5", "x = item::made(x == null ? 6 : x.n + 1);", "6",
               'v == null ? "null" : $sformatf("%0d", v.n)'),
    "enumeration": ("enum_t", "A", "B", "1", "2", "0", "x = C;", "3", "x = x.prev();", "2",
                    '$sformatf("%0d", v)'),
    "packed": ("pair_t", "8'h1a", "8'h1b", "00011010", "00011011", "xxxxxxxx", "x.b = 4'h5;",
               "00010101", "x.a = 4'h7;", "01110101", '$sformatf("%b", v)'),
    "union": ("union_t", "one(10)", "one(11)", "10", "11", "0", "x.b = 5;", "5", "x.i = 700;",
              "700", '$sformatf("%0d", v.i)'),
    "structure": ("struct_t", "'{10, 4'ha, \"s0\"}", "'{11, 4'hb, \"s1\"}", "10,a,<s0>",
                  "11,b,<s1>", "0,x,<>", "x.a = 5;", "5,b,<s1>", "x = '{6, 4'h6, \"w\"};",
                  "6,6,<w>", '$sformatf("%0d,%h,<%s>", v.a, v.b, v.s)'),
    "row": ("row_t", "'{1, 2, 3}", "'{4, 5, 6}", "1,2,3", "4,5,6", "0,0,0", "x[1] = 9;", "4,9,6",
            "x = '{7, 8, 9};", "7,8,9", '$sformatf("%0d,%0d,%0d", v[0], v[1], v[2])'),
    "queue": ("queue_t", "'{10}", "'{11, 12}", "'{10}", "'{11, 12}", "'{}", "x.push_back(5);",
              "'{11, 12, 5}", "x = {x, 6};", "'{11, 12, 5, 6}", '$sformatf("%p", v)'),
    "dynamic": ("dynamic_t", "'{10}", "'{11, 12}", "'{10}", "'{11, 12}", "'{}", "x = new[3](x);",
                "'{11, 12, 0}", "x[0] = 1;", "'{1, 12, 0}", '$sformatf("%p", v)'),
    "associative": ("associative_t", "'{3: 10}", "'{4: 11}", "'{3:10}", "'{4:11}", "'{}",
                    "x[7] = 5;", "'{4:11, 7:5}", "x.delete(4);", "'{7:5}", '$sformatf("%p", v)'),
}
# name: (the element at index i, the array)
PLACES = {
    "module": ("m_{t}[i]", "m_{t}"),
    "package": ("pk::m_{t}[i]", "pk::m_{t}"),
    "interface": ("b.m_{t}[i]", "b.m_{t}"),
    "static_property": ("holder::s_{t}[i]", "holder::s_{t}"),
    "property": ("o.m_{t}[i]", "o.m_{t}"),
    "second_dimension": ("g_{t}[1][i]", "g_{t}[1]"),
    "first_dimension": ("g_{t}[i][1]", None),
    "automatic": ("l[i]", "l"),
    "reference": ("r[i]", "m_{t}"),
    "property_reference": ("r[i]", "o.m_{t}"),
}
INDICES = [("1", True), ("2", False), ("-1", False), ("64'sh1_0000_0001", False), ("'x", False)]

TEXT = """package pk;
  typedef enum { A = 1, B, C } enum_t;
  typedef struct packed { logic [3:0] a; bit [3:0] b; } pair_t;
  typedef union { int i; byte b; } union_t;
  typedef struct { int a; logic [3:0] b; string s; } struct_t;
  typedef int row_t[3];
  typedef int queue_t[$];
  typedef int dynamic_t[];
  typedef int associative_t[int];
  class item;
    int n;
    static function item made(int n); made = new; made.n = n; endfunction
  endclass
  function automatic union_t one(int n); one.i = n; endfunction
"""


def files():
    """The files, by name."""
    text = TEXT.splitlines()
    exp = []
    for t, row in TYPES.items():
        kind, zero, one, _, _, _, write, _, more, _, show = row
        text += [
            f"  typedef {kind} {t}_e;",
            f"  {t}_e m_{t}[2];",
            f"  function automatic string show_{t}({t}_e v); return {show}; endfunction",
            f"  function automatic string peek_{t}(const ref {t}_e v); return show_{t}(v); "
            "endfunction",
            f"  task automatic more_{t}(ref {t}_e x); {more} endtask",
            f"  task automatic use_{t}(ref {t}_e x);",
            f'    $write(" %s |", show_{t}(x)); {write} $write(" %s |", show_{t}(x));',
            f'    more_{t}(x); $write(" %s | %s |", show_{t}(x), peek_{t}(x));',
            "  endtask",
            f"  task automatic start_{t}(ref {t}_e a[2]); a[0] = {zero}; a[1] = {one}; endtask",
            f'  task automatic end_{t}(ref {t}_e a[2]); $display(" %s %s", show_{t}(a[0]), '
            f"show_{t}(a[1])); endtask",
            f"  task automatic by_reference_{t}(ref {t}_e r[2], input logic signed [63:0] i); "
            f"use_{t}(r[i]); endtask"]
    text += ["  class holder;",
             *(f"    {t}_e m_{t}[2]; static {t}_e s_{t}[2];" for t in TYPES), "  endclass",
             "endpackage", "", "interface bus;", "  import pk::*;",
             *(f"  {t}_e m_{t}[2];" for t in TYPES), "endinterface", "",
             "module top;", "  import pk::enum_t, pk::item, pk::holder;",
             *(f"  pk::{t}_e m_{t}[2], g_{t}[2][2];" for t in TYPES),
             "  bus b();", "  holder o = new;",
             "  logic signed [63:0] at[" + str(len(INDICES)) + "] = '{"
             + ", ".join(i for i, _ in INDICES) + "};", "  int fired;"]
    for t, row in TYPES.items():
        kind, zero, one, start0, start1, default, _, first, _, second, _ = row
        text += [f"  task automatic run_{t}();", f"    pk::{t}_e l[2];",
                 "    foreach (at[n]) begin", "      automatic logic signed [63:0] i = at[n];"]
        for place, (element, array) in PLACES.items():
            element = element.format(t=t)
            array = (array or "g_{t}[1]").format(t=t)
            call = (f"pk::by_reference_{t}({array}, i);" if place.endswith("reference")
                    else f"pk::use_{t}({element});")
            text.append(f'      pk::start_{t}({array}); $write("{t} {place} %0d:", n); {call} '
                        f"pk::end_{t}({array});")
        text += ["    end", "  endtask"]
        for n, (_, inside) in enumerate(INDICES):
            for place in PLACES:
                seen = [start1, first, second, second] if inside else [default] * 4
                exp.append(f"{t} {place} {n}: " + " | ".join(seen)
                           + f" | {start0} {second if inside else start1}")
    text += EXTRA.splitlines()
    text += ["  initial begin", *(f"    run_{t}();" for t in TYPES),
             "    containers();", "    waits();", "    assignments();", "    $finish(0);", "  end",
             "endmodule", ""]
    exp += EXPECTED_EXTRA
    head = [
        "/*",
        f":name: {NAME}",
        ":description: references to elements that a fixed-size array does not have read the "
        "default of the type and ignore writes, for every type of element, wherever the array is",
        ":tags: arrays",
        ":type: simulation",
        ":lrm: 1800-2023 7.4.5, 13.5.2, Table 7-1",
        ":oracle: spec",
        ":spec_check: ai",
        ":fourstate: yes",
        ":nondeterministic: no",
        f":generator: gen_missing_reference_matrix.py@{VERSION}",
        ":top_module: top",
        f":expected_stdout: @{NAME}.expected",
        "*/",
        "// Generated by tools/gen_missing_reference_matrix.py; change the generator, not this "
        "file.",
        "`timescale 1ns/1ns",
    ]
    return {f"{NAME}.sv": "\n".join(head + text), f"{NAME}.expected": "\n".join(exp) + "\n"}


# Methods of containers that are elements, waits and nonblocking assignments.
EXTRA = """  task automatic containers();
    pk::queue_t l[2];
    automatic int i = 2, n;
    m_queue[1] = '{1, 2}; l[1] = '{3};
    m_queue[i].push_back(5); m_queue[i].push_front(6); m_queue[i].insert(0, 7); l[i].push_back(8);
    m_queue[i].delete(); m_queue[i] = {4, 5}; m_queue[i][0] = 9; l[i][$] = 9;
    foreach (m_queue[i][j]) n++;
    $display("queue %0d %0d %0d %0d %0d", m_queue[i].size(), l[i].size(), m_queue[i][0], n,
             m_queue[i].sum());
    $write("pop %0d", m_queue[i].pop_front()); $display(" %0d", m_queue[i].pop_back());
    $display("queues %p %p", m_queue[1], l[1]);
    m_associative[1] = '{1: 2}; m_associative[i][3] = 4; m_associative[i].delete(1);
    $display("associative %0d %0d %p", m_associative[i].num(), m_associative[i].exists(3),
             m_associative[1]);
    m_dynamic[1] = '{1, 2}; m_dynamic[i] = new[4]; m_dynamic[i][0] = 5; m_dynamic[i].delete();
    $display("dynamic %0d %p", m_dynamic[i].size(), m_dynamic[1]);
  endtask
  task automatic watch(ref int x);
    @(x) fired++;
  endtask
  task automatic until_five(ref int x);
    wait (x == 5) fired += 10;
  endtask
  task automatic waits();
    automatic int i = 2;
    fired = 0; m_number = '{0, 0};
    fork
      watch(m_number[i]);
      until_five(m_number[i]);
      watch(m_number[1]);
      until_five(m_number[1]);
    join_none
    #1 m_number = '{5, 5}; #1 m_number[i] = 6; #1 $display("waits %0d", fired);
    disable fork;
  endtask
  task automatic update(ref static int x);
    x <= 8; x <= #2 9;
  endtask
  task automatic update_part(ref static logic [7:0] x);
    x[3:0] <= 4'h8; x[7:4] <= #2 4'h9;
  endtask
  task automatic assignments();
    automatic int i = 2;
    m_number = '{1, 2}; m_vector = '{8'h11, 8'h22};
    update(m_number[i]); update_part(m_vector[i]);
    #1 $display("updates %0d %0d %h %h", m_number[0], m_number[1], m_vector[0], m_vector[1]);
    #3 $display("updates %0d %0d %h %h", m_number[0], m_number[1], m_vector[0], m_vector[1]);
    update(m_number[1]); update_part(m_vector[1]);
    #1 $display("updates %0d %0d %h %h", m_number[0], m_number[1], m_vector[0], m_vector[1]);
    #3 $display("updates %0d %0d %h %h", m_number[0], m_number[1], m_vector[0], m_vector[1]);
  endtask
"""
EXPECTED_EXTRA = [
    "queue 0 0 0 0 0", "pop 0 0", "queues '{1, 2} '{3}", "associative 0 0 '{1:2}",
    "dynamic 0 '{1, 2}", "waits 11", "updates 1 2 11 22", "updates 1 2 11 22", "updates 1 8 11 28",
    "updates 1 9 11 98",
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", type=Path, default=OUT, help="another directory for the files")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = args.out / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_missing_reference_matrix: {path.relative_to(OUT.parent.parent.parent)} "
                      "is out of date; run tools/gen_missing_reference_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
