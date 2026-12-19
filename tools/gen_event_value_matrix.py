#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of events as values of TEST_SUITE.md ("P16 M2
matrices") in tests/suite/values/.

  tools/gen_event_value_matrix.py           # writes the files
  tools/gen_event_value_matrix.py --check   # exit 1 if a file differs

An event variable holds a reference to an event, or null (15.5.5,
SCHEDULER_SPEC.md 9.4). Assigning it copies the reference; a wait keeps the
event it was registered with; ->> takes its event when it runs; comparisons
and conditions look at the reference.

event_value_matrix. The same kind of script for each place of the variables
(PLACES): v and w start with events of their own and are assigned to each
other, to a, to b and to null in every way of WAYS, between triggers (-> and
->>) and waits (@ and triggered). The steps come from a fixed random
sequence. Each tick prints the comparisons, the conditions, which waits ended
and what triggered gives.

event_value_forms. Forms that have no place of their own in the scripts:
initial values, whole structures and arrays, functions that return them, case
and inside, always_comb, wait, continuous assignment and ports, elements that
do not exist.

event_value_null_wait. @ on a null event, a run-time error.

The expected outputs of the first come from a model of references and waiters
(Model), and those of the others are worked out by hand from the rule. A
person checks them once for all the tests made from them (TEST_SUITE.md,
"Sampling by people").
"""

from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "values"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1
SCRIPTS = 8
STEPS = 14
WAITS = 6

# place -> (v, w, where the script runs, whether a nonblocking assignment may
# write them, whether a ref argument may take them). The text of the script
# stands in an initial procedure, a task of the class, or a task with the
# formals. The front end takes no nonblocking assignment to a class property
# of any type yet, and a ref argument takes one of an integral, real, string
# or container type only (SIR_SPEC.md 5.8, object.ref).
PLACES = {
    "module": ("v", "w", "initial", True, True),
    "interface": ("u_bus.v", "u_bus.w", "initial", True, True),
    "virtual_interface": ("h.v", "h.w", "initial", True, False),
    "package": ("shared::v", "shared::w", "initial", True, True),
    "member": ("s.v", "s.w", "initial", True, True),
    "element": ("e[0]", "e[2]", "initial", True, True),
    "run_time_element": ("e[i]", "e[i + 1]", "initial", True, True),
    "automatic": ("l", "m", "automatic", False, True),
    "automatic_member": ("l.v", "l.w", "automatic_struct", False, True),
    "automatic_element": ("l[i]", "l[i + 1]", "automatic_array", False, True),
    "formal": ("l", "m", "formal", False, True),
    "property": ("o.v", "o.w", "initial", False, False),
    "property_member": ("o.s.v", "o.s.w", "initial", False, False),
    "property_element": ("o.e[i]", "o.e[i + 1]", "initial", False, False),
    "static_property": ("box::sv", "box::sw", "initial", True, True),
    "method": ("v", "w", "method", False, False),
}
# The ways of writing {x} = {y}; they all take the reference at once. nba
# writes in the NBA region and delay a time unit later.
WAYS = ["{x} = {y};", "by_output({x}, {y});", "by_inout({x}, {y});", "by_ref({x}, {y});",
        "{x} = picked({y});", "{x} = one ? {y} : c;", "{x} = zero ? c : {y};",
        "t = {y}; {x} = t;", "static_output({x}, {y});", "{x} = static_picked({y});",
        "nba", "delay"]
REF = WAYS.index("by_ref({x}, {y});")


class Model:
    """References and waiters. An event is a number; null is None."""

    def __init__(self):
        self.env = {"a": 1, "b": 2, "v": 3, "w": 4, "null": None}
        self.time = 0
        self.at = {}  # event -> the time of its last trigger
        self.waits = []  # (number, event) of @, and (number, name) of triggered
        self.ended = set()
        self.nba = []

    def triggered(self, x):
        e = self.env[x]
        return e is not None and self.at.get(e) == self.time

    def settle(self):
        for wait in list(self.waits):
            number, kind, x = wait
            if kind == "triggered" and self.triggered(x):
                self.ended.add(number)
                self.waits.remove(wait)

    def trigger(self, event):
        if event is None:
            return
        self.at[event] = self.time
        for wait in list(self.waits):
            if wait[1] == "event" and wait[2] == event:
                self.ended.add(wait[0])
                self.waits.remove(wait)
        self.settle()

    def assign(self, x, reference):
        self.env[x] = reference
        self.settle()

    def finish(self):
        """The NBA region, then the next time unit."""
        for kind, x, reference in self.nba:
            if kind == "trigger":
                self.trigger(reference)
            else:
                self.assign(x, reference)
        self.nba = []
        self.time += 1


def bits(values):
    return "".join(str(int(bool(v))) for v in values)


def script(rng, place, number, way):
    """One script: its statements and the lines it prints."""
    v, w, _, nba, ref = PLACES[place]
    name = {"v": v, "w": w, "a": "a", "b": "b", "null": "null"}
    m = Model()
    out = ["own_v = fresh(); own_w = fresh();", f"{v} = own_v; {w} = own_w; ended = 0;"]
    exp, waits, tag = [], 0, f"{place} {number}"

    def show():
        e = m.env
        out.append(f'$display("{tag} refs %b%b%b%b%b%b%b triggered %b%b%b%b", {v} == {w}, '
                   f"{v} === a, {w} != b, null !== {v}, {w} == null, !{v}, {w} ? 1'b1 : 1'b0, "
                   f"{v}.triggered, {w}.triggered, a.triggered, b.triggered);")
        exp.append(f"{tag} refs " + bits([e["v"] == e["w"], e["v"] == 1, e["w"] != 2,
                                          e["v"] is not None, e["w"] is None, e["v"] is None,
                                          e["w"] is not None]) +
                   " triggered " + bits(m.triggered(x) for x in "vwab"))

    def tick():
        show()
        m.finish()
        out.append(f'#1 $display("{tag} ended %b", ended); ended = 0;')
        exp.append(f"{tag} ended " + bits(i in m.ended for i in reversed(range(WAITS))))
        m.ended.clear()

    for _ in range(STEPS):
        kind = rng.choice(["set", "set", "set", "trigger", "trigger", "nb", "wait", "wait", "tick"])
        x = rng.choice("vw")
        if kind == "set":
            y = rng.choice([n for n in ("v", "w", "a", "a", "b", "null") if n != x])
            form = WAYS[way[0] % len(WAYS)]
            way[0] += 1
            if form == "nba" and nba:
                out.append(f"{name[x]} <= {name[y]};")
                m.nba.append(("assign", x, m.env[y]))
            elif form in ("nba", "delay"):
                # The reference is taken before the delay.
                show()
                reference = m.env[y]
                out.append(f"{name[x]} = #1 {name[y]};")
                m.finish()
                m.assign(x, reference)
            else:
                if form == WAYS[REF] and not ref:
                    form = WAYS[0]
                if y == "null" and "?" in form:
                    form = WAYS[0]
                out.append(form.format(x=name[x], y=name[y]))
                m.assign(x, m.env[y])
        elif kind == "trigger":
            x = rng.choice("vwab")
            out.append(f"->{name[x]}; #0;")
            m.trigger(m.env[x])
        elif kind == "nb":
            out.append(f"->> {name[x]};")
            m.nba.append(("trigger", x, m.env[x]))
        elif kind == "wait" and waits < WAITS:
            if rng.random() < 0.3:
                out.append(f"fork begin wait ({name[x]}.triggered); ended[{waits}] = 1; end "
                           "join_none #0;")
                m.waits.append((waits, "triggered", x))
                m.settle()
                waits += 1
            elif m.env[x] is not None:
                out.append(f"fork begin @({name[x]}); ended[{waits}] = 1; end join_none #0;")
                m.waits.append((waits, "event", m.env[x]))
                waits += 1
        elif kind == "tick":
            tick()
    tick()
    out.append("disable fork;")
    return out, exp


SHARED = ["package shared;", "  event v, w;", "endpackage", "interface bus;", "  event v, w;",
          "endinterface"]
HELPERS = [
    "function automatic event fresh();", "  automatic event made;", "  return made;",
    "endfunction",
    "function automatic void by_output(output event x, input event y);", "  x = y;", "endfunction",
    "function automatic void by_inout(inout event x, input event y);", "  x = y;", "endfunction",
    "function automatic void by_ref(ref event x, input event y);", "  x = y;", "endfunction",
    "function void static_output(output event x, input event y);", "  x = y;", "endfunction",
    "function automatic event picked(input event y);", "  return y;", "endfunction",
    "function event static_picked(input event y);", "  static_picked = y;", "endfunction"]


def matrix():
    exp, initial, method, formal = [], [], [], []
    way = [0]
    for index, place in enumerate(PLACES):
        where = PLACES[place][2]
        body = []
        for number in range(SCRIPTS):
            rows, lines = script(random.Random(1000 * index + number), place, number, way)
            body += rows
            exp += lines
        if where == "method":
            method = body
            initial += ["    o.run();"]
        elif where == "formal":
            formal = body
            initial += ["    run_formal(v, w);"]
        else:
            local = {"automatic": ["automatic event l, m;"],
                     "automatic_struct": ["automatic pair l;"],
                     "automatic_array": ["automatic event l [3];"]}.get(where, [])
            initial += ["    begin", *["      " + r for r in local + body], "    end"]
    out = [*SHARED, "typedef struct {", "  event v, w;", "} pair;", "event a, b, c, t;",
           "event own_v, own_w;", "bit one = 1, zero = 0;", f"bit [{WAITS - 1}:0] ended;",
           *HELPERS, "class box;", "  event v, w;", "  event e [3];", "  pair s;",
           "  static event sv, sw;", "  task run();", *["    " + r for r in method], "  endtask",
           "endclass", "module top;", "  event v, w;", "  event e [3];", "  pair s;",
           "  int i = 1;", "  box o = new;", "  bus u_bus();", "  virtual bus h = u_bus;",
           "  task automatic run_formal(event l, event m);", *["    " + r for r in formal],
           "  endtask", "  initial begin", *initial, "    $finish;", "  end", "endmodule"]
    return test("event_value_matrix", f"event variables of {len(PLACES)} places assigned, "
                "compared, triggered and waited for by scripts whose result a model of references "
                "and waiters gives", out, exp)


# Each form: (name, declarations, statements, the lines it prints).
FORMS = [
    ("initial", ["event i_a;", "event i_b = i_a;", "event i_c = null;", "event i_d [2] = '{i_a, "
                 "null};"],
     ['$display("initial %b%b%b%b", i_a == i_b, i_c == null, i_d[0] == i_a, i_d[1] == null);'],
     ["initial 1111"]),
    ("own", ["event o_a, o_b, o_e [2];"],
     ['$display("own %b%b%b%b", o_a == null, o_a == o_b, o_e[0] == o_e[1], o_e[1] == null);'],
     ["own 0000"]),
    ("structure", ["pair s_a, s_b;"],
     ['$write("structure %b", s_a == s_b);', "s_b = s_a;",
      '$display("%b%b%b", s_a == s_b, s_b.v == s_a.v, s_b.v == s_a.w);', "s_b.w = null;",
      '$display("structure %b%b", s_a == s_b, s_a != s_b);'],
     ["structure 0110", "structure 01"]),
    ("array", ["event r_a [3], r_b [3];"],
     ['$write("array %b", r_a == r_b);', "r_b = r_a;",
      '$display("%b%b", r_a == r_b, r_b[2] == r_a[2]);', "r_b[0 +: 2] = r_a[1 +: 2];",
      '$display("array %b%b%b", r_b[0] == r_a[1], r_b[1] == r_a[2], r_b[2] == r_a[2]);'],
     ["array 011", "array 111"]),
    ("pattern", ["event p_a, p_b;", "pair p_s;", "event p_r [2];"],
     ["p_s = '{p_a, p_b};", "p_r = '{p_b, null};",
      '$display("pattern %b%b%b%b", p_s.v == p_a, p_s.w == p_b, p_r[0] == p_b, p_r[1] == null);'],
     ["pattern 1111"]),
    ("returned", ["pair f_s;", "event f_a;",
                  "function automatic pair f_make(event x); pair made; made.v = x; "
                  "made.w = null; return made; endfunction"],
     ["f_s = f_make(f_a);", '$display("returned %b%b", f_s.v == f_a, f_s.w == null);'],
     ["returned 11"]),
    # The default of an event is a new one, also for an automatic output formal
    # and the variable of the function's name (Table 6-7, 13.3.2, 13.4.1).
    ("unwritten", ["event u_a, u_b, u_r [2];", "pair u_s, u_t;", "typedef event u_row [2];",
                   "task automatic u_out(output event x, output pair y, output event z [2]);",
                   "endtask", "function automatic event u_event(); endfunction",
                   "function automatic pair u_pair(); endfunction",
                   "function automatic u_row u_array(); endfunction"],
     ["u_b = u_a; u_out(u_a, u_s, u_r);",
      '$write("unwritten %b%b%b%b", u_a != null, u_a != u_b, u_s.v != null, u_s.v != u_s.w);',
      '$display("%b%b", u_r[1] != null, u_r[0] != u_r[1]);',
      "u_a = u_event(); u_b = u_event(); u_s = u_pair(); u_t = u_pair(); u_r = u_array();",
      '$write("unwritten %b%b%b%b", u_a != null, u_a != u_b, u_s.v != null, u_s.v != u_s.w);',
      '$display("%b%b%b", u_s.v != u_t.v, u_r[1] != null, u_r[0] != u_r[1]);'],
     ["unwritten 111111", "unwritten 1111111"]),
    ("structure_argument", ["pair g_s;", "event g_a;",
                            "task automatic g_out(output pair x, input event y); x.v = y; "
                            "x.w = y; endtask",
                            "task automatic g_inout(inout pair x); x.w = null; endtask"],
     ["g_out(g_s, g_a);", '$write("structure_argument %b%b", g_s.v == g_a, g_s.w == g_a);',
      "g_inout(g_s);", '$display("%b%b", g_s.v == g_a, g_s.w == null);'],
     ["structure_argument 1111"]),
    ("case", ["event c_a, c_b, c_v;"],
     ["c_v = c_b;",
      'case (c_v) c_a: $display("case a"); null: $display("case null"); c_b: $display("case b"); '
      'default: $display("case other"); endcase', "c_v = null;",
      'case (c_v) c_a, c_b: $display("case one"); null: $display("case null"); endcase',
      "c_v = fresh();",
      'case (c_v) c_a, c_b, null: $display("case one"); default: $display("case other"); endcase'],
     ["case b", "case null", "case other"]),
    ("inside", ["event n_a, n_b, n_v;"],
     ["n_v = n_b;", '$display("inside %b%b", n_v inside {n_a, n_b}, n_a inside {n_b, n_v});'],
     ["inside 10"]),
    ("condition", ["event q_a, q_v;", "int q_n;"],
     ["q_v = q_a; q_n = 0;", "while (q_v) begin q_n++; if (q_n == 3) q_v = null; end",
      'if (q_v) $display("condition wrong"); else $display("condition %0d", q_n);',
      "do q_n++; while (q_v);", "for (q_v = q_a; q_v; q_v = null) q_n++;",
      '$display("condition %0d %b", q_n, !q_v);'],
     ["condition 3", "condition 5 1"]),
    # A change of the reference evaluates the procedure again; a trigger does
    # not (9.2.2.2.1, 15.5.5).
    ("always_comb", ["event k_a, k_v;", "int k_n = 0, k_from;", "bit k_same;",
                     "always_comb begin k_same = k_v == k_a; count_k(); end",
                     "function void count_k(); k_n++; endfunction"],
     ["#1 k_from = k_n; ->k_v; ->k_a;",
      '#1 $display("always_comb %b %0d", k_same, k_n - k_from);', "k_v = k_a;",
      '#1 $display("always_comb %b %0d", k_same, k_n - k_from);'],
     ["always_comb 0 0", "always_comb 1 1"]),
    ("wait", ["event w_a, w_v;"],
     ['fork begin wait (w_v == w_a); $display("wait %0d", $time - from); end join_none',
      "from = $time; #1 ->w_v; #1 w_v = w_a; #1;"],
     ["wait 2"]),
    ("wait_null", ["event x_v;"],
     ['fork begin wait (x_v == null); $display("wait_null %0d", $time - from); end join_none',
      "from = $time; #3 x_v = null; #1;"],
     ["wait_null 3"]),
    ("change", ["event y_a, y_v;"],
     ['fork begin @(y_v == y_a); $display("change %0d", $time - from); end join_none',
      "from = $time; #1 ->y_v; #1 y_v = y_a; #1;"],
     ["change 2"]),
    ("assign", ["event z_a;", "event z_v;", "assign z_v = z_a;"],
     ['fork begin @(z_v); $display("assign %b", z_v == z_a); end join_none', "#1 ->z_a; #1;"],
     ["assign 1"]),
    ("port", ["event h_a;", "waiter h_u(h_a);"], ["#1 ->h_a; #1;"], ["port 1"]),
    # An element that does not exist reads as null (Table 7-1), and a write to
    # it is ignored.
    ("missing", ["event m_e [3], m_a;", "int m_i = 7;"],
     ['$write("missing %b%b", m_e[m_i] == null, m_e[m_i].triggered);', "m_e[m_i] = m_a; ->m_e[m_i];",
      '$display("%b%b", m_e[0] == m_a, m_e[2] == m_a);'],
     ["missing 1000"]),
    ("nonblocking", ["event j_a, j_b, j_v, j_w;"],
     ["j_v = j_a; j_w = j_b; j_v <= j_w; j_w <= j_v;",
      '$write("nonblocking %b%b", j_v == j_a, j_w == j_b);',
      '#1 $display("%b%b", j_v == j_b, j_w == j_a);', "j_v <= #2 j_a; #1;",
      '$write("nonblocking %b", j_v == j_a);', '#2 $display("%b", j_v == j_a);'],
     ["nonblocking 1111", "nonblocking 01"]),
    ("copy", ["box d_o = new, d_p;"],
     ["d_o.v = d_o.w; d_p = new d_o;",
      '$display("copy %b%b%b%b", d_p.v == d_o.w, d_p.e[1] == d_o.e[1], d_p.s.v == d_o.s.v, '
      "d_p.e[0] == d_o.e[1]);", "d_p = new;",
      '$display("copy %b%b%b%b", d_p.v == d_o.v, d_p.e[1] == d_o.e[1], d_p.s.v == d_o.s.v, '
      "d_p.e[0] == null);"],
     ["copy 1110", "copy 0000"]),
    ("parameter", ["event t_a;", "holder #(event) t_h = new;"],
     ["t_h.held = t_a;", '$display("parameter %b", t_h.get() == t_a);'], ["parameter 1"]),
    ("loop", ["event l_e [4], l_v;", "int l_n;"],
     ["foreach (l_e[k]) if (k % 2) l_e[k] = l_v;", "l_n = 0;",
      "foreach (l_e[k]) if (l_e[k] == l_v) l_n += k;", '$display("loop %0d", l_n);'],
     ["loop 4"]),
]


def forms():
    decl, body, exp = [], [], []
    for _, rows, statements, lines in FORMS:
        decl += ["  " + r for r in rows]
        body += ["    " + s for s in statements]
        exp += lines
    out = ["typedef struct {", "  event v, w;", "} pair;", "class box;", "  event v, w;",
           "  event e [3];", "  pair s;", "endclass", "class holder #(type T = int);",
           "  T held;", "  function T get(); return held; endfunction", "endclass",
           "module waiter(input event e);", '  initial begin @(e); $display("port 1"); end',
           "endmodule", "module top;", "  int from;", *["  " + h for h in HELPERS[:4]], *decl,
           "  initial begin", *body, "    $finish;", "  end", "endmodule"]
    return test("event_value_forms", "events in initial values, whole structures and arrays, "
                "returned values, case, inside, conditions, always_comb, wait, continuous "
                "assignments, ports, missing elements, nonblocking assignments and class copies",
                out, exp)


def null_wait():
    name = "event_value_null_wait"
    rows = ["module top;", "  event a;", "  initial begin", "    a = null;", "    ->a; ->> a;",
            '    #1 $display("triggered %b", a.triggered);', "    @(a);", '    $display("after");',
            "  end", "endmodule"]
    head = header(name, "@ on a null event is a run-time error, and a trigger does nothing",
                  [f":expected_stderr: @{name}.stderr", ":expected_exit: nonzero"])
    line = len(head) + 1 + rows.index("    @(a);") + 1
    return {f"{name}.sv": "\n".join([*head, "`timescale 1ns/1ns", *rows, ""]),
            f"{name}.expected": "triggered 0\n",
            f"{name}.stderr": f"{name}.sv:{line}: error: wait on a null event [top @ 1ns]\n"}


def header(name, text, extra=()):
    return ["/*", f":name: {name}", f":description: {text}", ":tags: values events",
            ":type: simulation", ":lrm: 1800-2023 6.17 15.5.3 15.5.5", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_event_value_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", *extra, "*/",
            "// Generated by tools/gen_event_value_matrix.py; change the generator, not this "
            "file."]


def test(name, text, rows, exp):
    sv = [*header(name, text), "`timescale 1ns/1ns", *rows, ""]
    return {f"{name}.sv": "\n".join(sv), f"{name}.expected": "\n".join(exp) + "\n"}


def files():
    return matrix() | forms() | null_wait()


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_event_value_matrix: {path.relative_to(OUT.parent.parent.parent)} is "
                      "out of date; run tools/gen_event_value_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
