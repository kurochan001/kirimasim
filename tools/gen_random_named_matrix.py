#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of randomize() with arguments (1800-2023 18.11, 18.11.1;
docs/notes/uvm-library-forms-proposal.md, B2; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_random_named_matrix.py           # writes the files
  tools/gen_random_named_matrix.py --check   # exit 1 if a file differs

The rules:
- only the variables that the call names are random, and every other property is state: it keeps
  its value, and the constraints read it;
- a named property is random also when its rand_mode is 0 or when it is not declared rand, and its
  mode is the same after the call;
- randomize(null) changes nothing and gives whether the constraints hold;
- pre_randomize runs, and post_randomize when the result is 1; those of an object behind a handle
  when the handle is named.

The object has one property of each kind, each with a constraint on it alone. A step starts from
values that all constraints allow, breaks some, calls, and prints the result, what the named
property holds, whether all others kept their values, and the counts of the hooks. No printed value
depends on a draw: a named property is broken before the call, and then only has to be allowed.

The axes: the named property x the call (through a handle, inside a method, and for inherited
properties through a handle of the base class). The steps, in every design: the call alone; with a
constraint that fixes the value; with another property broken, which fails; the same two values
with null."""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "random_named_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it whenever they change.
VERSION = 1

# name: (what it is, the value it holds, an assignment that breaks it, the check that it is allowed,
#        a constraint that fixes it, the value then printed, what is printed, is it inherited)
KINDS = {
    "a": ("inherited rand", "a = 99;", "a inside {[10:19]}", "a == 15", "a", "15", True),
    "q": ("inherited, not rand", "q = 99;", "q inside {[10:19]}", "q == 16", "q", "16", True),
    "b": ("rand", "b = 99;", "b inside {[10:19]}", "b == 17", "b", "17", False),
    "m": ("rand with mode 0", "m = 99;", "m inside {[10:19]}", "m == 18", "m", "18", False),
    "p": ("not rand", "p = 99;", "p inside {[10:19]}", "p == 14", "p", "14", False),
    "e": ("enumeration, not rand", "e = NONE;", "e inside {LOW, HIGH}", "e == HIGH", "e", "5",
          False),
    "c": ("randc", "c = 0;", "c inside {[4:7]}", "c == 6", "c", "6", False),
    "h": ("rand handle", "h.v = 99;", "h.v inside {[30:39]}", "h.v == 35", "h.v", "35", False),
    "g": ("handle, not rand", "g.v = 99;", "g.v inside {[30:39]}", "g.v == 36", "g.v", "36", False),
    "f": ("rand array", "f[1] = 99;", "f[0] inside {[10:19]} && f[1] inside {[10:19]}",
          "f[0] == 11; f[1] == 12", "f[0], f[1]", "11 12", False),
    "d": ("dynamic array, not rand", "d[1] = 99;", "d[0] inside {[10:19]} && d[1] inside {[10:19]}",
          "d[0] == 13; d[1] == 14", "d[0], d[1]", "13 14", False),
}
CALLS = ("handle", "method", "base")

CLASSES = """typedef enum bit [2:0] {NONE = 0, LOW = 2, HIGH = 5} level_t;
class leaf;
  rand bit [7:0] v;
  int pre, post;
  constraint allowed { v inside {[30:39]}; }
  function void pre_randomize(); pre++; endfunction
  function void post_randomize(); post++; endfunction
endclass
class base;
  rand bit [7:0] a;
  bit [7:0] q;
  int pre, post;
  constraint allowed_a { a inside {[10:19]}; }
  constraint allowed_q { q inside {[10:19]}; }
  function void pre_randomize(); pre++; endfunction
  function void post_randomize(); post++; endfunction
