#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of static random variables (RANDOMIZE_SPEC.md,
"Static random variables"; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_static_random_matrix.py           # writes the files
  tools/gen_static_random_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 18.4.2, 18.6.3, 18.8, 18.11): a static random variable
is one variable for all the objects of its class and of the classes derived
from it. Each randomize() that reaches it, through whichever object, gives
it a new value, once in a call however many of the objects hold it. Its
mode and, of a randc variable, the state of its permutation are static too.
One that is not active, or that a call does not name, is a value of the
state. randomize(v) can name one that is not declared rand.

The axes: the variable (vectors, of more than 64 bits, of four states, an
enumeration, a packed structure, randc of few and of many bits, a member of
an unpacked structure, one that is not rand) x the place that names it
(through a handle, alone and through `this` in a method and in a
constraint, by the name of the class, as one of a base class, of a
specialization, and of objects that a random handle of another holds). Each
design goes through the same steps with two objects, whose own variable `n`
a constraint ties to the static one, so that each step has an effect that
the other object can see. Every line of the output is 1 where the rules
hold. Further designs have several objects in one call, the forms of
constraints that name such a variable, and what waits for its changes. All
are simulation tests in tests/suite/proc/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "static_random_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name: (types, declaration, member that varies, what ties it to n, a value of
#        the whole variable, the n that belongs to it)
KINDS = {
    "vector": ("", "static rand bit [7:0] x;", "", "{x}[3:0] == {n}", "8'h35", 5),
    "wide": ("", "static rand bit signed [69:0] x;", "", "{x}[3:0] == {n}", "-70'sd11", 5),
    "logic": ("", "static rand logic [15:0] x = 16'h12f7;", "", "{x}[3:0] == {n}", "16'ha5c5", 5),
    "enum": ("typedef enum bit [2:0] {A = 1, B = 3, C = 6} e_t;", "static rand e_t x = C;", "",
             "{n} == 4'({x})", "B", 3),
    "packed": ("typedef struct packed {bit [3:0] hi, lo;} s_t;", "static rand s_t x;", "",
               "{x}.lo == {n}", "8'h35", 5),
    "cyclic": ("", "static randc bit [2:0] x;", "", "{n} == 4'({x})", "3'd5", 5),
    "wide_cyclic": ("", "static randc bit [11:0] x;", "", "{x}[3:0] == {n}", "12'h9a5", 5),
    "member": ("typedef struct {bit [7:0] w; rand bit [7:0] v;} m_t;", "static rand m_t x;", ".v",
               "{x}[3:0] == {n}", "'{8'h77, 8'h35}", 5),
    "plain": ("", "static bit [7:0] x;", "", "{x}[3:0] == {n}", "8'h35", 5),
}
PLACES = ("handle", "method", "this", "scope", "derived", "generic", "nested")

# What names the variable: in the class (its constraint and its methods), and
# in the module, of the object {o}.
INSIDE = {"handle": "x", "method": "x", "this": "this.x", "scope": "item::x", "derived": "x",
          "generic": "x", "nested": "x"}
OUTSIDE = {"handle": "{o}.x", "method": "{o}.x", "this": "{o}.x", "scope": "item::x",
           "derived": "{o}.x", "generic": "{o}.x", "nested": "{o}.p.x"}


