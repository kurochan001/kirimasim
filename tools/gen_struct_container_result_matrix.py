#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of functions that return containers of structures
(TEST_SUITE.md, "Mechanism matrix").

  tools/gen_struct_container_result_matrix.py           # writes the files
  tools/gen_struct_container_result_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 6.21, 7.6, 7.9.9, 7.10, 13.4.1): a function returns a
value of any data type, also a queue, dynamic array or associative array of
an unpacked structure. The return statement assigns it as an assignment to a
variable of the type does, and the name of the function is such a variable:
of each call if the function is automatic, and one that keeps its value if it
is static. A call is a value: a later change of the variable that the
function returned makes no difference to it.

The axes: the container (a queue, a bounded queue, a dynamic array, an
associative array indexed by int or by string, a queue of queues) x the
function (automatic, static, of a package, a class method, a static method, a
virtual method through a base handle, a function of an interface through a
virtual interface). Each of these designs makes the value in every way (a local variable,
the function's name, a pattern, another call) and uses it in every way (an
assignment, an initializer, an argument, a method, an element, a comparison,
a conditional, an element of another container, a value that is not used).
Designs of their own have what is not a matter of these axes: the set
expression of a cross (19.6.1.4), a parameterized class and super, handles
across collections, implicit sensitivity (9.2.2.2.1, 9.4.2.2), array methods
and system functions, $cast (6.24.2), containers in the structure.
The expected output is computed here by the rules. All are simulation tests
in tests/suite/proc/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "struct_result_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

CONTAINERS = {"queue": "[$]", "bounded": "[$:2]", "dynamic": "[]", "assoc": "[int]",
              "string_assoc": "[string]", "nested": "[$][$]"}
FUNCTIONS = ("automatic", "static", "package", "method", "static_method", "virtual", "interface")
WORDS = {"queue": "a queue", "bounded": "a bounded queue", "dynamic": "a dynamic array",
         "assoc": "an associative array", "string_assoc": "an associative array of strings",
         "nested": "a queue of queues"}
WHO = {"automatic": "an automatic function", "static": "a static function",
       "package": "a function of a package", "method": "a class method",
       "static_method": "a static method", "virtual": "a virtual method through a base handle",
       "interface": "a function of an interface through a virtual interface"}

TYPES = """  typedef struct { int n; string s; logic [69:0] w; int d[2]; } item_t;
  typedef item_t list_t@DIMS@;
  typedef item_t row_t[$];
  function automatic item_t mk(int v);
    mk.n = v; mk.s = $sformatf("s%0d", v); mk.w = 70'(v) << 66; mk.d = '{v, -v};
  endfunction"""


def key(c, k):
    """The index of element k."""
    return f'"k{k}"' if c == "string_assoc" else str(k)


def add(c, name, count):
    """Statements that add mk(k) for each k below count to an empty value."""
    loop = f"for (int k = 0; k < {count}; ++k)"
    if c in ("queue", "bounded"):
        return f"{loop} {name}.push_back(mk(k));"
    if c == "dynamic":
        return f"{name} = new[{count}]; {loop} {name}[k] = mk(k);"
    if c == "nested":
        return f"{loop} {name}.push_back('{{mk(k), mk(k + 10)}});"
    return f"{loop} {name}[{'$sformatf(%sk%%0d%s, k)' % (chr(34), chr(34)) if c == 'string_assoc' else 'k'}] = mk(k);"


def pattern(c):
    if c == "nested":
        return "'{'{mk(7)}, '{mk(8), mk(9)}}"
    if c in ("assoc", "string_assoc"):
        return f"'{{{key(c, 1)}: mk(7), {key(c, 2)}: mk(8)}}"
    return "'{mk(7), mk(8)}"