endclass
class item extends base;
  rand bit [7:0] b, m;
  bit [7:0] p;
  level_t e;
  randc bit [2:0] c;
  rand leaf h;
  leaf g;
  rand bit [7:0] f[2];
  bit [7:0] d[];
  constraint allowed_b { b inside {[10:19]}; }
  constraint allowed_m { m inside {[10:19]}; }
  constraint allowed_p { p inside {[10:19]}; }
  constraint allowed_e { e != NONE; }
  constraint allowed_c { c inside {[4:7]}; }
  constraint allowed_f { foreach (f[i]) f[i] inside {[10:19]}; }
  constraint allowed_d { foreach (d[i]) d[i] inside {[10:19]}; }
  function new(); h = new; g = new; d = new[2]; m.rand_mode(0); endfunction
  function void start();
    a = 10; q = 10; b = 10; m = 10; p = 10; e = LOW; c = 4; h.v = 30; g.v = 30;
    f = '{10, 10}; d = '{10, 10};
    pre = 0; post = 0; h.pre = 0; h.post = 0; g.pre = 0; g.post = 0;
  endfunction
  // How many properties differ from what start() gave them.
  function int changed();
    return 32'(a != 10) + 32'(q != 10) + 32'(b != 10) + 32'(m != 10) + 32'(p != 10)
      + 32'(e != LOW) + 32'(c != 4) + 32'(h.v != 30) + 32'(g.v != 30)
      + 32'(f[0] != 10 || f[1] != 10) + 32'(d[0] != 10 || d[1] != 10);
  endfunction
  function string hooks();
    return $sformatf("%0d/%0d h %0d/%0d g %0d/%0d", pre, post, h.pre, h.post, g.pre, g.post);
  endfunction