def matrix(kind, place):
    """The steps of one variable, and how many lines they print."""
    types, declaration, member, tie, mark, n = KINDS[kind]
    rand = "rand" in declaration
    inside = INSIDE[place] + member
    generic = place == "generic"
    lines = ["package pk;"] + (["  " + types] if types else [])
    lines += [f"  class {'item #(int N = 1)' if generic else 'item'};", f"    {declaration}",
              "    rand bit [3:0] n;", "    constraint tie { " + tie.format(x=inside, n="n") + "; }"]
    in_method = place in ("method", "this", "derived")
    name = INSIDE[place]
    methods = [f"    function void mode(bit on); {name}{member}.rand_mode(on); endfunction",
               f"    function int is_on(); return {name}{member}.rand_mode(); endfunction",
               "    function int only(); return this.randomize(x); endfunction",
               f"    function int given(); return this.randomize() with "
               f"{{ {inside} == {VALUES[kind]}; }}; endfunction"]
    if not rand:
        methods = methods[2:3]
    if place == "derived":
        lines += ["  endclass", "  class more extends item;", *methods, "  endclass",
                  "  class other extends item;", "    rand bit [2:0] k;", *methods]
    elif in_method:
        lines += methods
    lines.append("  endclass")
    if place == "nested":
        lines += ["  class holder;", "    rand item p = new;", "  endclass"]
    first, second = {"derived": ("more", "other"), "generic": ("item#(2)", "item#(2)"),
                     "nested": ("holder", "holder")}.get(place, ("item", "item"))
    lines += ["endpackage", "module top;", "  import pk::*;", f"  {first} a = new;",
              f"  {second} b = new;"]
    if generic:
        lines.append("  item#(3) apart = new;")
    if place == "nested":
        lines.append("  item q;")
    a, b = (OUTSIDE[place].format(o=o) for o in "ab")
    own = (lambda o: f"{o}.p") if place == "nested" else (lambda o: o)
    na, nb = own("a") + ".n", own("b") + ".n"
    whole = {"nested": "a.p.x", "scope": "item::x"}.get(place, "a.x")

    def fits(path, number):
        return "(" + tie.format(x=path + member, n=number) + ")"

    def marked(path):
        return f"{path}.v == 8'h35 && {path}.w == 8'h77" if member else f"{path} == {mark}"

    def mode(o, path, on):
        return f"{o}.mode({on});" if in_method else f"{path}{member}.rand_mode({on});"

    def is_on(o, path):
        return f"{o}.is_on()" if in_method else f"{path}{member}.rand_mode()"

    # The modes of the variables of an object: a.p.rand_mode is p's own.
    def every(o, on):
        return f"q = {o}.p; q.rand_mode({on});" if place == "nested" else f"{o}.rand_mode({on});"

    def only(o, path):
        return f"{o}.only()" if in_method else f"{own(o)}.randomize(x)"

    body = []

    def step(text, value):
        body.append(f'$display("{text}: %0d", {value});')

    count = 40
    body += [f"repeat ({count}) begin", f"  ok &= a.randomize() && {fits(a, na)};",
             f"  seen[{a}{member}] = 1;",
             f"  ok &= b.randomize() && {fits(a, nb)} && {a}{member} === {b}{member};",
             f"  seen[{b}{member}] = 1;", "end"]
    step("shared", "ok")
    step("several values", "seen.size() > 1" if rand else "seen.size() == 1")
    if kind == "member":
        step("the other member", f"{whole}.w == 0")
    if kind == "cyclic":
        body += ["repeat (8 - 2 * 40 % 8) void'(a.randomize());", "ok = 1;",
                 "repeat (6) begin", "  met = 0;",
                 f"  repeat (4) begin void'(a.randomize()); met[{a}] = 1; "
                 f"void'(b.randomize()); met[{b}] = 1; end", "  ok &= &met;", "end"]
        step("one permutation", "ok")
    if kind == "wide_cyclic":
        body += ["seen.delete();", f"for (int i = 0; i < 4096 - 2 * {count}; i++) begin",
                 "  if (i % 2 == 0) void'(a.randomize()); else void'(b.randomize());",
                 f"  seen[{a}] = 1;", "end"]
        step("one permutation", f"seen.size() == 4096 - 2 * {count}")
    if rand:
        step("active", f"{is_on('a', a)} == 1 && {is_on('b', b)} == 1")
        body.append(f"{mode('a', a, 0)} {whole} = {mark};")
        step("one mode", f"{is_on('a', a)} == 0 && {is_on('b', b)} == 0")
        body += ["ok = 1;", f"repeat (8) ok &= b.randomize() && {marked(b)} && {nb} == {n};"]
        step("a value of the state", "ok")
        # By name it is random, and the mode stays.
        body += ["seen.delete();",
                 f"repeat (20) begin void'({only('b', b)}); seen[{a}{member}] = 1; end"]
        # Only n's value fits, which is not random in these calls.
        step("by name", (f"seen.size() == 1 && {nb} == {n} && {is_on('b', b)} == 0"
                         if kind in ("enum", "cyclic") else
                         f"seen.size() > 1 && {nb} == {n} && {is_on('b', b)} == 0"))
        body.append(every("b", 1))
        step("the mode of an object", f"{is_on('a', a)} == 1")
        body.append(every("a", 0))
        step("and back", f"{is_on('b', b)} == 0 && {nb.rsplit('.', 1)[0]}.n.rand_mode() == 1")
        body.append(every("a", 1))
        body.append(f"void'(b.randomize()); held = {b}{member};")
    else:
        body.append(f"{whole} = {mark};")
        body += ["ok = 1;", f"repeat (8) ok &= b.randomize() && {marked(b)} && {nb} == {n};"]
        step("a value of the state", "ok")
        body += ["seen.delete();",
                 f"repeat (20) begin void'({only('b', b)}); seen[{a}{member}] = 1; end"]
        step("by name", f"seen.size() > 1 && {nb} == {n}")
        body.append(f"held = {b}{member};")
    body.append("ok = 1;")
    body.append(f"repeat (8) ok &= {own('b')}.randomize(n) && {b}{member} === held && "
                f"{fits(b, nb)};")
    step("another by name", "ok")
    if rand:
        given = "b.given()" if in_method else (
            f"b.randomize() with {{ {'p.x' if place == 'nested' else 'x'}{member} == "
            f"{VALUES[kind]}; }}")
        body.append(f"ok = {given};")
        step("inline", f"ok && {a}{member} == {VALUES[kind]} && {fits(a, nb)}")
    body.append(f"held = {b}{member}; ok = b.randomize() with {{ "
                f"{'p.n' if place == 'nested' else 'n'} > 4; "
                f"{'p.n' if place == 'nested' else 'n'} < 4; }};")
    step("no solution", f"!ok && {a}{member} === held")
    if generic:
        body += [f"apart.x = {mark}; ok = 1;", "repeat (8) ok &= a.randomize() == 1;"]
        step("another specialization", "ok && " + marked("apart.x"))
    lines += ["  bit [69:0] held;", "  bit seen[bit [69:0]];", "  bit [7:0] met;", "  bit ok = 1;",
              "  initial begin"]
    lines += ["    " + line for line in body] + ["  end", "endmodule"]
    return lines, [line.split('"')[1].replace("%0d", "1") for line in body
                   if line.startswith("$display")]


