#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of tagged unions and patterns (TEST_SUITE.md,
"Mechanism matrix") in tests/suite/values/ and tests/cli/.

  tools/gen_tagged_union_matrix.py           # writes the files
  tools/gen_tagged_union_matrix.py --check   # exit 1 if a file differs from what it would write

The rules:

- 7.3.2: a tagged union holds the tag of its current member and the value
  of that member; the tag of a packed one is in its upper bits, the member
  in the lower bits, and the tag of a sole member has no bits.
- 11.9: "tagged M value" makes a value with the tag of M.
- 12.6: a tagged pattern matches the same tag and, inside it, the member's
  value; a structure pattern matches when each member it names does; a
  constant matches an equal value; ".*" matches anything, and ".name" too,
  binding the value with the type of its place.
- 12.6.1 to 12.6.3: the expression is evaluated once; the items of a case
  are tried in order; the clauses of "&&&" are tried from the left, and the
  names a pattern binds are seen by the later ones and by the statement or
  the value they choose.
- 11.9: a member is read and written with the usual notation, checked
  against the tag: a run-time error when the tag names another member.
- 21.2.1.6: %p prints the tag and the value of the member that it names.

The matrix of patterns, tagged_union_<union>_<construct>_<place>: the union
(packed, unpacked), the construct (case, if, ?:) and the place of the
construct (a constant function, a function, an initial block, a task, a
class method, always_comb, a continuous assignment and an interface). Every
test matches the same values against the same patterns, except that a
continuous assignment has only ?:.

The matrix of storage, tagged_member_<union>_<holder> and
tagged_wrong_<union>_<access>_<holder>: the union, and what holds it (a
variable, elements of arrays, queues and associative arrays, members,
properties, arguments, an interface). The first writes the whole and its
members and reads them back; the second reads or writes a member that the
tag does not name.

The matrix of %p, in tests/cli/tagged_union_pattern/, <union>_<holder>: every
value of the first matrix in every holder of the second. It is not in the
suite, as %p leaves its spaces to the implementation (SYSTEM_TASKS.md 3.9):
tests/cli/run_struct_container_pattern_tests.py compares the tokens.

