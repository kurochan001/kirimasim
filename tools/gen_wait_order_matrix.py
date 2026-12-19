#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of wait_order of TEST_SUITE.md ("P16 M2
matrices") in tests/suite/sched/.

  tools/gen_wait_order_matrix.py           # writes the files
  tools/gen_wait_order_matrix.py --check   # exit 1 if a file differs

The rule (15.5.4, SCHEDULER_SPEC.md 9.4): the wait keeps a position in its
list, which each trigger moves when it happens. The event at the position
moves it by one, an event that had its turn does nothing, and any other event
of the list makes the wait fail. The first event may have been triggered
earlier in the same time slot.

wait_order_matrix. Every sequence of five triggers, for lists of one to four
events with repeats and with variables that refer to one event (LISTS): the
events in one time slot, one time unit apart, and with the first trigger
before the statement. A letter for each sequence says how the wait ended, S or
F, with the number of the trigger that ended it when they are apart, or - when
it still waits. An event outside the list is among the triggers.

wait_order_places. The statement in each kind of procedure and with events
named in each way; the list taken when the statement runs; and waits ended by
disable, disable fork and process::kill.

wait_order_default. The forms without else, which report an error, and without
a statement on success.

wait_order_null. A null event in the list, a run-time error.

The expected outputs come from the model below (ended), not from a run. A
person checks them once for all the tests made from them (TEST_SUITE.md,
"Sampling by people").
"""

from __future__ import annotations

import argparse
import itertools
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "sched"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1
LENGTH = 5
PER_LINE = 64

# name -> the variables of the list. m and n refer to the events of ALIASES.
LISTS = {
    "a": "a", "a_a": "aa", "a_b": "ab", "a_a_b": "aab", "a_b_a": "aba", "a_b_b": "abb",
    "a_b_c": "abc", "a_b_a_c": "abac", "a_b_c_a": "abca", "a_b_c_d": "abcd",
    "a_m": "am", "n_b": "nb", "a_n_c": "anc", "m_b_a": "mba", "a_n_b": "anb",
}
ALIASES = {"m": "a", "n": "b"}


def ended(events, triggers, before=0):
    """How a wait for events ends: (result, number of the trigger). Of the
    triggers before the statement only one of the first event counts."""
    at = 0
    for i, t in enumerate(triggers, 1):
        if i <= before and t != events[0]:
            continue
        if events[at] == t:
            at += 1
            if at == len(events):
                return "S", i
        elif t in events and t not in events[:at]:
            return "F", i
    return "-", 0


def sequences(variables):
    """The events of a list, the triggers tried, and the sequences in the order of their codes."""
    events = [ALIASES.get(v, v) for v in variables]
    alphabet = sorted(set(events))
    if len(alphabet) < 4:
        alphabet.append("x")
    # The first trigger is the lowest digit of the code.
    every = [s[::-1] for s in itertools.product(alphabet, repeat=LENGTH)]
    return events, alphabet, every


def chunks(items):
    return [items[i:i + PER_LINE] for i in range(0, len(items), PER_LINE)]


def matrix():
    exp, tasks, body = [], [], []
    for number, (name, variables) in enumerate(LISTS.items()):
        events, alphabet, every = sequences(variables)
        tasks += [f"  task automatic wait_{name}();",
                  f"    wait_order ({', '.join(variables)}) result = \"S\"; else result = \"F\";",
                  "    at = step;", "  endtask",
                  f"  task automatic trigger_{name}(int n);", "    step++;", "    case (n)",
                  *[f"      {i}: ->{e};" for i, e in enumerate(alphabet)], "    endcase",
                  "  endtask"]
        for mode in ("slot", "apart", "before"):
            at = "" if mode == "slot" else '$sformatf("%0d", at)'
            first = ["      step = 0; result = \"-\"; at = 0; c = code;"]
            if mode == "before":
                first += [f"      trigger_{name}(c % {len(alphabet)}); c /= {len(alphabet)};"]
            first += [f"      fork wait_{name}(); join_none", "      #0;" if mode == "before" else
                      "      #1;"]
            gap = "" if mode == "slot" else " #1;"
            first += ["      " + ("#1; " if mode == "before" else "") +
                      f"repeat ({LENGTH} - step) begin trigger_{name}(c % {len(alphabet)}); "
                      f"c /= {len(alphabet)};{gap} end",
                      "      #1 disable fork;",
                      "      line = {line, result" + (f", {at}" if at else "") + "};",
                      f"      if (code % {PER_LINE} == {PER_LINE - 1} || code == {len(every) - 1})"
                      " begin",
                      f'        $display("{name} {mode} %0d: %s", code / {PER_LINE}, line);',
                      '        line = "";', "      end"]
            body += [f"    for (int code = 0; code < {len(every)}; code++) begin",
                     "      automatic int c;", *first, "    end"]
            results = []
            for s in every:
                result, i = ended(events, s, mode == "before")
                results.append(result + (str(i) if at else ""))
            exp += [f"{name} {mode} {i}: {''.join(part)}"
                    for i, part in enumerate(chunks(results))]
    out = ["module top;", "  event a, b, c, d, x, m, n;", "  string result, line;",
           "  int at, step;", *tasks, "  initial begin",
           *[f"    {k} = {v};" for k, v in ALIASES.items()], *body, "    $finish;", "  end",
           "endmodule"]
    return test("wait_order_matrix", f"wait_order with {len(LISTS)} lists of events and every "
                f"sequence of {LENGTH} triggers, in one time slot, in several, and with the first "
                "trigger before the statement", out, exp)


# name -> (declarations, statements before, the events of the list, ending).
# {w} is the statement; go triggers the events in order and wrong the last one
# first. A declaration can hold the procedure itself.
PLACES = {
    "initial": ([], "{w}", ["a", "b"]),
    "fork": ([], "fork {w} join", ["a", "b"]),
    "static_task": (["task static_task;", "  {w}", "endtask"], "static_task;", ["a", "b"]),
    "automatic_task": (["task automatic automatic_task;", "  {w}", "endtask"],
                       "automatic_task();", ["a", "b"]),
    "formal": (["task automatic formal(event p, event q);", "  {w}", "endtask"], "formal(a, b);",
               ["p", "q"]),
    "method": ([], "o.waits();", None),
    "property": ([], "{w}", ["o.p", "o.q"]),
    "static_property": ([], "{w}", ["box::sp", "box::sq"]),
    "package": ([], "{w}", ["shared::p", "shared::q"]),
    "interface": ([], "{w}", ["u_bus.p", "u_bus.q"]),
    "virtual_interface": ([], "{w}", ["v.p", "v.q"]),
    "member": ([], "{w}", ["s.p", "s.q"]),
    "element": ([], "{w}", ["e[0]", "e[2]"]),
    "run_time_element": ([], "{w}", ["e[i]", "e[i + 1]"]),
    "property_element": ([], "{w}", ["o.r[i]", "o.r[i + 1]"]),
    "automatic_variable": ([], "begin automatic event p = a, q = b; {w} end", ["p", "q"]),
}


def statement(name, events):
    return (f"wait_order ({', '.join(events)}) $display(\"{name}: in order at %0d\", $time - from);"
            f" else $display(\"{name}: failed at %0d\", $time - from);")


def places():
    decl, body, exp = [], [], []
    seen = {"formal": ["a", "b"], "method": ["o.p", "o.q"], "automatic_variable": ["a", "b"]}
    for name, (rows, start, events) in PLACES.items():
        w = statement(name, events) if events else ""
        decl += ["  " + r.replace("{w}", w) for r in rows]
        p, q = seen.get(name, events)
        for order, says in (((p, q), "in order at 2"), ((q, p), "failed at 1"),
                            ((p, p, q), "in order at 3")):
            body += ["    from = $time;", f"    fork {start.replace('{w}', w)} join_none",
                     *[f"    #1 ->{e};" for e in order], "    #1;"]
            exp.append(f"{name}: {says}")
    # An always procedure waits again by itself.
    decl += ["  event run;", "  always begin", "    @(run);",
             "    " + statement("always", ["a", "b"]), "  end"]
    for order, says in (("ab", "in order at 2"), ("ba", "failed at 1")):
        body += ["    from = $time; ->run;", *[f"    #1 ->{e};" for e in order], "    #1;"]
        exp.append(f"always: {says}")
    # The list is taken when the statement runs; later assignments do not
    # change it (15.5.5.1).
    w = statement("captured", ["k", "b"])
    body += ["    from = $time; k = a;", f"    fork {w} join_none", "    #1 k = c; ->k;",
             "    #1 ->a;", "    #1 ->b;", "    #1;"]
    exp.append("captured: in order at 3")
    # Two processes, each with a position of its own.
    body += ["    from = $time;", f"    fork {statement('first', ['a', 'b', 'c'])} "
             f"{statement('second', ['b', 'c'])} join_none", "    #1 ->a;", "    #1 ->b;",
             "    #1 ->c;", "    #1;"]
    exp += ["first: in order at 3", "second: in order at 3"]
    # Ended from outside: nothing is printed, and the events go on.
    for how, start, stop in (
            ("disable", "fork begin : inner {w} end join_none", "disable inner;"),
            ("disable_fork", "fork {w} join_none", "disable fork;"),
            ("kill", "fork begin killed = process::self(); {w} end join_none", "killed.kill();")):
        body += ["    from = $time;", "    " + start.replace("{w}", statement(how, ["a", "b"])),
                 "    #1 ->a;", f"    #1 {stop}", "    ->b;", "    #1 ->c;",
                 f'    $display("{how}: over");']
        exp.append(f"{how}: over")
    # The same process waits again after an end from outside.
    body += ["    from = $time;", f"    fork {statement('again', ['a', 'b'])} join_none",
             "    #1 ->a; ->b;", "    #1;"]
    exp.append("again: in order at 1")
    out = ["package shared;", "  event p, q;", "endpackage", "interface bus;", "  event p, q;",
           "endinterface", "typedef struct {", "  event p, q;", "} pair;", "module top;",
           "  event a, b, c, k;", "  event e [3];", "  int i = 1, from;", "  pair s;",
           "  process killed;", "  class box;", "    event p, q;", "    event r [3];",
           "    static event sp, sq;", "    task waits;",
           "      " + statement("method", ["p", "q"]), "    endtask", "  endclass",
           "  box o = new;", "  bus u_bus();", "  virtual bus v = u_bus;", *decl,
           "  initial begin", *body, "    $finish;", "  end", "endmodule"]
    return test("wait_order_places", "wait_order in each kind of procedure, with events named in "
                "each way, with its list taken when it runs, in two processes, and ended by "
                "disable, disable fork and process::kill", out, exp)


def default():
    """The forms without else and without a statement on success."""
    forms = [
        ("neither", "wait_order (a, b);"),
        ("success", 'wait_order (a, b) $display("success: in order");'),
        ("failure", 'wait_order (a, b) else $display("failure: failed");'),
        ("block", 'wait_order (a, b) begin #1 $display("block: in order"); end else begin '
                  '#1 $display("block: failed"); end'),
    ]
    body, exp, marks = [], [], []
    for name, text in forms:
        for order in ("ab", "ba"):
            body += [f"    fork begin {text} $display(\"{name}: goes on\"); end join_none",
                     *[f"    #1 ->{e};" for e in order], "    #2;"]
            good = order == "ab"
            if not good and name in ("neither", "success"):
                marks.append(len(body) - 4)
            says = {("success", True): "in order", ("failure", False): "failed",
                    ("block", True): "in order", ("block", False): "failed"}.get((name, good))
            if says:
                exp.append(f"{name}: {says}")
            exp.append(f"{name}: goes on")
    out = ["module top;", "  event a, b;", "  initial begin", *body, "    $finish;", "  end",
           "endmodule"]
    return out, exp, marks


def null():
    out = ["module top;", "  event a, b;", "  initial begin", "    b = null;",
           '    $display("before");', "    wait_order (a, b);", '    $display("after");', "  end",
           "endmodule"]
    return out, ["before"]


def header(name, text, extra=()):
    return ["/*", f":name: {name}", f":description: {text}", ":tags: sched events",
            ":type: simulation", ":lrm: 1800-2023 15.5.4 15.5.5", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_wait_order_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", *extra, "*/",
            "// Generated by tools/gen_wait_order_matrix.py; change the generator, not this file."]


def test(name, text, rows, exp):
    sv = [*header(name, text), "`timescale 1ns/1ns", *rows, ""]
    return {f"{name}.sv": "\n".join(sv), f"{name}.expected": "\n".join(exp) + "\n"}


def with_stderr(name, text, rows, exp, errors, extra=()):
    """A test whose reports are compared: errors gives them from the lines of rows."""
    head = header(name, text, [f":expected_stderr: @{name}.stderr", *extra])
    sv = [*head, "`timescale 1ns/1ns", *rows, ""]
    return {f"{name}.sv": "\n".join(sv), f"{name}.expected": "\n".join(exp) + "\n",
            f"{name}.stderr": "".join(line + "\n" for line in errors(len(head) + 2))}


def files():
    out = matrix() | places()
    rows, exp, marks = default()
    times = []
    # Each form takes four time units for an order; the failure comes at the first trigger.
    for i in marks:
        times.append((i, sum(1 + (r.strip() == "#2;") for r in rows[3:3 + i] if "#" in r and
                             not r.strip().startswith("fork")) + 1))
    out |= with_stderr("wait_order_default", "wait_order without an else statement, which reports "
                       "an error when it fails, and without a statement on success", rows, exp,
                       lambda base: [f"wait_order_default.sv:{base + 3 + i}: error: wait_order "
                                     f"failed [top @ {t}ns]" for i, t in times])
    rows, exp = null()
    out |= with_stderr("wait_order_null", "wait_order on a null event is a run-time error", rows,
                       exp, lambda base: [f"wait_order_null.sv:{base + 5}: error: wait on a null "
                                          "event [top @ 0ns]"], [":expected_exit: nonzero"])
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_wait_order_matrix: {path.relative_to(OUT.parent.parent.parent)} is out "
                      "of date; run tools/gen_wait_order_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
