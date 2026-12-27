#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate nonblocking assignments to properties that hold handles (10.4.2, 8.29).

Axes: the type (string, class, interface class, parameterized class, mailbox,
process, covergroup, chandle, virtual interface, enumeration, real); the target
(property, element of a one- and of a two-dimensional array, member of a
structure, inherited property); the way to the object (this in a method, a
handle, a handle inside an object); no delay, #1 and @(event). The object and
the value are fixed when the statement runs, the property changes in the NBA
region, and both live until then although nothing else refers to them: every
design collects the heap at each safe point.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
VERSION = 1
# tag, type, the first value, the value written, an expression that shows @
TYPES = [
    # Equal strings are one string in the heap: each written one is new.
    ("string", "string", 'text("first")', "numbered()", "@"),
    ("class", "item", "item::make(1)", "item::make(2)", "show_item(@)"),
    ("interface_class", "shown", "item::make(1)", "item::make(2)", "show_shown(@)"),
    ("parameterized", "keep #(item)", "null", "keep #(item)::make(item::make(2))", "show_keep(@)"),
    ("mailbox", "mailbox #(int)", "null", "filled(2)", "show_box(@)"),
    ("process", "process", "null", "process::self()",
     '(@ == null) ? string\'("none") : "a process"'),
    ("covergroup", "cover_v", "null", "covered(2)", "show_cover(@)"),
    ("chandle", "chandle", "null", "null", '(@ == null) ? string\'("none") : "some"'),
    ("virtual_interface", "virtual bus", "one", "two", '$sformatf("bus %0d", @.v)'),
    ("enumeration", "state_t", "IDLE", "BUSY", "@.name()"),
    ("real", "real", "1.5", "2.5", '$sformatf("%0.1f", @)'),
]
SHOWN = {"string": ("first", "text {}"), "class": ("item 1", "item 2"),
         "interface_class": ("item 1", "item 2"), "parameterized": ("none", "keeps 2"),
         "mailbox": ("none", "holds 2"), "process": ("none", "a process"),
         "covergroup": ("none", "50"), "chandle": ("none", "none"),
         "virtual_interface": ("bus 1", "bus 2"), "enumeration": ("IDLE", "BUSY"),
         "real": ("1.5", "2.5")}
TARGETS = [("property", "p"), ("element", "list[i]"), ("element2", "grid[1][i]"),
           ("member", "rec.h"), ("inherited", "below")]
CONTROLS = [("plain", ""), ("delay", "#1 "), ("event", "@(go) ")]