@METHODS@endclass
""".split("\n")


def design(name, call):
    what, broken, allowed, fixed, shown, value, inherited = KINDS[name]
    other = "b" if name != "b" else "a"  # The property that the failing steps break.
    text = CLASSES[:]
    at = next(k for k, line in enumerate(text) if line.startswith("@METHODS@"))
    calls = {"alone": f"randomize({name})", "fixed": f"randomize({name}) with {{ {fixed}; }}",
             "null": "randomize(null)"}
    methods = []
    if call == "method":
        methods = [f"  function int call_{k}(); return {v}; endfunction" for k, v in calls.items()]
        calls = {k: f"o.call_{k}()" for k in calls}
    else:
        calls = {k: ("o." if call == "handle" else "r.") + v for k, v in calls.items()}
    text[at:at + 1] = [*methods, "endclass"]
    form = " ".join(["%0d"] * len(shown.split(", ")))
    values = ", ".join("o." + s for s in shown.split(", "))
    allowed = " && ".join("o." + part for part in allowed.split(" && "))
    lines, expected = [], []
    of = {"h": "h", "g": "g"}.get(name)

    def hooks(ran, ok):
        counts = {k: (1 if ran and of == k else 0, 1 if ran and ok and of == k else 0)
                  for k in ("h", "g")}
        return (f"1/{int(ok)} h {counts['h'][0]}/{counts['h'][1]} "
                f"g {counts['g'][0]}/{counts['g'][1]}")

    def step(label, before, key, extra, values_expected):
        lines.append(f"o.start(); {before} result = {calls[key]};")
        lines.append(f'$display("{label} %0d {extra[0]} %s", result, {extra[1]}, o.hooks());')
        expected.append(f"{label} {values_expected}")

    step("alone", f"o.{broken}", "alone", ("%b", f"{allowed} && o.changed() <= 1"),
         "1 1 " + hooks(True, True))
    step("fixed", "", "fixed", (form + " %0d", f"{values}, o.changed()"),
         f"1 {value} 1 " + hooks(True, True))
    step("failed", f"o.{other} = 99;", "alone", ("%0d %0d", f"o.{other}, o.changed()"),
         "0 99 1 " + hooks(True, False))
    step("null", "", "null", ("%0d", "o.changed()"), "1 0 " + hooks(False, True))
    step("null_broken", f"o.{other} = 99;", "null", ("%0d %0d", f"o.{other}, o.changed()"),
         "0 99 1 " + hooks(False, False))
    if name in ("a", "b", "m", "c", "h"):
        lines.append(f'$display("mode %0d", o.{name}.rand_mode());')
        expected.append(f"mode {int(name != 'm')}")
    text += ["module top;", "  item o = new;", "  base r = o;", "  int result;", "  initial begin",
             *("    " + line for line in lines), "  end", "endmodule"]
    return what, [line for line in text if line], expected


def header(name, description, more=()):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: classes random",
            ":type: simulation", ":lrm: 1800-2023 18.6.2 18.8 18.11 18.11.1", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_random_named_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", *more, "*/",
            "// Generated by tools/gen_random_named_matrix.py; change the generator, not this "
            "file."]


HOOKED = "class box; rand bit [7:0] a, b; bit [7:0] s, t; bit [3:0] n;"


def forms():
    """What a call can name, and what the constraints that read a named property can look like.
    An @ marks the calls that give a warning, for a design with such lines."""
    yield ("several", [HOOKED, "  constraint sum { a + b == 100; a < b; } endclass", "module top;",
                       "  box o = new; int r;", "  initial begin", "    o.a = 1; o.b = 1;",
                       "    r = o.randomize(b, a, b); $display(\"%0d %0d %b\", r, 8'(o.a + o.b), "
                       "o.a < o.b);", "    o.a = 30; o.b = 1; r = o.randomize(b);",
                       '    $display("%0d %0d %0d", r, o.a, o.b);', "  end", "endmodule"],
           ["1 100 1", "1 30 70"])
    # s and t are not rand: an item that reads nothing else is still one over them.
    yield ("state_expressions",
           [HOOKED, "  constraint one { s * 2 == 8'd40 + t; } constraint two { a == 7; }",
            "  constraint three { if (t > 8) n == 3; else n == 4; } endclass", "module top;",
            "  box o = new; int r;", "  initial begin", "    o.a = 7; o.t = 10; o.n = 3;",
            "    r = o.randomize(s) with { s < 128; }; $display(\"%0d %0d\", r, o.s);",
            "    o.t = 0; o.s = 20; r = o.randomize(n); $display(\"%0d %0d\", r, o.n);",
            "    r = o.randomize(t, n) with { t == n * 0; }; $display(\"%0d %0d %0d\", r, o.t, o.n);",
            "    // Without names they are state again.", "    o.a = 1; r = o.randomize();",
            '    $display("%0d %0d %0d %0d", r, o.a, o.s, o.n);', "  end", "endmodule"],
           ["1 25", "1 4", "1 0 4", "1 7 20 4"])
    yield ("through_named_handle",
           ["class node; rand bit [7:0] v; node next; rand node down; endclass",
            "class list extends node; constraint order { next != null -> next.v > v; } endclass",
            "module top;", "  list o = new; int r;", "  initial begin",
            "    o.next = new; o.v = 200; o.next.v = 3; o.down = new; o.down.v = 1;",
            "    r = o.randomize(next); $display(\"%0d %0d %b %0d\", r, o.v, o.next.v > 200, "
            "o.down.v);", "    o.next.v = 9; r = o.randomize(v);",
            '    $display("%0d %b %0d", r, o.v < 9, o.next.v);', "  end", "endmodule"],
           ["1 200 1 1", "1 1 9"])
    yield ("derived_constraints",
           ["class low; rand bit [7:0] a; bit [7:0] s; endclass",
            "class high extends low; constraint only { a == 77; s == 88; } endclass",
            "module top;", "  high d = new; low o = d; int r;", "  initial begin", "    d.s = 88;",
            '    r = o.randomize(a); $display("%0d %0d", r, d.a);',
            '    d.s = 1; r = o.randomize(s); $display("%0d %0d", r, d.s);', "  end", "endmodule"],
           ["1 77", "1 88"])
    yield ("resized", ["class box; bit [7:0] d[]; rand bit [7:0] q[$]; endclass", "module top;",
                       "  box o = new; int r;", "  initial begin", "    o.d = '{1, 2};",
                       "    r = o.randomize(d, q) with { d.size() == 3; q.size() == 2;",
                       "      foreach (d[i]) d[i] == 8'(i) + 5; foreach (q[i]) q[i] == 9; };",
                       '    $display("%0d %p %p", r, o.d, o.q);',
                       "    r = o.randomize(q) with { q.size() == d.size(); foreach (q[i]) q[i] == 1; };",
                       '    $display("%0d %p %p", r, o.d, o.q);', "  end", "endmodule"],
           ["1 '{5, 6, 7} '{9, 9}", "1 '{5, 6, 7} '{1, 1, 1}"])
    # t.len() is computed after pre_randomize, whatever the call names.
    yield ("captured_state",
           ["class box; rand bit [7:0] a; string t = \"x\";",
            "  function void pre_randomize(); t = {t, \"y\"}; endfunction",
            "  constraint c { a == t.len(); } endclass", "module top;", "  box o = new; int r;",
            "  initial begin", '    r = o.randomize(a); $display("%0d %0d", r, o.a);',
            "    o.a = 3; r = o.randomize(null); $display(\"%0d %0d\", r, o.a);",
            '    r = o.randomize(a); $display("%0d %0d", r, o.a);', "  end", "endmodule"],
           ["1 2", "1 3", "1 4"])
    failed = "it returns 0 and changes no variable [kirima-randomize-failed]"
    yield ("warnings",
           ["class box; rand bit [7:0] a; bit [7:0] s; constraint c { a < s; } endclass",
            "module top;", "  box o = new; int r;", "  initial begin",
            "    r = @o.randomize(a);", "    r = @o.randomize(null);",
            "    r = @o.randomize(a) with { a != 7; };", '    $display("%0d", r);', "  end",
            "endmodule"], ["0"],
           [f"randomize() cannot meet the constraints ({words}); {failed}"
            for words in ("box::c", "box::c", "box::c, with {...}")])
    yield ("cycle", ["class box; randc bit [1:0] c; rand bit [1:0] a; endclass", "module top;",
                     "  box o = new; int r; bit [3:0] seen;", "  initial begin",
                     "    repeat (4) begin r = o.randomize(c); seen[o.c] = 1; end",
                     "    // A call that does not name it neither changes it nor its history.",
                     "    $display(\"%b\", seen); seen = 0;",
                     "    repeat (2) begin r = o.randomize(c); seen[o.c] = 1; end",
                     "    repeat (5) begin r = o.randomize(a); seen[o.c] = 1; end",
                     "    $display(\"%0d\", $countones(seen));",
                     "    repeat (2) begin r = o.randomize(c); seen[o.c] = 1; end",
                     '    $display("%b", seen);', "  end", "endmodule"],
           ["1111", "2", "1111"])


def files():
    out = {}

    def add(name, text, expected, warnings=()):
        found = iter(warnings)
        stderr = [f"{name}.sv:{k}:{line.index('@') + 1}: warning: {next(found)}"
                  for k, line in enumerate(text, 1) if "@o." in line]
        out[name + ".sv"] = "\n".join(text).replace("@o.", "o.") + "\n"
        out[name + ".expected"] = "\n".join(expected) + "\n"
        if stderr:
            out[name + ".stderr"] = "\n".join(stderr) + "\n"

    for kind in KINDS:
        for call in CALLS:
            if call == "base" and not KINDS[kind][6]:
                continue
            name = f"{PREFIX}{kind}_{call}"
            what, text, expected = design(kind, call)
            add(name, [*header(name, f"randomize() names a property: {what}, {call}"), *text],
                expected)
    for name, text, expected, *warnings in forms():
        name = PREFIX + name
        more = [f":expected_stderr: @{name}.stderr"] if warnings else []
        add(name, [*header(name, f"randomize() with arguments: {name[len(PREFIX):]}", more), *text],
            expected, *warnings)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    wanted = files()
    stale = [n for n, t in wanted.items() if not (OUT / n).exists() or (OUT / n).read_text() != t]
    extra = [p for p in OUT.glob(PREFIX + "*") if p.name not in wanted]
    if args.check:
        for name in [*stale, *(p.name for p in extra)]:
            print(f"out of date: {name}", file=sys.stderr)
        return 1 if stale or extra else 0
    for name in stale:
        (OUT / name).write_text(wanted[name])
    for path in extra:
        path.unlink()
    return 0


if __name__ == "__main__":
    sys.exit(main())