# A value of the member that varies, which fits the constraint.
VALUES = {"vector": "8'hc9", "wide": "-70'sd4", "logic": "16'h8001", "enum": "e_t'(6)",
          "packed": "8'hc9", "cyclic": "3'd2", "wide_cyclic": "12'h123", "member": "8'hc9",
          "plain": "8'hc9"}


OBJECTS = """
class item;
  static rand bit [7:0] x;
  static randc bit [1:0] s;
  rand bit [7:0] n;
  constraint above { n > x; }
endclass
class holder;
  rand item p = new, q = new;
  rand item list[3];
  constraint sum { p.x + q.x == 8'd100; p.n == q.n + 1; }
  constraint far { foreach (list[i]) list[i].n == p.x + i + 1; }
  function new; foreach (list[i]) list[i] = new; endfunction
endclass
module top;
  holder h = new;
  item other = new;
  bit [3:0] met;
  bit ok = 1, moved;
  initial begin
    // Five objects of the class are in one call: one variable, and one step of
    // the permutation.
    repeat (6) begin
      met = 0;
      repeat (4) begin
        ok &= h.randomize();
        met[item::s] = 1;
        ok &= item::x inside {8'd50, 8'd178} && h.p.n == h.q.n + 1 && h.q.n > item::x;
        foreach (h.list[i]) ok &= h.list[i].n == 8'(item::x + i + 1);
      end
      ok &= &met;
    end
    $display("in one call: %0d", ok);
    // A handle that is not random leads to a value of the state.
    h.p.rand_mode(0); h.q.rand_mode(0); h.list.rand_mode(0);
    item::x = 50; h.p.n = 60; h.q.n = 59;
    foreach (h.list[i]) h.list[i].n = 51 + i;
    $display("of the state: %0d %0d", h.randomize(), item::x);
    // One random handle is enough.
    h.list.rand_mode(1);
    h.sum.constraint_mode(0);
    ok = 1; item::x = 0;
    repeat (4) begin
      ok &= h.randomize();
      moved |= item::x != 0;
      foreach (h.list[i]) ok &= h.list[i].n == 8'(item::x + i + 1);
    end
    $display("through one handle: %0d %0d", ok, moved);
    ok = other.randomize() with { x == 7; };
    $display("elsewhere: %0d %0d", ok, h.p.x);
  end
endmodule
"""
OBJECTS_OUT = ["in one call: 1", "of the state: 1 50", "through one handle: 1 1", "elsewhere: 1 7"]