def bodies(c):
    """The functions: name, formal arguments and statements."""
    return [
        ("made", "int count", f"list_t r; {add(c, 'r', 'count')} return r;"),
        ("named", "int count", add(c, "named", "count")),
        ("written", "", f"return {pattern(c)};"),
        ("passed", "list_t from", "passed = from; return passed;"),
        ("either", "int count", "if (count > 2) return made(count - 1); return written();"),
    ]


class Model:
    """The values, as dictionaries from the index to the numbers held."""

    def __init__(self, c, static):
        self.c, self.static, self.kept = c, static, {}

    def index(self, k):
        return f"k{k}" if self.c == "string_assoc" else k

    def fresh(self, count):
        if self.c == "nested":
            return {k: [k, k + 10] for k in range(count)}
        # A bounded queue of three takes no more elements (7.10.5).
        most = min(count, 3) if self.c == "bounded" else count
        return {self.index(k): [k] for k in range(most)}

    def made(self, count):
        return self.fresh(count)

    def named(self, count):
        # The name of a static function keeps the value of the call before.
        if not self.static or self.c == "dynamic":
            return self.fresh(count)
        before, new = self.kept, self.fresh(count)
        if self.c in ("assoc", "string_assoc"):
            after = {**before, **new}
        else:
            rows = list(before.values()) + list(new.values())
            after = dict(enumerate(rows[:3] if self.c == "bounded" else rows))
        self.kept = after
        return dict(after)

    def written(self):
        if self.c == "nested":
            return {0: [7], 1: [8, 9]}
        if self.c in ("assoc", "string_assoc"):
            return {self.index(1): [7], self.index(2): [8]}
        return {0: [7], 1: [8]}

    def either(self, count):
        return self.made(count - 1) if count > 2 else self.written()


def size(c, name):
    return f"{name}.num()" if c in ("assoc", "string_assoc") else f"{name}.size()"


def show(value, c):
    """What the function `show` of a design prints of a value."""
    out = f"{len(value)}:"
    for index, row in value.items():
        for k, n in enumerate(row):
            at = f"{index}.{k}" if c == "nested" else f"{index}"
            out += f" {at}={n}/s{n}/{n << 66 & ((1 << 70) - 1):x}/{-n}"
    return out


