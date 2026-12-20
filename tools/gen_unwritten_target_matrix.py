#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of calls that may leave the variable they write as it
is: $cast, input functions and first, last, next and prev of an associative array (6.24.2,
7.8.7, 7.9.4 to 7.9.7, 8.16; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_unwritten_target_matrix.py           # writes the files
  tools/gen_unwritten_target_matrix.py --check   # exit 1 if a file differs

The rules:
- A cast that is not valid, and a search that finds no index, assign nothing.
  An entry of an associative array is made when it is written, so none is
  made then: not in the array, not in an array around it, and not for the
  other members of a structure.
- A cast that is valid, and a search that finds an index, write the variable
  and make one entry.
- The indices, the keys and the handle in front of the variable are evaluated
  once in both cases, before the source of a cast: `$` is the last element
  that the queue has then.

The axes: the call; where the variables are (static, automatic, properties of
an object, static properties, members through a virtual interface); and in
each design the place of the variable
(an element of an associative array with keys of three types, a member of a
structure in one, both inside another associative array, a queue or a
fixed-size array, a member that is an array, and places that always exist).
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "containers"
PREFIX = "unwritten_target_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# The call: (the type it writes, the call that writes nothing, the one that
# writes, whether the variable has the value then), with L as the variable.
CALLS = {
    "cast_enum": ("color", "$cast(L, 9)", "$cast(L, 2)", "L == blue"),
    "cast_class": ("derived", "$cast(L, plain)", "$cast(L, good)", "L == good"),
    "first": ("int", "none.first(L)", "some.first(L)", "L == -7"),
    "last": ("int", "none.last(L)", "some.last(L)", "L == 7"),
    "next": ("int", "none.next(L)", "some.next(L)", "L == 7"),
    "prev": ("int", "none.prev(L)", "some.prev(L)", "L == -7"),
}
# Where the variables are: (the words, what stands in front of their names, and
# in front of the one that the call writes, where at() counts).
WHERE = {
    "static": ("static variables", "", ""), "automatic": ("automatic variables", "", ""),
    "property": ("properties of an object", "o[0].", "o[at(0)]."),
    "static_property": ("static properties", "shelf::", "shelf::"),
    "interface": ("members through a virtual interface", "v[0].", "v[at(0)]."),
}
# The place: (the declaration with T as the type, what has to be there first,
# the place, the number of entries, the calls of at(), name() and two() in the
# place, the entries before and after). P stands in front of each variable.
PLACES = {
    "element": ("T a[int]", "", "Pa[at(3)]", "Pa.num()", 1, 0, 1),
    "member": ("rec r[int]", "", "Pr[at(3)].t", "Pr.num()", 1, 0, 1),
    "nested": ("T nn[int][int]", "", "Pnn[at(3)][at(4)]", "Pnn.num()", 2, 0, 1),
    "nested member": ("rec nr[int][int]", "", "Pnr[at(3)][at(4)].t", "Pnr.num()", 2, 0, 1),
    "string key": ("T sa[string]", "", "Psa[name(5)]", "Psa.num()", 1, 0, 1),
    "member, string key": ("rec sr[string]", "", "Psr[name(5)].t", "Psr.num()", 1, 0, 1),
    "structure key": ("T ka[pair]", "", "Pka[two(6)]", "Pka.num()", 1, 0, 1),
    "in a queue": ("T qa[$][int]", "Pqa.push_back(empty);", "Pqa[at(0)][at(3)]",
                   "Pqa[0].num()", 2, 0, 1),
    "in the last of a queue": ("T qb[$][int]", "Pqb.push_back(empty);", "Pqb[$][at(3)]",
                               "Pqb[0].num()", 1, 0, 1),
    "member in a dynamic array": ("rec dr[][int]", "Pdr = new[2];", "Pdr[at(1)][at(3)].t",
                                  "Pdr[1].num()", 2, 0, 1),
    "in a fixed-size array": ("T fa[2][int]", "", "Pfa[at(1)][at(3)]", "Pfa[1].num()", 2, 0, 1),
    "member array": ("holder h", "", "Ph.m[at(3)]", "Ph.m.num()", 1, 0, 1),
    "queue": ("T q[$]", "repeat (2) Pq.push_back(zero);", "Pq[at(1)]", "Pq.size()", 1, 2, 2),
    "last of a queue": ("T qq[$]", "repeat (2) Pqq.push_back(zero);", "Pqq[$]", "Pqq.size()",
                        0, 2, 2),
    "fixed-size array": ("T x[4]", "", "Px[at(2)]", "$size(Px)", 1, 4, 4),
    "structure": ("rec s", "", "Ps.t", "1", 0, 1, 1),
}


def source(call, where):
    kind, fail, good, check = CALLS[call]
    _, prefix, counted = WHERE[where]
    declared = [f"  {d.replace('T ', kind + ' ', 1) if d.startswith('T ') else d};"
                for d, *_ in PLACES.values()]
    lines = ["package types;", "  typedef enum int {red = 1, blue = 2} color;",
             "  class base; endclass", "  class derived extends base; endclass",
             f"  typedef struct {{int n; {kind} t; string text;}} rec;",
             f"  typedef struct {{int n; {kind} m[int];}} holder;",
             "  typedef struct {int x; byte y;} pair;", "endpackage", "import types::*;"]
    if where == "interface":
        lines += ["interface shelf;", *declared, "endinterface"]
    lines += ["module top;", "  int none[int], some[int], calls, found;"]
    if where.endswith("property"):
        static = "static " if where == "static_property" else ""
        lines += ["  class shelf;", *(f"    {static}{d.strip()}" for d in declared),
                  "  endclass", "  shelf first = new, o[1] = '{first};"]
    elif where == "interface":
        lines += ["  shelf bus();", "  virtual shelf v[1] = '{bus};"]
    elif where == "static":
        lines += declared
    lines += [f"  {kind} empty[int], zero;",
              "  base plain = new;", "  derived good = new;",
              "  function int at(int n); calls++; return n; endfunction",
              '  function string name(int n); calls++; return $sformatf("k%0d", n); endfunction',
              "  function pair two(int n); calls++; return '{n, 8'(n)}; endfunction"]
    if where == "automatic":
        lines += ["  task automatic run();", *("  " + d for d in declared)]
    else:
        lines.append("  initial begin")
    lines.append("    some[-7] = 1; some[7] = 1;")
    expected = []
    for name, (_, setup, place, entries, calls, before, after) in PLACES.items():
        if setup:
            lines.append("    " + setup.replace("P", prefix))
        written, read = place.replace("P", counted), place.replace("P", prefix)
        entries = entries.replace("P", prefix)
        calls += counted != prefix
        lines += [f"    calls = 0; found = {fail.replace('L', written)};",
                  f'    $display("{name}: %0d, calls %0d, entries %0d", found, calls, {entries});',
                  f"    calls = 0; found = {good.replace('L', written)};",
                  f'    $display("{name}: %0d, calls %0d, entries %0d", found, calls, {entries});',
                  f'    $display("{name}: %0d", {check.replace("L", read)});']
        expected += [f"{name}: 0, calls {calls}, entries {before}",
                     f"{name}: 1, calls {calls}, entries {after}", f"{name}: 1"]
    if call.startswith("cast") and where == "static":
        # The source makes the queue longer.
        given, value = ("derived", "good") if call == "cast_class" else ("int", "2")
        lines += [f"    found = $cast(qq[$], longer());",
                  '    $display("longer: %0d, %0d entries, %0d %0d", found, qq.size(), '
                  f"{check.replace('L', 'qq[1]')}, {check.replace('L', 'qq[2]')});"]
        lines.insert(lines.index("  initial begin"),
                     f"  function {given} longer(); qq.push_back(zero); return {value}; "
                     "endfunction")
        lines.insert(lines.index("    some[-7] = 1; some[7] = 1;"), "    good = new;")
        expected.append("longer: 1, 3 entries, 1 0")
    if where == "automatic":
        lines += ["  endtask", "  initial run();"]
    else:
        lines.append("  end")
    return lines + ["endmodule"], expected


def header(name, call, where):
    lrm = "7.8.7 7.9.4 7.9.5 7.9.6 7.9.7"
    if call.startswith("cast"):
        lrm = "6.24.2 7.8.7" + (" 8.16" if call == "cast_class" else "")
    return ["/*", f":name: {name}",
            f":description: {call} with and without a result, into {WHERE[where][0]}",
            ":tags: containers", ":type: simulation", f":lrm: 1800-2023 {lrm}", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no", ":issue: 332",
            f":generator: gen_unwritten_target_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_unwritten_target_matrix.py; change the generator, not this "
            "file."]


def input_cases():
    # SYSTEM_TASKS 6.3. A failed conversion still selects every target.
    # A selector reading the file position must see the position before input.
    from target_matrix import design

    for where, (words, prefix, counted) in WHERE.items():
        name = PREFIX + "input_" + where
        fields = ["int a[int];", "int b[int];", "string line[int];", "byte raw[2];"]
        lines = []
        if where == "interface":
            lines += ["interface shelf;", *fields, "endinterface"]
        lines += ["module top;", "  int fd, calls, n, pos;",
                  "  function int at(int k); calls = calls * 10 + k + 1; return k; endfunction",
                  "  function int index_at(int k); pos = $ftell(fd); return at(k); endfunction"]
        if where.endswith("property"):
            static = "static " if where == "static_property" else ""
            lines += ["  class shelf;", *(f"    {static}{d}" for d in fields),
                      "  endclass", "  shelf first = new, o[1] = '{first};"]
        elif where == "interface":
            lines += ["  shelf bus();", "  virtual shelf v[1] = '{bus};"]
        elif where == "static":
            lines += fields
        if where == "automatic":
            lines += ["  task automatic run();", *("    " + d for d in fields)]
        else:
            lines.append("  initial begin")
        out = []
        def exercise(label, expression, result, targets, extra, values):
            trace = "".join(("1" if counted != prefix else "") + str(k + 1) for k in targets)
            lines.extend(["    calls = 0; pos = -1;", f"    n = {expression.replace('P', counted)};",
                          f'    $display("{label} %0d %0d {("%0d " * len(values)).strip()}", '
                          f'n, calls, {extra.replace("P", prefix)});'])
            out.append(" ".join(map(str, [label, result, trace, *values])))
        exercise("none", '$sscanf("bad", "%d", Pa[at(1)])', 0, [1], "Pa.num()", [0])
        exercise("partial", '$sscanf("7 bad", "%d %d", Pa[at(1)], Pb[at(2)])',
                 1, [1, 2], "Pa[1], Pb.num()", [7, 0])
        exercise("absent", '$value$plusargs("absent=%d", Pb[at(2)])',
                 0, [2], "Pb.num()", [0])
        exercise("present", '$value$plusargs("given=%d", Pb[at(2)])',
                 1, [2], "Pb[2]", [42])
        lines += ['    fd = $fopen("input.txt", "w"); $fwrite(fd, "8"); $fclose(fd);',
                  '    fd = $fopen("input.txt", "r");']
        exercise("read", '$fscanf(fd, "%d", Pa[index_at(1)])',
                 1, [1], "pos, Pa[1]", [0, 8])
        exercise("eof", '$fscanf(fd, "%d", Pb[index_at(4)])',
                 -1, [4], "pos, Pb.num()", [1, 1])
        exercise("empty", "$fgets(Pline[index_at(1)], fd)",
                 0, [1], "pos, Pline.num()", [1, 0])
        lines.append("    void'($rewind(fd));")
        exercise("line", "$fgets(Pline[index_at(1)], fd)",
                 1, [1], 'pos, Pline[1] == "8"', [0, 1])
        lines.append("    void'($rewind(fd));")
        exercise("byte", "$fread(Praw[index_at(1)], fd)", 1, [1], "pos, Praw[1]", [0, 56])
        lines.append("    $fclose(fd);")
        if where == "automatic":
            lines += ["  endtask", "  initial run();"]
        else:
            lines.append("  end")
        lines.append("endmodule")
        yield from design(name, f"Input to {words} before and after EOF",
                          "21.3.4 21.6 7.8.7", lines, out, args="+given=42")


def files():
    out = dict(input_cases())
    for call, where in itertools.product(CALLS, WHERE):
        name = f"{PREFIX}{call}_{where}"
        lines, expected = source(call, where)
        out[f"{name}.sv"] = "\n".join(header(name, call, where) + lines) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in OUT.glob(PREFIX + "*")}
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