The expected output is computed here from the values and the patterns,
without reading kirimasim's code. A person checks it once for all the
tests made from it (TEST_SUITE.md, "Sampling by people"). For reference,
Icarus Verilog 14.0 devel and Verilator 5.054 do not take tagged unions
(checked 2026-12-24).
"""

import argparse
import itertools
import json
import sys
from pathlib import Path

TESTS = Path(__file__).resolve().parent.parent / "tests"
OUT = TESTS / "suite" / "values"
CLI = TESTS / "cli" / "tagged_union_pattern"
VERSION = 1

UNIONS = ["packed", "unpacked"]
ERROR = 2  # The exit code of a design that ends with a run-time error (CLI.md 5).
FORMS = ["case", "if", "cond"]
PLACES = ["constant", "function", "initial", "task", "method", "comb", "assign", "interface"]

WHERE = {"constant": "in a constant function", "function": "in a function",
         "initial": "in an initial block", "task": "in an automatic task",
         "method": "in a class method", "comb": "in always_comb",
         "assign": "in a continuous assignment", "interface": "in a function of an interface"}
FORM = {"case": "a case statement", "if": "if statements", "cond": "conditional expressions"}

# A value is (member, inner value); a structure's value is a dict, a void
# member's None.
VALUES = [
    ("Idle", None),
    ("Num", 0),
    ("Num", -5),
    ("Num", 7),
    ("Word", 0xabc),
    ("Word", 0x123),
    ("Pair", {"lo": 3, "hi": 0}),
    ("Pair", {"lo": -3, "hi": 200}),
    ("Pair", {"lo": 100, "hi": 9}),
    ("Cmd", ("Stop", None)),
    ("Cmd", ("Go", -9)),
]


class Name(str):
    """A pattern that binds a name."""


ANY = object()

# (pattern, filter as text and as a function of the names, the format of
# the result, its arguments). A pattern is a constant, ANY, a Name, a pair
# (member, pattern), a dict for a structure by name or a list by position.
ARMS = [
    (("Idle", None), None, "idle", []),
    (("Num", 0), None, "zero", []),
    (("Num", Name("n")), ("n < 0", lambda b: b["n"] < 0), "negative %0d", ["n"]),
    (("Num", Name("n")), None, "number %0d", ["n"]),
    (("Word", 0xabc), None, "word abc", []),
    (("Word", ANY), None, "a word", []),
    (("Pair", [ANY, 0]), None, "pair with hi 0", []),
    (("Pair", {"hi": Name("h"), "lo": Name("l")}), ("l < 0", lambda b: b["l"] < 0),
     "pair lo %0d hi %0d", ["l", "h"]),
    (("Pair", {"hi": 9}), None, "pair with hi 9", []),
    (("Cmd", ("Stop", None)), None, "stop", []),
    (("Cmd", ("Go", Name("g"))), None, "go %0d", ["g"]),
]
FIELDS = ["lo", "hi"]


def matches(pattern, value, names):
    if pattern is ANY:
        return True
    if isinstance(pattern, Name):
        names[str(pattern)] = value
        return True
    if isinstance(pattern, tuple):
        member, inner = pattern
        return value[0] == member and (inner is None or matches(inner, value[1], names))
    if isinstance(pattern, list):
        pattern = dict(zip(FIELDS, pattern))
    if isinstance(pattern, dict):
        return all(matches(p, value[f], names) for f, p in pattern.items())
    return value == pattern


def describe(value):
    for pattern, only, text, args in ARMS:
        names = {}
        if matches(pattern, value, names) and (only is None or only[1](names)):
            return text % tuple(names[a] for a in args) if args else text
    return "nothing"


def pattern_text(p, nested=False):
    if p is ANY:
        return ".*"
    if isinstance(p, Name):
        return "." + p
    if isinstance(p, tuple):
        text = "tagged " + p[0] + ("" if p[1] is None else " " + pattern_text(p[1], True))
        return f"({text})" if nested else text
    if isinstance(p, dict):
        return "'{" + ", ".join(f"{f}: {pattern_text(q)}" for f, q in p.items()) + "}"
    if isinstance(p, list):
        return "'{" + ", ".join(pattern_text(q) for q in p) + "}"
    return str(p)


def value_text(v, nested=False):
    if isinstance(v, tuple):
        text = "tagged " + v[0] + ("" if v[1] is None else " " + value_text(v[1], True))
        return f"({text})" if nested else text
    if isinstance(v, dict):
        return "'{" + ", ".join(str(v[f]) for f in FIELDS) + "}"
    return f"({v})" if v < 0 else str(v)


def result_text(text, args):
    return f'$sformatf("{text}", {", ".join(args)})' if args else f'"{text}"'


def types(union):
    packed = " packed" if union == "packed" else ""
    return [f"typedef union tagged{packed} {{", "  void Stop;", "  int Go;", "} cmd_t;",
            f"typedef struct{packed} {{", "  byte lo;", "  bit [7:0] hi;", "} pair_t;",
            f"typedef union tagged{packed} {{", "  void Idle;", "  byte Num;",
            "  logic [11:0] Word;", "  pair_t Pair;", "  cmd_t Cmd;", "} item_t;"]


def body(form, give):
    """The statements that give the text of the item `it`."""
    if form == "case":
        lines = ["case (it) matches"]
        for pattern, only, text, args in ARMS:
            when = pattern_text(pattern) + (f" &&& {only[0]}" if only else "")
            lines.append(f"  {when}: {give(result_text(text, args))}")
        return lines + [f"  default: {give(chr(34) + 'nothing' + chr(34))}", "endcase"]
    lines = []
    for pattern, only, text, args in ARMS:
        when = f"it matches {pattern_text(pattern)}" + (f" &&& {only[0]}" if only else "")
        if form == "if":
            lines += [f"{'else ' if lines else ''}if ({when})",
                      f"  {give(result_text(text, args))}"]
        else:
            lines.append(f"{when} ? {result_text(text, args)} :")
    if form == "if":
        return lines + ["else", f"  {give(chr(34) + 'nothing' + chr(34))}"]
    return ["s =", *("  " + line for line in lines), '  "nothing";', give("s")]


def test(union, form, place):
    name = f"tagged_union_{union}_{form}_{place}"
    sv = ["/*", f":name: {name}",
          f":description: patterns of {FORM[form]} match values of a tagged union, "
          f"{union}, {WHERE[place]}",
          ":tags: values", ":type: simulation",
          ":lrm: 1800-2023 7.3.2, 11.9, 12.6", ":oracle: spec", ":spec_check: ai",
          ":fourstate: no", ":nondeterministic: no",
          f":generator: gen_tagged_union_matrix.py@{VERSION}", ":top_module: top",
          f":expected_stdout: @{name}.expected", "*/",
          "// Generated by tools/gen_tagged_union_matrix.py; change the generator, not this file.",
          *types(union), "module top;"]
    inside = []
    # What runs before a value is matched, and the text that it gives.
    call = "describe(it)"
    if place in ("constant", "function", "method", "interface"):
        function = ["function automatic string describe(item_t it);", "  string s;",
                    *("  " + line for line in body(form, lambda t: f"return {t};")), "endfunction"]
        if place == "method":
            function = ["class reader;", *("  " + line for line in function), "endclass",
                        "reader r = new;"]
            call = "r.describe(it)"
        elif place == "interface":
            sv[sv.index("module top;"):] = [
                "interface reader;", *("  " + line for line in function), "endinterface",
                "module top;"]
            function = ["reader r();"]
            call = "r.describe(it)"
        inside += function
    elif place == "task":
        inside += ["task automatic describe(input item_t it, output string s);",
                   *("  " + line for line in body(form, lambda t: "" if t == "s" else f"s = {t};")
                     if line), "endtask"]
        call = "s"
    elif place == "comb":
        inside += ["item_t it;", "string s;", "always_comb begin",
                   *("  " + line for line in body(form, lambda t: "" if t == "s" else f"s = {t};")
                     if line), "end"]
        call = "s"
    elif place == "assign":
        inside += ["item_t it;", "string s;",
                   *("assign " * (line == "s =") + line for line in body(form, lambda t: "") if line)]
        call = "s"
    if place == "constant":
        for k, value in enumerate(VALUES):
            inside += [f"localparam item_t V{k} = {value_text(value)};",
                       f"localparam string S{k} = describe(V{k});"]
        inside.append("initial begin")
        inside += [f'  $display("{k}: %s", S{k});' for k in range(len(VALUES))]
        inside.append("end")
    else:
        if place in ("function", "method", "interface", "initial"):
            inside.append("item_t it;")
        if place in ("initial", "task"):
            inside.append("string s;")
        if place == "task":
            inside.append("item_t it;")
        inside.append("initial begin")
        for k, value in enumerate(VALUES):
            inside.append(f"  it = {value_text(value)};")
            if place in ("comb", "assign"):
                inside.append("  #1;")
            elif place == "task":
                inside.append("  describe(it, s);")
            elif place == "initial":
                inside += ["  " + line for line in
                           body(form, lambda t: "" if t == "s" else f"s = {t};") if line]
                call = "s"
            inside.append(f'  $display("{k}: %s", {call});')
        inside.append("end")
    sv += ["  " + line for line in inside] + ["endmodule"]
    expected = [f"{k}: {describe(value)}" for k, value in enumerate(VALUES)]
    return {f"{name}.sv": "\n".join(sv) + "\n", f"{name}.expected": "\n".join(expected) + "\n"}


# name: (what it is, declarations before the module, declarations inside,
# what runs first, the expression that names the union).
HOLDERS = {
    "variable": ("a static variable", [], ["item_t x;"], "", "x"),
    "automatic": ("an automatic variable", [], [], "", "x"),
    "element": ("an element of an array", [], ["item_t x[3];"], "", "x[1]"),
    "index": ("an element chosen at run time", [], ["item_t x[3];", "int k = 2;"], "", "x[k]"),
    "queue": ("an element of a queue", [], ["item_t x[$];"],
              "x.push_back(tagged Idle); x.push_back(tagged Idle);", "x[1]"),
    "dynamic": ("an element of a dynamic array", [], ["item_t x[];", "int k = 1;"],
                "x = new[2];", "x[k]"),
    "assoc": ("an element of an associative array", [], ["item_t x[string];"],
              'x["k"] = tagged Idle;', 'x["k"]'),
    "field": ("a member of a structure", [], ["struct { int a; item_t u; int b; } x;"], "", "x.u"),
    "nested": ("a member of another tagged union", [],
               ["union tagged { void None; item_t In; int Other; } x;"],
               "x = tagged In (tagged Idle);", "x.In"),
    "property": ("a class property", ["class box;", "  item_t u;", "endclass"],
                 ["box b = new;"], "", "b.u"),
    "ref": ("a ref argument", [], ["item_t x;"], "", "a"),
    "interface": ("a variable of an interface", ["interface bus;", "  item_t u;", "endinterface"],
                  ["bus b();"], "", "b.u"),
    "virtual": ("a variable that a virtual interface names",
                ["interface bus;", "  item_t u;", "endinterface"],
                ["bus b();", "virtual bus v = b;"], "", "v.u"),
}
# 9.2.2, 10.4.2: no nonblocking assignment to an automatic variable, nor to an
# element of a dynamically sized array.
NO_NBA = {"automatic", "ref", "queue", "dynamic", "assoc"}


def shown(value, names=True):
    """What %p, or %0p without the names, prints of a value (SYSTEM_TASKS.md 3.9)."""
    if isinstance(value, dict):
        return "'{" + ", ".join((f"{f}:" if names else "") + str(value[f]) for f in FIELDS) + "}"
    if isinstance(value, tuple):
        inner = "" if value[1] is None else ":" + shown(value[1], names)
        return "'{" + value[0] + inner + "}"
    return str(value)


def holder_design(union, holder, steps):
    """The design that runs the steps on what the holder names."""
    _, before, inside, first, _ = HOLDERS[holder]
    lines = [*types(union), *before, "module top;", *("  " + line for line in inside),
             "  item_t y;",
             "  function automatic item_t same(input item_t v);", "    return v;",
             "  endfunction",
             "  function automatic void give(input item_t v, output item_t o);", "    o = v;",
             "  endfunction"]
    argument = "ref item_t a" if holder == "ref" else ""
    lines.append(f"  task automatic run({argument});")
    if holder == "automatic":
        lines.append("    item_t x;")
    if first:
        lines.append(f"    {first}")
    lines += ["    " + step for step in steps]
    lines += ["  endtask", f"  initial run({'x' if holder == 'ref' else ''});", "endmodule"]
    return lines

def holder_test(name, description, union, holder, steps, lrm, more=()):
    head = ["/*", f":name: {name}", f":description: {description}", ":tags: values",
            ":type: simulation", f":lrm: 1800-2023 {lrm}", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_tagged_union_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", *more, "*/",
            "// Generated by tools/gen_tagged_union_matrix.py; change the generator, not this file."]
    return head + holder_design(union, holder, steps)


def member_test(union, holder):
    """Writes and reads the whole union and its members."""
    name = f"tagged_member_{union}_{holder}"
    at = HOLDERS[holder][4]
    # The bits of a packed union that its member does not use are undefined.
    eq = "===" if union == "packed" else "=="
    steps, expected = [], []

    def show(text, args, *values):
        steps.append(f'$display("{text}", {args});')
        expected.append(text.replace("%0h", "%x") % values)

    def write(value, how="="):
        steps.append(f"{at} {how} {value_text(value)};")

    write(("Num", 5))
    show("num %0d", f"{at}.Num", 5)
    steps.append(f"{at}.Num = -7;")
    show("num %0d", f"{at}.Num", -7)
    steps.append(f"{at}.Num += 4;")
    show("num %0d", f"{at}.Num", -3)
    write(("Pair", {"lo": 1, "hi": 2}))
    steps.append(f"{at}.Pair.hi = 9;")
    show("pair %0d %0d", f"{at}.Pair.lo, {at}.Pair.hi", 1, 9)
    steps.append(f"y = {at};")
    show("same %0d", f"y {eq} {at}", 1)
    steps.append(f"{at}.Pair.lo++;")
    show("same %0d, %0d and %0d", f"y {eq} {at}, y.Pair.lo, {at}.Pair.lo", 0, 1, 2)
    write(("Idle", None))
    show("idle %0d", f"{at} matches tagged Idle ? 1 : 0", 1)
    show("same %0d", f"y {eq} {at}", 0)
    steps.append(f"{at} = same(y);")
    show("returned %0d", f"{at}.Pair.hi", 9)
    steps.append(f"give(tagged Word 'habc, {at});")
    show("given %0h", f"{at}.Word", 0xabc)
    write(("Cmd", ("Go", 4)))
    steps.append(f"{at}.Cmd.Go = 6;")
    show("go %0d", f"{at}.Cmd.Go", 6)
    steps.append(f"{at}.Cmd = tagged Stop;")
    show("stopped %0d", f"{at} matches tagged Cmd (tagged Stop) ? 1 : 0", 1)
    if holder not in NO_NBA:
        write(("Num", 8), "<=")
        show("still %0d", f"{at} matches tagged Cmd .* ? 1 : 0", 1)
        steps.append("#1;")
        show("num %0d", f"{at}.Num", 8)
        steps.append(f"{at}.Num <= 11;")
        steps.append("#1;")
        show("num %0d", f"{at}.Num", 11)
    lines = holder_test(name, f"members of a tagged union, {union}, in {HOLDERS[holder][0]}",
                        union, holder, steps, "7.3.2, 11.9")
    return {f"{name}.sv": "\n".join(lines) + "\n", f"{name}.expected": "\n".join(expected) + "\n"}


def wrong_test(union, access, holder):
    """Ends at an access to a member that the tag does not name."""
    name = f"tagged_wrong_{union}_{access}_{holder}"
    at = HOLDERS[holder][4]
    bad = f'$display("lo %0d", {at}.Pair.lo);' if access == "read" else f"{at}.Pair.lo = 1;"
    steps = [f"{at} = tagged Num 5;", f'$display("num %0d", {at}.Num);', bad,
             '$display("not reached");']
    lines = holder_test(name, f"a {access} of a member that the tag does not name, {union}, in "
                        f"{HOLDERS[holder][0]}", union, holder, steps, "11.9",
                        (f":expected_stderr: @{name}.stderr", f":expected_exit: {ERROR}"))
    line = next(k for k, text in enumerate(lines, 1) if text.strip() == bad)
    message = f"{name}.sv:{line}: error: the tag of the union does not name its member 'Pair'"
    return {f"{name}.sv": "\n".join(lines) + "\n", f"{name}.expected": "num 5\n",
            f"{name}.stderr": f"{message} [top @ 0ns]\n"}


PATTERNS = {
    "containers": ("""