def source(c, function):
    dims = CONTAINERS[c]
    static = function == "static"
    m = Model(c, static)
    at = "%0s" if c == "string_assoc" else "%0d"
    if c == "nested":
        each = ('foreach (v[i, k]) r = {r, $sformatf(" %0d.%0d=%0d/%s/%0h/%0d", i, k, v[i][k].n, '
                "v[i][k].s, v[i][k].w, v[i][k].d[1])};")
    else:
        each = (f'foreach (v[i]) r = {{r, $sformatf(" {at}=%0d/%s/%0h/%0d", i, v[i].n, v[i].s, '
                "v[i].w, v[i].d[1])};")
    lines = ["package types;", *TYPES.replace("@DIMS@", dims).splitlines(),
             "  function automatic void show(string what, list_t v);",
             f'    string r = $sformatf("%0d:", {size(c, "v")});', f"    {each}",
             '    $display("%s %s", what, r);', "  endfunction"]
    word = {"automatic": "function automatic", "static": "function static",
            "package": "function automatic", "method": "function",
            "static_method": "static function", "virtual": "virtual function",
            "interface": "function automatic"}[function]
    made = []
    for name, formals, body in bodies(c):
        made += [f"  {word} list_t {name}({formals});", f"    {body}", "  endfunction"]
    if static:
        # A static function's variables are static (6.21).
        made = [line.replace("list_t r; ", "list_t r; r.delete(); ") for line in made]
    top, call = [], ""
    if function == "package":
        lines += made
    lines.append("endpackage")
    if function in ("method", "static_method", "virtual"):
        lines += ["package classes;", "  import types::*;"]
        if function == "virtual":
            lines += ["  virtual class base;",
                      *(f"    pure virtual function list_t {name}({formals});"
                        for name, formals, _ in bodies(c)), "  endclass"]
        lines += ["  class maker" + (" extends base;" if function == "virtual" else ";"),
                  *("  " + line for line in made), "  endclass", "endpackage"]
        top = ["  import classes::*;"]
        if function == "static_method":
            call = "maker::"
        else:
            top += [f"  {'base' if function == 'virtual' else 'maker'} m;"]
            call = "m."
    if function == "interface":
        lines += ["interface source;", "  import types::*;", *made, "endinterface"]
        top = ["  source here();", "  virtual source m = here;"]
        call = "m."
    lines += ["module top;", "  import types::*;", *top]
    if function in ("automatic", "static"):
        lines += made
    lines += ["  function automatic int total(list_t v);",
              "    foreach (v[i" + (", k" if c == "nested" else "") + "]) total += v[i]"
              + ("[k]" if c == "nested" else "") + ".n;", "  endfunction",
              "  list_t held;", "  int zero;", "  initial begin"]
    if function in ("method", "virtual"):
        lines.append("    begin automatic maker made = new; m = made; end")
    expected = []

    def shows(what, statement, value):
        lines.append(f'    {statement} show("{what}", held);')
        expected.append(f"{what} {show(value, c)}")

    def prints(what, form, expression, text):
        lines.append(f'    $display("{what} {form}", {expression});')
        expected.append(f"{what} {text}")

    def sum_of(value):
        return sum(n for row in value.values() for n in row)

    shows("local", f"held = {call}made(3);", m.made(3))
    shows("name", f"held = {call}named(2);", m.named(2))
    shows("again", f"held = {call}named(1);", m.named(1))
    shows("pattern", f"held = {call}written();", m.written())
    shows("call", f"held = {call}either(3);", m.either(3))
    shows("other", f"held = {call}either(1);", m.either(1))
    shows("empty", f"held = {call}made(0);", {})
    shows("argument", f"held = {call}passed({call}made(2));", m.made(2))
    shows("itself", f"held = {call}passed(held);", m.made(2))
    lines.append(f'    begin automatic list_t v = {call}made(2); show("initializer", v); end')
    expected.append(f"initializer {show(m.made(2), c)}")
    lines.append(f'    show("direct", {call}made(1));')
    expected.append(f"direct {show(m.made(1), c)}")
    prints("total", "%0d", f"total({call}made(3))", sum_of(m.made(3)))
    prints("size", "%0d", size(c, f"{call}made(3)"), 3)
    row = f"{call}made(3)[{key(c, 1)}]" + ("[1]" if c == "nested" else "")
    n = 11 if c == "nested" else 1
    prints("element", "%0d %s %0d", f"{row}.n, {row}.s, {row}.d[zero]", f"{n} s{n} {n}")
    prints("equal", "%0d %0d", f"{call}made(2) == {call}made(2), {call}made(2) != {call}made(1)",
           "1 1")
    shows("conditional", f"held = zero == 0 ? {call}made(1) : {call}written();", m.made(1))
    lines += [f"    begin automatic list_t rows[$]; rows.push_back({call}made(2)); "
              f"rows.push_back({call}written());",
              '      held = rows[1]; show("second", held); show("first", rows[0]); end']
    expected += [f"second {show(m.written(), c)}", f"first {show(m.made(2), c)}"]
    if c in ("queue", "bounded", "dynamic", "nested"):
        parts = [*m.made(2).values(), *m.written().values()]
        joined = dict(enumerate(parts[:3] if c == "bounded" else parts))
        shows("joined", f"held = {{{call}made(2), {call}written()}};", joined)
        if c != "nested":
            lines.append(f"    begin automatic row_t some = {call}made(3).find with (item.n > 0); "
                         '$display("find %0d %s", some.size(), some[0].s); end')
            expected.append("find 2 s1")
    lines += [f"    void'({call}made(2));", f"    held = {call}made(1);"]
    if c == "string_assoc":
        lines.append('    held["k0"].n = 5;')
    elif c == "nested":
        lines.append("    held[0][0].n = 5;")
    else:
        lines.append("    held[0].n = 5;")
    changed = m.made(1)
    changed[m.index(0)][0] = None
    lines.append(f'    $display("copy %0d %0d", held[{key(c, 0)}]{"[0]" if c == "nested" else ""}.n, '
                 f"total({call}made(1)));")
    expected.append(f"copy 5 {sum_of(m.made(1))}")
    lines += ["  end", "endmodule"]
    return lines, expected