def test(tag, type_name, first, second, shown):
    name = f"property_nba_{tag}"
    before, after = SHOWN[tag]
    body, expected = [], []
    written = 0
    for control, text in CONTROLS:
        for target, path in TARGETS:
            # "inside": the value is made where no variable of the caller sees it.
            for way in ("this", "inside", "handle", "nested"):
                at = path.replace("[i]", "[pick(1)]") if way not in ("this", "inside") else path
                look = path.replace("[i]", "[1]")
                body += [f"    h = holder::make({first});", "    keep_h = h;"]
                if way == "this":
                    body += [f"    h.set_{control}_{target}({second}, 1);"]
                elif way == "inside":
                    body += [f"    h.make_{control}_{target}(1);"]
                elif way == "handle":
                    body += [f"    h.{at} <= {text}{second};"]
                else:
                    body += ["    outer = new; outer.inner = h;",
                             f"    outer.inner.{at} <= {text}{second};", "    outer = null;"]
                show = shown.replace("@", f"keep_h.{look}")
                body += ["    h = null;", f'    $display("{control} {target} {way} now %s", {show});']
                expected += [f"{control} {target} {way} now {before}"]
                if control != "plain":
                    body += [f'    #0 $display("  still %s", {show});']
                    expected += [f"  still {before}"]
                body += ["    churn();"]
                body += [{"plain": "    #1;", "delay": "    #2;"}.get(control) or "    #1 -> go; #1;"]
                body += [f'    $display("  then %s", {show});']
                written += 1
                expected += [f"  then {after.format(written)}"]
    # The object that only the update refers to, and an index outside the array.
    body += [f"    h = holder::make({first});", f"    h.p <= {second};", "    h = null; keep_h = null;",
             "    churn(); #1;", f"    h = holder::make({first});", f"    h.list[7] <= {second};",
             '    #1 $display("outside %s %s", ' + shown.replace("@", "h.list[0]") + ", "
             + shown.replace("@", "h.list[1]") + ");"]
    expected += [f"outside {before} {before}"]
    setters = []
    for control, text in CONTROLS:
        for target, path in TARGETS:
            setters += [f"    function void set_{control}_{target}(value_t v, int i);",
                        f"      {path} <= {text}v;", "    endfunction",
                        f"    function void make_{control}_{target}(int i);",
                        f"      {path} <= {text}{second};", "    endfunction"]
    lines = ["/*", f":name: {name}",
             f":description: Nonblocking assignment to properties of type {type_name.replace(':', '')}",
             ":tags: proc nba class", ":type: simulation", ":lrm: 1800-2023 10.4.2",
             ":oracle: spec", ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
             f":generator: gen_property_nba_matrix.py@{VERSION}", ":top_module: top",
             ":args: --collect=every-safe-point",
             f":expected_stdout: @{name}.expected", "*/",
             "// Generated by tools/gen_property_nba_matrix.py; edit the generator.",
             "`timescale 1ns/1ns", "interface bus #(int N = 0); int v = N; endinterface",
             "module top;", "  typedef enum {IDLE, BUSY} state_t;", "  event go;",
             "  bus #(0) one(), two();", "  initial begin one.v = 1; two.v = 2; end",
             "  interface class shown; pure virtual function string show(); endclass",
             "  class item implements shown;", "    int n;",
             "    static function item make(int n); make = new; make.n = n; endfunction",
             '    virtual function string show(); return $sformatf("item %0d", n); endfunction',
             "  endclass", "  class keep #(type T = int);", "    T held;",
             "    static function keep #(T) make(T v); make = new; make.held = v; endfunction",
             "  endclass", "  covergroup cover_v with function sample(int v);",
             "    coverpoint v { bins seen[] = {1, 2}; }", "  endgroup",
             f"  typedef {type_name} value_t;", "  typedef struct { int n; value_t h; } rec_t;",
             "  class base;", "    value_t below;", "  endclass", "  class holder extends base;",
             "    value_t p; value_t list[2]; value_t grid[2][2]; rec_t rec;",
             "    static function holder make(value_t v);",
             "      make = new; make.p = v; make.list = '{v, v}; make.grid = '{'{v, v}, '{v, v}};",
             "      make.rec.h = v; make.below = v;", "    endfunction", *setters, "  endclass",
             "  class outer_t; holder inner; endclass", "  holder h, keep_h;", "  outer_t outer;",
             "  function automatic int pick(int i); return i; endfunction",
             "  function automatic string text(string s); return {s.substr(0, 0), s.substr(1, s.len() - 1)}; endfunction",
             "  int count = 0;",
             '  function automatic string numbered(); count++; return $sformatf("text %0d", count); endfunction',
             '  function automatic string show_item(item v); return v == null ? "none" : v.show(); endfunction',
             '  function automatic string show_shown(shown v); return v == null ? "none" : v.show(); endfunction',
             '  function automatic string show_keep(keep #(item) v);',
             '    return v == null ? "none" : $sformatf("keeps %0d", v.held.n);', "  endfunction",
             "  function automatic mailbox #(int) filled(int n);",
             "    filled = new; void'(filled.try_put(n));", "  endfunction",
             "  function automatic string show_box(mailbox #(int) v);",
             '    int n; if (v == null) return "none";',
             '    void\'(v.try_peek(n)); return $sformatf("holds %0d", n);', "  endfunction",
             "  function automatic cover_v covered(int n); covered = new; covered.sample(n); endfunction",
             "  function automatic string show_cover(cover_v v);",
             '    return v == null ? "none" : $sformatf("%0.0f", v.get_inst_coverage());', "  endfunction",
             "  // Objects and strings that nothing keeps.", "  function automatic void churn();",
             "    for (int i = 0; i < 4; i++) begin",
             '      automatic item v = item::make(90 + i); automatic string s = $sformatf("lost %0d", v.n);',
             '      if (s.len() == 0) $display("never");', "    end", "  endfunction",
             "  initial begin", "    #1;", *body, "  end", "endmodule"]
    return {name + ".sv": "\n".join(lines) + "\n", name + ".expected": "\n".join(expected) + "\n"}


def files():
    return {name: text for row in TYPES for name, text in test(*row).items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    bad = False
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"{name}: run tools/gen_property_nba_matrix.py", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