FORMS = """
typedef enum {red = 4, green = 9} color_t;
class base;
  static rand int unsigned len = 3;
  static rand bit [7:0] wished;
  static constraint narrow { len inside {[1:5]}; }
endclass
class item extends base;
  static rand bit [7:0] a, b, c;
  static rand color_t color;
  static randc bit [3:0] turn;
  static rand struct packed {bit [3:0] hi, lo;} both;
  rand bit [7:0] list[];
  rand bit [7:0] m;
  constraint size { list.size() == len; foreach (list[i]) list[i] == wished + i; }
  constraint order { solve a before b; a < 200; b > a; b - a < 4; }
  constraint apart { unique {a, b, c}; }
  constraint often { c dist {8'd10 := 1, [8'd20:8'd29] :/ 1}; }
  constraint choice { if (color == green) both.lo == 1; else both.lo == 2; }
  constraint call { m == twice(a) + 8'(turn); }
  constraint wish { soft wished == 8'h44; soft both.hi == 7; }
  static function bit [7:0] twice(bit [7:0] v); return 2 * v; endfunction
  function bit holds();
    automatic bit good = len inside {[1:5]} && list.size() == len && b > a && b - a < 4 &&
                         c != a && c != b && (c == 10 || c inside {[20:29]}) &&
                         (color == green ? both == 8'h71 : color == red && both == 8'h72) &&
                         m == 8'(2 * a + turn) && wished == 8'h44;
    foreach (list[i]) good &= list[i] == 8'(wished + i);
    return good;
  endfunction
endclass
module top;
  item o = new, p = new;
  bit ok = 1;
  bit [15:0] turns;
  bit seen[color_t];
  initial begin
    repeat (3) begin
      turns = 0;
      repeat (8) begin
        ok &= o.randomize() && o.holds(); turns[item::turn] = 1; seen[item::color] = 1;
        ok &= p.randomize() && p.holds(); turns[item::turn] = 1; seen[item::color] = 1;
      end
      ok &= &turns;
    end
    $display("constraints: %0d %0d", ok, seen.size());
    // The block of a static mode and the soft items.
    o.narrow.constraint_mode(0);
    ok = p.randomize() with { len == 9; wished == 1; disable soft both; };
    $display("inline: %0d %0d %0d", ok, item::len, base::wished);
    // Everything by name but one.
    item::a = 11;
    ok = o.randomize(b, m, list, c) with { b == 13; };
    $display("by name: %0d %0d %0d %0d", ok, item::a, item::b, o.m == 8'(22 + item::turn));
    // Nothing is random, and the values are checked.
    $display("null: %0d", o.randomize(null));
    item::b = 90;
    $display("null: %0d", p.randomize(null));
  end
endmodule
"""
FORMS_OUT = ["constraints: 1 2", "inline: 1 9 1", "by name: 1 11 13 1", "null: 1", "null: 0"]