# Name: what it shows, the statements of module top, the lines printed.
USES = {
    "cross": ("the set expression of a cross reads a function's result", """
  bit [3:0] x; bit [1:0] y;
  covergroup cg(int n);
    a: coverpoint x; b: coverpoint y;
    c: cross a, b {
      function CrossQueueType low(int m);
        for (int i = 0; i < m; ++i) low.push_back('{i, i});
      endfunction
      bins one = low(3); bins two = low(n);
    }
  endgroup
  cg c;
  int k = 2;
  initial begin
    // 61 automatic bins and two of the cross.
    c = new(k); x = 1; y = 1; c.sample();
    $display("%0.3f", c.c.get_inst_coverage());
    x = 2; y = 2; c.sample();
    $display("%0.3f", c.c.get_inst_coverage());
    x = 3; y = 3; c.sample();
    $display("%0.3f", c.c.get_inst_coverage());
  end""", ["3.175", "3.175", "4.762"]),
    "parameterized_class": ("a method of a parameterized class, and super's in an override", """
  class bag #(type T = int);
    typedef struct { T v; int n; } entry_t;
    typedef entry_t list_t[$];
    list_t held;
    virtual function list_t all(); return held; endfunction
    function void add(T v); held.push_back('{v, held.size()}); endfunction
  endclass
  class ended extends bag#(string);
    virtual function list_t all();
      all = super.all(); all.push_back('{"end", -1});
    endfunction
  endclass
  bag#(string) s;
  bag#(int) i;
  ended e;
  initial begin
    e = new; s = e; i = new; s.add("x"); s.add("y"); i.add(5);
    $display("%0d %s %0d", s.all().size(), s.all()[$].v, s.held.size());
    i.held = i.all(); i.add(i.all()[0].v + 1);
    foreach (i.held[k]) $display("%0d %0d", i.all()[k].v, i.all()[k].n);
  end""", ["3 end 2", "5 0", "6 1"]),
    "handles": ("handles in the results of recursive calls outlive collections", """
  class box; int v; function new(int x); v = x; endfunction endclass
  typedef struct { box b; string s; } item_t;
  typedef item_t list_t[$];
  function automatic list_t mk(int n);
    box b;
    if (n == 0) return {};
    b = new(n); mk = mk(n - 1); mk.push_back('{b, $sformatf("%0d", n)});
  endfunction
  list_t q;
  int sum;
  initial begin
    for (int r = 0; r < 300; ++r) begin q = mk(50); sum += q[$].b.v + mk(5)[2].b.v; end
    $display("%0d %0d %s %0d", sum, q.size(), q[7].s, q[7].b.v);
  end""", ["15900 50 8 8"]),
    "sensitivity": ("implicit sensitivity and a wait read what the function reads", """
  typedef struct { int a; } item_t;
  typedef item_t list_t[$];
  int n, o, w;
  function automatic list_t mk(int k);
    repeat (k) mk.push_back('{k + n});
  endfunction
  always_comb o = mk(3)[1].a;
  always @* w = mk(n).size();
  initial begin
    #1 $display("%0d %0d", o, w);
    n = 4; #1 $display("%0d %0d", o, w);
    fork begin wait (mk(n).size() == 6); $display("six at %0t", $time); end #3 n = 6; join
    $display("%0d %0d", o, w);
  end""", ["3 0", "7 4", "six at 5", "9 6"]),
    "methods": ("array methods and system functions of a result", """
  typedef struct { int a; string s; } item_t;
  typedef item_t list_t[$];
  typedef item_t table_t[string];
  function automatic list_t mk(int k);
    for (int i = 0; i < k; ++i) mk.push_back('{i, $sformatf("s%0d", i)});
  endfunction
  function automatic table_t both(); both["b"] = '{1, "v"}; both["a"] = '{2, "w"}; endfunction
  string s;
  list_t q;
  int n[$];
  initial begin
    $display("%0d %0d", $size(mk(3)), both().num());
    $display("%0d %0d", both().exists("a"), both().exists("c"));
    q = mk(4).find_last with (item.a < 3); $display("%0d %s", q.size(), q[0].s);
    n = mk(4).find_index with (item.a > 1); $display("%0d %0d %0d", n.size(), n[0], n[1]);
    $display("%0d", mk(4).sum with (item.a));
    s = $sformatf("%p", mk(2)); $display("%s", s);
    $display("%s", both()["b"].s);
  end""", ["3 2", "1 0", "1 s2", "2 2 3", "6", "'{'{a:0, s:\"s0\"}, '{a:1, s:\"s1\"}}", "v"]),
    "cast": ("$cast of a result, to its type and to others, and a result not used", """
  typedef struct { int a; string s; } item_t;
  typedef item_t list_t[$];
  class other; endclass
  int calls, done;
  function automatic list_t mk(int k);
    ++calls;
    repeat (k) mk.push_back('{k, "u"});
  endfunction
  other o;
  list_t q;
  int n;
  initial begin
    done = $cast(q, mk(3)); $display("%0d %0d %0d", done, calls, q.size());
    // The types alone say that these fail; the value is evaluated all the same.
    done = $cast(o, mk(2)); $display("%0d %0d", done, calls);
    done = $cast(n, mk(2)); $display("%0d %0d", done, calls);
    void'(mk(1)); $display("%0d", calls);
  end""", ["1 1 3", "0 2", "0 3", "4"]),
    "containers": ("a structure with containers, and containers of containers", """
  typedef struct { int a; int d[]; string k[$]; } item_t;
  typedef item_t list_t[];
  typedef list_t table_t[string];
  function automatic list_t mk(int k);
    mk = new[k];
    foreach (mk[i]) begin mk[i].a = i; mk[i].d = new[i + 1]; mk[i].k = '{"x", "y"}; end
  endfunction
  function automatic table_t all(); all["x"] = mk(2); all["y"] = mk(3); endfunction
  function automatic list_t grow(list_t from, int k); grow = new[k](from); endfunction
  table_t o;
  list_t q;
  initial begin
    o = all(); $display("%0d %0d %0d", o.num(), o["x"].size(), o["y"].size());
    $display("%0d %s", all()["y"][2].d.size(), all()["x"][1].k[$]);
    q = grow(mk(1), 2); $display("%0d %0d %0d", q.size(), q[0].d.size(), q[1].d.size());
  end""", ["2 2 3", "3 y", "2 1 0"]),
}


def header(name, description):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc struct container",
            ":type: simulation", ":lrm: 1800-2023 7.5 7.8 7.10 13.4.1", ":issue: #442",
            ":oracle: spec", ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
            f":generator: gen_struct_container_result_matrix.py@{VERSION}",
            ":top_module: top", f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_struct_container_result_matrix.py; change the "
            "generator, not this file."]


def files():
    out = {}
    for c, function in itertools.product(CONTAINERS, FUNCTIONS):
        name = f"{PREFIX}{c}_{function}"
        lines, expected = source(c, function)
        text = header(name, f"{WORDS[c]} of structures as the result of {WHO[function]}") + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    for use, (what, body, expected) in USES.items():
        name = f"{PREFIX}in_{use}"
        text = [*header(name, f"Containers of structures as results: {what}"), "module top;",
                *body.strip("\n").splitlines(), "endmodule"]
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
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
