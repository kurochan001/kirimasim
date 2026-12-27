#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Every place of a variable x every selection x every statement.

What a target or an operand means is decided in one place, whatever the
statement and wherever the variable is (CLAUDE.md, "The container does not
change meaning"). So each combination of PLACES, SELECTIONS and STATEMENTS
gives the value that the model below computes, or is refused with its
position (CLI.md 5). A wrong value, a crash, an internal error, a hang or a
refusal without a position is a failure.

- ILLEGAL: the combinations that 1800-2023 does not allow, each with its
  clause. slang reports them.
- REFUSED: what kirimasim does not implement yet, one row for one mechanism.
  A combination outside the table has to work. A row that a combination no
  longer needs is a failure too: take it out of the table. The table is the
  list of the missing mechanisms, so it grows only by a new mechanism.

One design for each place, with a subroutine or a method for each case, so a
refused case leaves the others. When a design ends in another way than these,
its cases run one by one, and the report names those that fail.
"""

import argparse
import collections
import concurrent.futures
import re
import subprocess
import sys
import tempfile
from pathlib import Path

TYPES = """package types;
  typedef struct packed { logic [3:0] hi, lo; } pair;
  typedef struct { logic [7:0] t; int n; pair p; } flat;
  typedef struct { logic [7:0] t; int n; pair p; logic [3:0] a[2]; } row;
  typedef union tagged { void None; logic [7:0] B; pair P; } some;
  typedef union tagged packed { void None; logic [7:0] B; } word;
  typedef union { logic [7:0] B; pair P; logic [3:0] a[2]; } raw;
  typedef struct { logic [7:0] t; int n; pair p; some u; word w; } choice;
  typedef struct { logic [7:0] t; int n; pair p; raw r; } mixed;
  function automatic raw start_raw(); start_raw.B = 8'h3c; endfunction
endpackage
"""
BUS = "interface bus; import types::*; {T} m; {T} w[3]; endinterface"
CLASS = ("class c; {T} m; static {T} s; {T} w[3]; struct {{ int z; {T} m; }} n; virtual bus v;"
         "{OWN} {METHODS} endclass class e; c o = new; endclass")
# Each container is declared only in the places that use it.
CONTAINERS = {"queue": "{T} q[$];", "dynamic array": "{T} d[];",
              "associative array": "{T} h[int];", "string key": "{T} hs[string];",
              "queue in an array": "{T} qa[2][$];",
              "associative array in rows": "{T} ha[1:0][2][int];",
              "queue in a structure": "struct {{ int z; {T} q[$]; }} nq;",
              "associative array in a structure": "struct {{ int z; {T} h[int]; }} nh;",
              "queue in a structure of an array": "struct {{ {T} q[$]; int z; }} aq[2];",
              "queue in a structure of a dynamic array": "struct {{ int z; {T} q[$]; }} dq[];",
              "associative array in a structure of an associative array":
                  "struct {{ {T} h[int]; int z; }} hh[int];"}

# name: (the path, what the case declares, what it does first). The module
# declares the rest (design()).
PLACES = {
    "variable": ("m", "", ""),
    "element": ("w[1]", "", ""),
    "element at k": ("w[k]", "", ""),
    "row of rows": ("g[j][k]", "", ""),
    "queue": ("q[1]", "", "q = {z, z};"),
    "dynamic array": ("d[k]", "", "d = new[3];"),
    "associative array": ("h[k]", "", ""),
    "string key": ('hs["x"]', "", ""),
    "structure": ("n.m", "", ""),
    "package": ("store::m", "", ""),
    "interface": ("b.m", "", ""),
    "virtual interface": ("v.m", "", ""),
    "array of a virtual interface": ("v.w[k]", "", ""),
    "hierarchical name": ("u.m", "", ""),
    "property": ("o.m", "", ""),
    "static property": ("c::s", "", ""),
    "array property": ("o.w[k]", "", ""),
    "queue property": ("o.q[1]", "", "o.q = {z, z};"),
    "dynamic array property": ("o.d[k]", "", "o.d = new[3];"),
    "associative array property": ("o.h[k]", "", ""),
    "structure property": ("o.n.m", "", ""),
    "object of an object": ("x.o.m", "", ""),
    "object of an array": ("os[j].m", "", ""),
    "virtual interface property": ("o.v.m", "", "o.v = b;"),
    "method": ("m", "", ""),
    "automatic": ("y", "{T} y;", ""),
    "automatic array": ("y[k]", "{T} y[3];", ""),
    "static local": ("y", "static {T} y;", ""),
    "ref argument": ("y", "", ""),
    "inout argument": ("y", "", ""),
    "queue in an array": ("qa[j][1]", "", "qa[1] = {z, z};"),
    "associative array in rows": ("ha[1][j][k]", "", ""),
    "queue in a structure": ("nq.q[1]", "", "nq.q = {z, z};"),
    "associative array in a structure": ("nh.h[k]", "", ""),
    "queue in a structure of an array": ("aq[j].q[1]", "", "aq[1].q = {z, z};"),
    "queue in a structure of a dynamic array":
        ("dq[j].q[1]", "", "dq = new[2]; dq[1].q = {z, z};"),
    "associative array in a structure of an associative array": ("hh[j].h[k]", "", ""),
    "queue in an array property": ("o.qa[j][1]", "", "o.qa[1] = {z, z};"),
    "queue in a structure property": ("o.nq.q[1]", "", "o.nq.q = {z, z};"),
    "associative array in a structure property": ("o.nh.h[k]", "", ""),
    "automatic queue in an array": ("y[j][1]", "{T} y[2][$];", "y[1] = {z, z};"),
    "automatic queue in a structure": ("y.q[1]", "struct {{ int z; {T} q[$]; }} y;",
                                       "y.q = {z, z};"),
    "queue last": ("q[$]", "", "q = {z, z};"),
    "queue last property": ("o.q[$-1]", "", "o.q = {z, z};"),
    "ref port": ("y", "", ""),
    "ref port of an element": ("y", "", ""),
    "ref port of a member": ("y", "", ""),
    "ref port through another": ("y", "", ""),
}
# What the instance connects to the ref port y (23.3.3.2).
CONNECTED = {"ref port": "m", "ref port of an element": "w[1]", "ref port of a member": "n.m",
             "ref port through another": "w[2]"}


def bits(of, low, width):
    get, put = of
    mask = (1 << width) - 1
    return (lambda s: get(s) >> low & mask,
            lambda s, v: put(s, get(s) & ~(mask << low) | (v & mask) << low))


def member(name):
    return lambda s: s[name], lambda s, v: s.__setitem__(name, v)


T, N, P, A, U, W, R = (member(m) for m in "tnpauwr")
# name: (the text, its width, the value that statements give, its accessors).
# i is 2 and j is 1. The array member and the unions are in designs of their
# own, as some places refuse a structure with one.
SELECTIONS = {
    "member": (".t", 8, 0xC3, T), "part": (".t[3:0]", 4, 7, bits(T, 0, 4)),
    "bit at i": (".t[i]", 1, 1, bits(T, 2, 1)), "part at i": (".t[i+:4]", 4, 9, bits(T, 2, 4)),
    "int": (".n", 32, 77, N), "part of int": (".n[7:0]", 8, 0x11, bits(N, 0, 8)),
    "packed": (".p", 8, 0x3C, P), "packed member": (".p.hi", 4, 5, bits(P, 4, 4)),
    "part of packed": (".p.lo[1:0]", 2, 1, bits(P, 0, 2)),
    "array element": (".a[1]", 4, 6, A), "array element at j": (".a[j]", 4, 6, A),
    "part of element": (".a[j][2:1]", 2, 1, bits(A, 1, 2)),
    "bit of element": (".a[j][i]", 1, 0, bits(A, 2, 1)),
    "tagged member": (".u.B", 8, 0xC3, U), "part of tagged member": (".u.B[3:0]", 4, 7, bits(U, 0, 4)),
    "packed tagged member": (".w.B", 8, 0xC3, W),
    "part of packed tagged": (".w.B[i+:4]", 4, 6, bits(W, 2, 4)),
    "union member": (".r.B", 8, 0xC3, R), "part of union member": (".r.B[3:0]", 4, 7, bits(R, 0, 4)),
    "part at i of union member": (".r.B[i+:4]", 4, 9, bits(R, 2, 4)),
    "packed member in a union": (".r.P.hi", 4, 5, bits(R, 4, 4)),
    "union element": (".r.a[1]", 4, 6, bits(R, 4, 4)),
    "union element at j": (".r.a[j]", 4, 6, bits(R, 4, 4)),
}
START = {"t": 0x5A, "n": 100, "p": 0x96, "a": 0xC, "u": 0x3C, "w": 0xA5, "r": 0x3C}
# The type of the variable: its start, and the members that a case shows.
KINDS = {
    "flat": ("'{8'h5a, 100, 8'h96}", ["t", "n", "p"]),
    "row": ("'{8'h5a, 100, 8'h96, '{4'h3, 4'hc}}", ["t", "n", "p", "a[0]", "a[1]"]),
    "choice": ("'{8'h5a, 100, 8'h96, tagged B 8'h3c, tagged B 8'ha5}",
               ["t", "n", "p", "u.B", "w.B"]),
    "mixed": ("'{8'h5a, 100, 8'h96, start_raw()}", ["t", "n", "p", "r.B"]),
}


def same(old, value, mask):
    return value, 0


def step(old, value, mask):
    return (old + 1) & mask, 0


# name: (the text, from (old, value, mask) to what is stored and what r has).
# L is the place, V the value, O the old value, W the width, H the digits.
STATEMENTS = {
    "=": ("L = V;", same), "= #1": ("L = #1 V;", same),
    "<=": ("L <= V; #1;", same), "<= #1": ("L <= #1 V; #2;", same),
    "+=": ("L += 1;", step), "^=": ("L ^= V;", lambda o, v, m: (o ^ v, 0)),
    "++": ("L++;", step), "r = ++": ("r = ++L;", lambda o, v, m: ((o + 1) & m,) * 2),
    "for": ("for (int f = 0; f < 1; f++, L = V) begin end", same),
    "output": ("give_W(L, V);", same), "inout": ("next_W(L);", step),
    "ref": ("next_ref_W(L);", step), "ref int": ("next_ref_int(L);", step),
    "concatenation": ("{L, r4} = {V, 4'h9};", same),
    "concatenation <=": ("{r4, L} <= {4'h9, V}; #1;", same),
    "stream": ("{>>{L}} = V;", same), "$sscanf": ('r4 = $sscanf("H", "%h", L);', same),
    "$cast": ("r4 = $cast(L, V);", same),
    "force": ("force L = V; #1; release L; #1;", same),
    "randomize": ("r4 = std::randomize(L) with { L == V; };", same),
    "read": ("r = L;", lambda o, v, m: (o, o)),
    "expression": ("r = L + V;", lambda o, v, m: (o, o + v)),
    "case": ("case (L) O: r = 5; default: r = 6; endcase", lambda o, v, m: (o, 5)),
    "wait": ("fork begin wait (L == V); r = 1; end begin #1; L = V; end join",
             lambda o, v, m: (v, 1)),
    "@": ("fork begin @(L); r = 1; end begin #1; L = V; #1; end join", lambda o, v, m: (v, 1)),
}

# A whole unpacked row has its own argument type. Its second element
# is the one checked by the scalar model.
ROW_SELECTIONS = {"whole row": (".a", 4, 6, A)}
ROW_STATEMENTS = {"ref": ("next_row(L);", step),
                  "const ref": ("r = read_row(L);", lambda o, v, m: (o, o))}

DYNAMIC = "(automatic )?(queue( last)?|dynamic array|associative array|string key)( in .*)?( property)?"
AUTOMATIC = "automatic|automatic array|ref argument|inout argument"
PROPERTY = "property|array property|structure property|object of an (object|array)|method"
PARTS = ("part|bit at i|part at i|part of int|packed member|part of packed|part of element|"
         "bit of element|part of tagged member|packed tagged member|part of packed tagged|"
         "part (at i )?of union member|packed member in a union")
UPDATES = "<=|<= #1|concatenation <="
# (the places, the selections, the statements, the rule).
ILLEGAL = [
    (".*", PARTS, "ref|ref int", "13.5.2: no part of a packed value"),
    (".*", "int", "ref", "13.5.2: another type"),
    (".*", "(tagged |union )?member|packed|(array|union) element.*", "ref int",
     "13.5.2: another type"),
    (DYNAMIC, ".*", f"{UPDATES}|force", "10.4.2, 10.6.2: an element of a dynamically sized array"),
    (AUTOMATIC, ".*", f"{UPDATES}|force", "6.21: an automatic variable"),
    (PROPERTY, ".*", "force", "10.6.2: no object"),
    (".*", PARTS, "force", "10.6.2: no part of a variable"),
    (".*", "(array|union) element at j", "force", "10.6.2: the index is constant"),
    ("element at k|array of a virtual interface|row of rows", ".*", "force",
     "10.6.2: the index is constant"),
    # Every selection in this matrix includes a member access.
    (".*", ".*", "randomize", "18.12: the name of a variable"),
]
# (the places, the selections, the statements, the mechanism that is missing).
REFUSED = [
    (".*", "union (member|element.*)", "ref", "a reference to bits of a vector (SIR_SPEC.md 4.5)"),
]


def covers(table, case):
    return [row for row in table if all(re.fullmatch(p, x) for p, x in zip(row, case))]


class Case:
    def __init__(self, place, selection, statement, number):
        self.name, self.number = (place, selection, statement), number
        self.kind = ("mixed" if "union" in selection
                     else "row" if selection.endswith(("element", "at j", "row"))
                     else "choice" if "tagged" in selection else "flat")
        path, self.declared, self.first = PLACES[place]
        table = ROW_SELECTIONS if selection == "whole row" else SELECTIONS
        suffix, width, value, (get, put) = table[selection]
        text, model = (ROW_STATEMENTS if selection == "whole row" else STATEMENTS)[statement]
        state = dict(START)
        mask = (1 << width) - 1
        old = get(state)
        new, result = model(old, value, mask)
        put(state, new)
        values = {"L": path + suffix, "V": f"{width}'h{value:x}", "O": f"{width}'h{old:x}",
                  "W": str(width), "H": f"{value:x}"}
        text = re.sub(r"(?<![A-Za-z0-9_$])[LVO](?![A-Za-z0-9_])|(?<=_)W(?=\()|(?<=\")H(?=\")",
                      lambda m: values[m.group()], text)
        start, members = KINDS[self.kind]
        self.body = f"r = 0; {self.first} {path} = {start}; {text}"
        self.show = (f'$display("{number}:{" %h" * len(members)} %h", '
                     + ", ".join(f"{path}.{m}" for m in members) + ", r);")
        stored = [f"{state['t']:02x}", f"{state['n'] & 0xFFFFFFFF:08x}", f"{state['p']:02x}"]
        if self.kind == "row":
            stored += ["3", f"{state['a']:x}"]
        elif self.kind == "choice":
            stored += [f"{state['u']:02x}", f"{state['w']:02x}"]
        elif self.kind == "mixed":
            stored.append(f"{state['r']:02x}")
        self.expected = f"{number}: {' '.join(stored)} {result & 0xFFFFFFFF:08x}"


def design(place, cases):
    """The text, and the case of each line that holds one."""
    kind = cases[0].kind
    methods, tasks, calls = [], [], []
    for c in cases:
        name, declared = f"case_{c.number}", c.declared.format(T=kind)
        if place == "method":
            methods.append((c, f"task {name}(); {c.body} {c.show} endtask"))
            calls.append(f"o.{name}();")
        elif place.endswith("argument"):
            show = c.show.replace("y.", "m.")
            tasks.append((c, f"task automatic {name}({place.split()[0]} {kind} y); {c.body} "
                             f"endtask"))
            calls.append(f"{name}(m); {show}")
        else:
            tasks.append((c, f"task automatic {name}(); {declared} {c.body} {c.show} endtask"))
            calls.append(f"{name}();")
    widths = sorted({s[1] for s in SELECTIONS.values()})
    helpers = [f"function automatic void give_{w}(output logic [{w - 1}:0] a, "
               f"input logic [{w - 1}:0] b); a = b; endfunction "
               f"function automatic void next_{w}(inout logic [{w - 1}:0] a); a++; endfunction "
               f"function automatic void next_ref_{w}(ref logic [{w - 1}:0] a); a++; endfunction"
               for w in widths]
    helpers.append("function automatic void next_ref_int(ref int a); a++; endfunction")
    helpers += ["function automatic void next_row(ref logic [3:0] a[2]); a[1]++; endfunction",
                "function automatic int read_row(const ref logic [3:0] a[2]); "
                "return a[1]; endfunction"]
    container = place.removesuffix(" property").removesuffix(" last")
    own = CONTAINERS.get(container, "").format(T=kind)
    head, tail = CLASS.split("{METHODS}")
    head = head.format(OWN=own if place.endswith("property") else "", T=kind)
    lines = [*TYPES.splitlines(), BUS.format(T=kind), f"package store; import types::*; {kind} m; "
             "endpackage", f"module sub; import types::*; {kind} m; endmodule",
             "package values; int i = 2, j = 1, k = 2, r; logic [3:0] r4; endpackage",
             "module top; import types::*; import values::*;", *helpers, head]
    if place in CONNECTED:
        lines[-len(helpers) - 2] = (f"module part import types::*, values::*; (ref {kind} y);")
    where = {}
    for c, text in methods:
        lines.append(text)
        where[len(lines)] = c
    lines += [tail.format(T=kind), "  bus b(); sub u(); virtual bus v = b; c o = new; e x = new; "
              "c os[2];",
              f"  {kind} m, z, w[3], g[2][3]; {'' if place.endswith('property') else own}",
              f"  struct {{ int z; {kind} m; }} n;"]
    for c, text in tasks:
        lines.append(text)
        where[len(lines)] = c
    lines += ["  initial begin os[1] = new;", *calls, "  end", "endmodule"]
    if place in CONNECTED:
        within = "outer" if place.endswith("another") else "part"
        if within == "outer":
            lines.append(f"module outer import types::*; (ref {kind} x); part p(x); endmodule")
        lines += [f"module top; import types::*; {kind} m, w[3]; struct {{ int z; {kind} m; }} n; "
                  f"{within} p({CONNECTED[place]}); endmodule"]
    return "\n".join(lines) + "\n", where


def run(exe, flags, cases):
    """What each case did: 'ok', or its error, or 'failed' with the reason."""
    place, left, found = cases[0].name[0], list(cases), {}
    while left:
        text, where = design(place, left)
        with tempfile.TemporaryDirectory() as work:
            (Path(work) / "x.sv").write_text(text)
            try:
                p = subprocess.run([exe, "--error-limit=0", *flags, "x.sv"], cwd=work, text=True,
                                   capture_output=True, timeout=600, check=False)
            except subprocess.TimeoutExpired:
                p = None
        errors = {}
        for line, message in re.findall(r"^x\.sv:(\d+):\d+: error: (.*)$", p.stderr if p else "",
                                        re.M):
            errors.setdefault(where.get(int(line)), message)
        shared = errors.pop(None, None)  # in a declaration that the cases share
        if p and p.returncode == 2 and (errors or shared):
            if shared:
                errors = {c: errors.get(c, shared) for c in left}
            found.update(errors)
            left = [c for c in left if c not in errors]
            continue
        out = dict(re.findall(r"^((\d+):.*)$", p.stdout, re.M)) if p else {}
        out = {int(number): line for line, number in out.items()}
        noise = [l for l in p.stderr.splitlines() if "info:" not in l] if p else []
        if p and p.returncode == 0 and not noise:
            for c in left:
                got = out.get(c.number)
                found[c] = "ok" if got == c.expected else f"failed: {got!r}, not {c.expected!r}"
            break
        if len(left) > 1:
            for c in left:
                found.update(run(exe, flags, [c]))
            break
        reason = f"exit code {p.returncode}: {p.stderr[-300:]}" if p else "timeout"
        found[left[0]] = f"failed: {reason}"
        break
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--kirimasim", required=True, type=lambda p: str(Path(p).resolve()))
    ap.add_argument("--jobs", type=int, default=2)
    ap.add_argument("--places", default=".*", help="a regular expression")
    ap.add_argument("--list", action="store_true", help="print each refusal")
    ap.add_argument("flags", nargs="*", help="given to kirimasim")
    args = ap.parse_args()
    groups = collections.defaultdict(list)
    number = 0
    for place in PLACES:
        for selection in (*SELECTIONS, *ROW_SELECTIONS):
            for statement in (ROW_STATEMENTS if selection in ROW_SELECTIONS else STATEMENTS):
                number += 1
                if re.fullmatch(args.places, place):
                    case = Case(place, selection, statement, number)
                    groups[place, case.kind].append(case)
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        found = {}
        for part in pool.map(lambda g: run(args.kirimasim, args.flags, g), groups.values()):
            found.update(part)
    count, bad, used = collections.Counter(), [], set()
    for case, result in found.items():
        name = " | ".join(case.name)
        illegal, refused = covers(ILLEGAL, case.name), covers(REFUSED, case.name)
        unsupported = result.startswith("unsupported: ")
        kind = "ok" if result == "ok" else "refused" if unsupported else "illegal"
        count[kind if not result.startswith("failed") else "failed"] += 1
        if args.list and kind != "ok":
            print(f"{name}: {result}")
        if result.startswith("failed"):
            bad.append(f"{name}: {result}")
        elif (kind == "illegal") != bool(illegal):
            bad.append(f"{name}: {result}, and ILLEGAL has {illegal or 'no row'}")
        elif kind == "refused" and not refused:
            bad.append(f"{name}: {result}, and REFUSED has no row")
        elif kind == "ok" and refused:
            bad.append(f"{name}: works now; take it out of REFUSED ({refused[0][3]})")
        used.update(id(row) for row in refused)
    if args.places == ".*":
        bad += [f"REFUSED: no combination needs {row}" for row in REFUSED if id(row) not in used]
    print(", ".join(f"{count[k]} {k}" for k in ("ok", "refused", "illegal", "failed")))
    for line in bad[:60]:
        print(line, file=sys.stderr)
    if bad:
        print(f"{len(bad)} combinations differ from the tables", file=sys.stderr)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