WAITS = """
module top;
  class item;
    static rand bit [3:0] x;
    static bit [3:0] last;
    bit [3:0] was, now;
    constraint other { x != last; }
    function void pre_randomize(); was = x; last = x; endfunction
    function void post_randomize(); now = x; endfunction
    task run(int n); repeat (n) begin #1; void'(this.randomize()); end endtask
  endclass
  class derived extends item; endclass
  item o;
  derived d = new;
  wire [3:0] seen = item::x;
  logic [3:0] doubled;
  int edges, changes;
  bit ok = 1;
  always_comb doubled = item::x + 4'd1;
  always @(item::x) changes++;
  always @(posedge item::x[0]) edges++;
  int ones;
  initial begin
    o = d;  // A handle of the base class on an object of the derived one.
    #1 changes = 0; edges = 0;
    for (int i = 0; i < 20; i++) begin
      automatic bit odd = item::x[0];
      ok &= i % 2 != 0 ? o.randomize(x) : o.randomize();
      ones += !odd && item::x[0];
      ok &= d.was != item::x && d.now == item::x;
      #1 ok &= seen == item::x && doubled == 4'(item::x + 1);
    end
    $display("waits: %0d %0d %0d", ok, changes, edges == ones);
    fork d.run(3); join_none
    changes = 0;
    @(item::x) $display("in a task: %0t", $time);
    #5 $display("changes: %0d", changes);
  end
endmodule
"""
WAITS_OUT = ["waits: 1 20 1", "in a task: 22", "changes: 3"]


def header(name, description):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc class random",
            ":type: simulation", ":lrm: 1800-2023 18.4.2 18.6.3 18.8 18.11", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no", ":issue: 462",
            f":generator: gen_static_random_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_static_random_matrix.py; change the generator, not this file."]


def files():
    out = {}

    def add(name, description, lines, expected):
        name = PREFIX + name
        out[name + ".sv"] = "\n".join(header(name, description) + lines) + "\n"
        out[name + ".expected"] = "\n".join(expected) + "\n"

    where = {"handle": "through a handle", "method": "alone in its class",
             "this": "through this in its class", "scope": "by the name of its class",
             "derived": "in classes derived from its class",
             "generic": "as one of a specialization", "nested": "through a random handle"}
    what = {"vector": "a static random vector", "wide": "a static random value of 70 bits",
            "logic": "a static random value of four states",
            "enum": "a static random enumeration", "packed": "a static random packed structure",
            "cyclic": "a static randc variable", "wide_cyclic": "a static randc variable of 12 bits",
            "member": "the random member of a static structure",
            "plain": "a static variable that is random by name only"}
    for kind, place in itertools.product(KINDS, PLACES):
        add(f"{kind}_{place}", f"{what[kind]}, named {where[place]}", *matrix(kind, place))
    for name, description, text, expected in (
            ("objects", "a static random variable that several objects of one call share", OBJECTS,
             OBJECTS_OUT),
            ("forms", "static random variables in the forms of constraints", FORMS, FORMS_OUT),
            ("waits", "what waits for a static random variable", WAITS, WAITS_OUT)):
        add(name, description, text.strip().split("\n"), expected)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="compare, and write nothing")
    check = parser.parse_args().check
    made = files()
    present = {path.name for path in OUT.glob(PREFIX + "*")}
    wrong = sorted(present - set(made)) + sorted(
        name for name, text in made.items()
        if name not in present or (OUT / name).read_text(encoding="utf-8") != text)
    if check:
        for name in wrong:
            print(f"differs: tests/suite/proc/{name}")
        return 1 if wrong else 0
    for name in present - set(made):
        (OUT / name).unlink()
    for name, text in made.items():
        (OUT / name).write_text(text, encoding="utf-8")
    print(f"{len(made)} files, {len(wrong)} changed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