module top;
  typedef union tagged packed { void Stop; logic [3:0] Go; struct packed { bit a; bit [1:0] b; } Pair; } cmd_t;
  typedef union tagged { void Idle; int Num; cmd_t Cmd; } item_t;
  typedef struct { int id; item_t it; } row_t;
  item_t arr[3];
  item_t q[$], h[string];
  row_t rows[$];
  row_t one;
  cmd_t c;
  initial begin
    $display("%p %0p", c, c);
    c = tagged Go 4'b1x01; $display("%p", c);
    c = tagged Pair '{1, 2}; $display("%p %0p", c, c);
    c = tagged Stop; $display("%p", c);
    arr[0] = tagged Num -4;
    arr[2] = tagged Cmd (tagged Go 3);
    $display("%p", arr);
    q = '{tagged Idle, tagged Num 5, tagged Cmd (tagged Stop)};
    $display("%p", q);
    h["b"] = tagged Num 1;
    h["a"] = tagged Cmd (tagged Pair '{0, 3});
    $display("%p", h);
    one = '{7, tagged Num 8};
    rows.push_back(one);
    rows.push_back('{9, tagged Idle});
    $display("%p", one);
    $display("%0p", one);
    $display("%p", rows);
  end
endmodule
""", """
x x
'{Go:X}
'{Pair:'{a:1, b:2}} '{Pair:'{1, 2}}
'{Stop}
'{'{Num:-4}, x, '{Cmd:'{Go:3}}}
'{'{Idle}, '{Num:5}, '{Cmd:'{Stop}}}
'{"a":'{Cmd:'{Pair:'{a:0, b:3}}}, "b":'{Num:1}}
'{id:7, it:'{Num:8}}
'{7, '{Num:8}}
'{'{id:7, it:'{Num:8}}, '{id:9, it:'{Idle}}}
"""),
    "dynamic": ("""
class cell_t;
  int v;
endclass
module top;
  typedef struct { string name; int counts[2]; } named_t;
  typedef union tagged {
    void Empty; string Text; int List[$]; byte Bytes[]; real Real; cell_t Cell; named_t Named;
  } any_t;
  any_t a;
  cell_t c;
  initial begin
    $display("%p", a);
    a = tagged Text "one"; $display("%p %0p", a, a);
    a = tagged List '{1, 2, 3}; $display("%p", a);
    a = tagged Bytes '{0, 7}; $display("%p", a);
    a = tagged Real 0.25; $display("%p", a);
    a = tagged Cell null; $display("%p", a);
    c = new;
    a = tagged Cell c; $display("%p", a);
    a = tagged Named '{"n", '{4, 5}}; $display("%p %0p", a, a);
    a = tagged Empty; $display("%p", a);
  end
endmodule
""", """
x
'{Text:"one"} '{Text:"one"}
'{List:'{1, 2, 3}}
'{Bytes:'{0, 7}}
'{Real:0.25}
'{Cell:null}
'{Cell:cell_t@1}
'{Named:'{name:"n", counts:'{4, 5}}} '{Named:'{"n", '{4, 5}}}
'{Empty}
"""),
}


def pattern_cells():
    """name: (design, expected lines) for the matrix of %p."""
    cells = {name: (text.strip().splitlines(), lines.strip().splitlines())
             for name, (text, lines) in PATTERNS.items()}
    for union, holder in itertools.product(UNIONS, HOLDERS):
        at = HOLDERS[holder][4]
        steps, expected = [], []
        for value in VALUES:
            steps += [f"{at} = {value_text(value)};", f'$display("%p %0p", {at}, {at});']
            expected.append(f"{shown(value)} {shown(value, False)}")
        cells[f"{union}_{holder}"] = (holder_design(union, holder, steps), expected)
    return cells


def cli_files():
    out, table = {}, {}
    for name, (design, expected) in sorted(pattern_cells().items()):
        out[f"{name}.sv"] = "\n".join([
            f"// {name}: %p of tagged unions (SYSTEM_TASKS.md 3.9).",
            "// Generated by tools/gen_tagged_union_matrix.py; change the generator, not this file.",
            *design]) + "\n"
        table[name] = "\n".join(expected)
    out["expected.json"] = json.dumps({"cells": table}, indent=1, sort_keys=True) + "\n"
    return out


def files():
    out = {}
    for union, form, place in itertools.product(UNIONS, FORMS, PLACES):
        # A continuous assignment holds an expression.
        if place != "assign" or form == "cond":
            out |= test(union, form, place)
    for union, holder in itertools.product(UNIONS, HOLDERS):
        out |= member_test(union, holder)
        for access in ("read", "write"):
            out |= wrong_test(union, access, holder)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    CLI.mkdir(exist_ok=True)
    written = {OUT / name: text for name, text in files().items()}
    written |= {CLI / name: text for name, text in cli_files().items()}
    for path, text in written.items():
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_tagged_union_matrix: {path.relative_to(TESTS.parent)} is "
                      "out of date; run tools/gen_tagged_union_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
