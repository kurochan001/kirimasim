#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Bins that read values of the run: arguments of a covergroup that are not
constant and constants of an object (1800-2023 19.3, 19.5, 8.19;
ASSERTION_COVERAGE_SPEC.md, "Bins that read values of the run"). The matrices
of tools/gen_coverage_bin_forms.py and gen_coverage_value_resolution.py have
the forms and the values; here are the rest of the rules.

Same: a design is written once with NAMES for some of its values. With the
names as arguments whose values the run gives, it must report what it reports
with the values in their place: the output, the rows of the coverage file and
the percentages. Runs: outputs, warnings and errors. Rejected: forms that need
constants, with the position of the diagnostic. Saved: SIR that the verifier
does not accept."""

import argparse
import json
import re
import subprocess
import tempfile
from pathlib import Path


def run(exe, work, *args, code=0):
    result = subprocess.run([exe, *args], cwd=work, capture_output=True, text=True, timeout=120)
    assert result.returncode == code, (args, result.returncode, result.stdout[-2000:],
                                       result.stderr[-2000:])
    return result


def rows(path):
    """The points of a coverage file without the places in the source."""
    doc = json.loads(path.read_text())
    order = {tuple(i["id"]): n for n, i in enumerate(doc["instances"])}
    points = [{k: v for k, v in row.items() if k not in ("instance", "source")} |
              {"instance": order[tuple(row["instance"])]} for row in doc["points"]]
    return [(i["type"], i["items"], i["percentage"]) for i in doc["instances"]], points


# Declarations, the body of the covergroup and, for each instance, the values
# of a and b, which are ints. Every design samples each value of x, the n-th
# n % 3 times, with y = x / 2 and en = x % 2.
SAME = {
    'one_and_many': ('', 'coverpoint x { bins one = {a}; bins many[] = {[a:b]}; bins two[2] = {[0:b]}; }',
                     [(2, 5), (0, 15), (9, 9)]),
    'empty': ('', 'coverpoint x { bins none[] = {[b:a]}; bins one = {a}; bins others = default; }',
              [(2, 5), (5, 2)]),
    'ignored': ('', 'coverpoint x { bins all[] = {[0:15]}; ignore_bins i = {a, [b:$]}; }', [(1, 6)]),
    'only_ignored': ('', 'coverpoint x { ignore_bins i = {[a:b]}; }', [(1, 6), (0, 15)]),
    'only_ignored_enum': ('', 'coverpoint e { ignore_bins i = {a}; }', [(1, 0), (2, 0), (3, 0)]),
    'enum_names': ('', 'coverpoint e { bins v[] = {[a:b]}; bins w[2] = {[a:$]}; }', [(0, 2), (1, 1)]),
    'auto_bin_max': ('', 'option.auto_bin_max = 3; coverpoint x { ignore_bins i = {a}; }', [(4, 0)]),
    'defaults': ('', 'coverpoint x { bins v = {[a:b]}; bins d = default; } '
                 'z: coverpoint x { bins v = {a}; bins d[] = default; } '
                 'w: coverpoint x { bins v = {b}; bins d[3] = default; }', [(3, 7), (0, 15)]),
    'size_of_defaults': ('', 'coverpoint x { bins v = {1}; bins d[a] = default; }', [(3, 0), (20, 0)]),
    'size_only': ('', 'coverpoint x { bins v[a] = {[0:15]}; }', [(1, 0), (5, 0), (100, 0)]),
    'guards': ('', 'coverpoint x { bins g = {a} iff (en); bins h = {[a:b]}; bins i[] = {b} iff (y > 1);'
               ' bins d = default iff (en); }', [(3, 7), (4, 12)]),
    # Entries that need no value of the run stand between those that do.
    'constants_between': ('localparam int CHOICE[3] = \'{1, 5, 11};',
                          'coverpoint x { bins s[] = CHOICE; bins e[] = {[0:15]} with (item % 5 == 0);'
                          ' bins r = {a}; bins f[3] = {[0:11]} with (item > 3); }', [(3, 0)]),
    'distribute_first': ('', 'type_option.distribute_first = 1; coverpoint x { '
                         'bins f[3] = {[0:11]} with (item > 5); bins r = {a}; }', [(3, 0)]),
    'transitions': ('', 'coverpoint x { bins v = {a}; bins t[] = (1, 2 => 3); bins u = (4 => 5 => 6);'
                    ' ignore_bins i = (1 => 3); bins d = default; bins s = default sequence; }',
                    [(3, 0), (9, 0)]),
    'transition_values': ('', 'coverpoint x { bins t[] = (a, [b:$] => 3, [0:a]); bins u = (a => b => a, 0'
                          ' => a), (b => [a:b]); bins v = {a}; bins d = default; bins s = default sequence; }',
                          [(3, 6), (0, 15), (9, 2)]),
    'transition_repetitions': ('', 'coverpoint y { bins t = (1 [*a] => 2 [*a:b]); bins g = (0 => 2 [->b:4]);'
                               ' bins n = (1 => 3 [=a]), (4 => 5); bins r[] = ([0:2] [*a + 1:b + 1]); }',
                               [(1, 2), (2, 3), (3, 4)]),
    'excluded_transitions': ('', 'coverpoint x { bins t[] = ([0:7] => [1:8]); bins u = (1 => 2 => 3), (a => b);'
                             ' ignore_bins i = (a => [a:b]), ([a:b] [*2]); bins w = (a => b); }',
                             [(1, 2), (6, 7), (2, 1)]),
    'transition_wildcards': ('', "coverpoint x { wildcard bins t = (4'b0?1? => 4'b01?0), (a => 4'b1???);"
                             " wildcard bins u[] = (a => 4'b01??); wildcard ignore_bins i = (4'b0??1 => b); }",
                             [(3, 6), (4, 5)]),
    'transitions_only': ('', 'coverpoint x { bins t[] = (a => [a:b]); } coverpoint e { bins c[] = (a => 1, 2);'
                         ' bins z = (1 => 2 => b); }', [(1, 0), (0, 2)]),
    'transition_guards': ('', 'coverpoint x { bins t = (a => b) iff (en); bins u = (a => b) iff (y > 1);'
                          ' bins v = {a} iff (en); bins w = (a, b => a, b) iff (x > 5); }', [(3, 4), (6, 7)]),
    'transition_crosses': ('', 'p: coverpoint x { bins v = {a}; bins t[] = (a => a, b); } q: coverpoint y {'
                           ' bins w = (a => b), (b [*2]); } cross p, q; cross p, en;', [(3, 4), (2, 3)]),
    'crosses': ('', 'p: coverpoint x { bins v[] = {[a:b]}; ignore_bins i = {a}; } q: coverpoint y {'
                ' bins lo = {[0:a]}; bins hi = {[a+1:7]}; } cross p, q; cross q, en;', [(3, 7), (2, 3)]),
    'cross_of_ignored': ('', 'cross p, q { bins lo = binsof(q.lo); } p: coverpoint y { bins v[] = {[0:3]}; }'
                         ' q: coverpoint x { bins lo = {[0:7]}; } r: coverpoint x { bins v = {[a:b]}; }',
                         [(3, 7)]),
    'expressions': ('', 'coverpoint x + a { bins v[] = {a + b, [a * 2:a * 2 + 1], a > 2 ? 4 : 5}; }',
                    [(3, 7), (2, 3)]),
    'options': ('', 'option.at_least = a; option.weight = b; coverpoint x { option.weight = a;'
                ' bins v[] = {[a:b]}; bins w = {0}; }', [(2, 7), (1, 3)]),
    'negative': ('', 'coverpoint s { bins v[] = {[a:b]}; bins w = {-1, a}; bins d = default; }',
                 [(-3, 2), (-8, 7)]),
    # Sets (19.5.1.2): q is a queue, f a fixed array and d a dynamic one.
    'sets': ('', 'coverpoint x { bins v[] = q; bins w[2] = f; bins o = d; ignore_bins i = {a}; bins z = default; }'
             ' other: coverpoint x { bins o = q; ignore_bins n = f; }',
             [(3, 0, (1, 5, 5, 3), (2, 4), (7, 3)), (3, 0, (9,), (2, 2), (0, 1, 2)), (9, 0, (1, 5, 5, 3), (2, 4), (7, 3))]),
    'sets_beside_constants': ('localparam int CHOICE[2] = \'{8, 9};', 'coverpoint x { bins c[] = CHOICE; bins q0[] = q;'
                              ' bins r = {[a:b]}; } coverpoint s { bins c[] = q; }',
                              [(3, 4, (1, 2), (0, 0), (0,))]),
    'parts_of_sets': ('', 'coverpoint x { bins s[] = q[1:2]; bins e[] = {q[0], f[1], [f[0]:q[$]]}; bins n[q.size()] ='
                      ' {[0:d.size()]}; } coverpoint y { bins t[] = (q[0] => f[0], f[1]); }',
                      [(0, 0, (1, 5, 6), (2, 4), (7, 3)), (0, 0, (3, 2, 1, 9), (7, 0), (1,))]),
    # `with` clauses (19.5.1.1, 19.5.1.2) over values of the run, or that read them.
    'with': ('', 'coverpoint x { bins v[] = {[a:b], a} with (item != 3); bins w = {[0:9]} with (item > a && item < b);'
             ' bins n[2] = {[a:b]} with (item % 2 == 1); ignore_bins i = {[0:15]} with (item == b);'
             ' bins none[] = {[a:b]} with (0); bins all[] = {[a:b]} with (1); bins d = default; }',
             [(1, 6), (3, 9), (6, 1)]),
    'with_of_the_point': ('', 'p: coverpoint s { bins v[] = p with (item < a - 5); bins w[a] = p with (item % 2 == 0);'
                          ' illegal_bins i = p with (item > b + 3); }', [(1, 6), (4, 9)]),
    'with_wildcards': ('', "coverpoint x { wildcard bins v[] = {4'b1?0?, 4'b0?1?} with (item > a);"
                       " wildcard bins w[2] = {4'b0???} with (item < b); }", [(2, 5), (9, 0)]),
    'with_of_enum': ('', 'coverpoint e { bins v[] = {[a:b]} with (item != GREEN); bins w[] = {[0:2]} with (item >= a); }',
                     [(0, 2), (1, 1), (2, 2)]),
    # x is false, as it is of a constant clause.
    'with_unknown': ("localparam logic [1:0] U = 2'b1x;", 'coverpoint x { bins v = {[0:a]} with (item[0] ? U[0] : 1);'
                     ' bins w[] = {[0:a]} with (item < 2 || U[0]); }', [(3, 0), (6, 0)]),
    'with_sets': ('', 'coverpoint x { bins v[] = {q[0], q[1], [0:d.size()]} with (item != f[0]);'
                  ' bins w = {[0:15]} with (item inside {q}); bins n[f[1]] = {[0:7]} with (item > q[$]); }',
                  [(0, 0, (1, 5, 6), (2, 4), (7, 3)), (0, 0, (3, 2, 1, 9), (7, 2), (1,))]),
    'with_function': ('function automatic bit near(int v, int to); for (int i = 0; i < 2; ++i) if (v == to + i) return 1;'
                      ' return 0; endfunction', 'coverpoint x { bins v[] = {[0:15]} with (near(item, a) || near(item, b));'
                      ' bins w = {[a:b]} with (near(item, 4)); }', [(1, 6), (4, 4)]),
    'with_shared_first': ('', 'type_option.distribute_first = 1; coverpoint x { bins v[a] = {[0:11]} with (item > 5);'
                          ' bins w[3] = {[a:b]} with (item != 4); bins c[3] = {[0:11]} with (item > 7);'
                          ' bins n[2] = {[0:7]} with (item < a); bins o[] = {[0:7]} with (item > a); }',
                          [(3, 9), (4, 8), (1, 1)]),
    'with_crosses': ('', 'p: coverpoint x { bins v[] = {[a:b]} with (item != 4); } q: coverpoint y {'
                     ' bins lo = {[0:7]} with (item < a); bins hi = {[a:7]}; } cross p, q;', [(3, 7), (2, 3)]),
    # Bins of crosses (19.6.1): over points whose bins read values of the run,
    # or with select expressions that do.
    'cross_binsof': ('', 'p: coverpoint x { bins v[] = {[a:b]}; bins w = {[0:a]}; bins t = (a => b); ignore_bins i = {b}; }'
                     ' q: coverpoint y { bins lo = {[0:a]}; bins hi[] = {[a+1:7]}; } c: cross p, q {'
                     ' bins m = binsof(p.v) && binsof(q) intersect {[a:$]}; bins t = binsof(p.t);'
                     ' ignore_bins n = binsof(p) intersect {a, 200} && !binsof(q.lo);'
                     ' illegal_bins l = binsof(p.w) && binsof(q.hi) intersect {7} iff (x > 14 && y < 5);'
                     ' bins z = !binsof(p.w) && binsof(q.lo) intersect {1} || binsof(p) intersect {[b:a]};'
                     ' bins none = binsof(p.i); bins all = c iff (en); }', [(3, 7), (2, 3), (6, 1)]),
    'cross_intersect': ('', 'p: coverpoint x { bins v[4] = {[0:15]}; bins t = (3 => 4); } q: coverpoint y; r: coverpoint s;'
                        ' c: cross p, q { bins m = binsof(p) intersect {a, [b:$]}; bins k = binsof(p) intersect {2} ||'
                        ' binsof(q) intersect {5}; bins o = binsof(p.v) intersect {[a:b]} && binsof(p.t) intersect {4};'
                        ' ignore_bins i = binsof(p.t) && binsof(q) intersect {a}; } d: cross r, q, p {'
                        ' bins m = binsof(r) intersect {[-2:a - 5]} && !binsof(p) intersect {b};'
                        ' option.cross_retain_auto_bins = 0; }', [(3, 7), (0, 15), (7, 2)]),
    'cross_with': ('function automatic bit near(int v, int w); return v - w < 2 && w - v < 2; endfunction',
                   'p: coverpoint x { bins v[] = {[a:b]}; bins w = {[8:15]}; } q: coverpoint y { bins e[4] = {[0:7]}; }'
                   ' c: cross p, q { bins m = c with (p + q < a + 4); bins k = c with (near(p, q));'
                   ' bins n = binsof(p.v) with (p > a) matches 2; bins l = c with (p > q) matches $;'
                   ' bins o = binsof(q) intersect {a} && (c with (q == a || p == b)); bins none = c with (a > 100);'
                   ' bins one = c with (1); ignore_bins i = (c with (p >= 2 * a)) with (q < 2) matches b - a; }',
                   [(3, 7), (2, 3), (5, 6)]),
    'cross_with_constant_points': ('', 'p: coverpoint x { bins v[5] = {[0:15]}; } q: coverpoint y { bins e[] = {[0:3]}; }'
                                   ' c: cross p, q { bins m = c with (p + q == a); bins k = c with (p < q); bins z = c;'
                                   ' bins y = binsof(p) intersect {a} && (c with (p == q)); bins none = c with (p < q && q == 0);'
                                   ' bins n = c with (p * q > b) matches a; bins x = (c with (q > 1)) with (p > a); }',
                                   [(3, 7), (2, 3)]),
    'cross_with_kinds': ("logic [1:0] l;", "p: coverpoint l { bins u = {2'bxx}; bins v[] = {[0:3]}; } q: coverpoint s"
                         " { bins v[4] = {[-8:7]}; } r: coverpoint e; c: cross p, q, r { bins m = c with (p === 2'bxx &&"
                         " q < a - 6); bins n = c with (p == a || q == b); bins o = c with (r == RED && q >>> 1 == -a);"
                         " bins g = c with (r inside {[a:b]} && p !== 2'bxx) matches b; }", [(1, 2), (2, 5)]),
    'cross_with_transitions': ('', 'p: coverpoint x { bins v = {a, 1}; bins t[] = (a => a, b); bins u = (1, 2 => 3), (5 => 6); }'
                               ' q: coverpoint y; c: cross p, q { bins m = c with (p == b); bins n = c with (p == q)'
                               ' matches $; bins l = c with (p == 6); }', [(3, 4), (2, 3)]),
    'cross_sets': ('', "p: coverpoint x { bins v[] = {[a:b]}; bins w = {[0:3]}; } q: coverpoint y { bins e[4] = {[0:7]}; }"
                   " c: cross p, q { bins m = '{'{a, 1}, '{b, a}, '{a, 1}, '{9, 9}}; bins n = '{'{0, 0}, '{1, 1}, '{a, b}}"
                   " matches 2; bins l = '{'{a, 2}, '{a, 3}, '{b, 0}} matches $; ignore_bins i = '{'{b, b}} matches a - a + 1; }",
                   [(3, 7), (2, 3), (4, 4)]),
    'cross_sets_of_constant_points': ('', "p: coverpoint x { bins v[4] = {[0:15]}; } q: coverpoint y;"
                                      " c: cross p, q { bins m = '{'{a, 1}, '{b, a}}; bins n = '{'{4, 0}, '{5, 0}}"
                                      " matches 2; bins none = '{'{a, 1}} matches b; }", [(3, 7), (2, 3)]),
    'cross_weights': ('', "type_option.weight = 3; p: coverpoint x { type_option.weight = 2; bins v[] = {[a:b]}; bins t = (a => b); }"
                      " q: coverpoint y { type_option.weight = 0; bins e[] = {[0:3]}; }"
                      " c: cross p, q { type_option.weight = 5; bins m = c with (p + q > a); ignore_bins i = c with (p == q); }",
                      [(1, 5), (2, 3)]),
    'cross_of_excluded': ('', 'p: coverpoint x { bins v[] = {[0:b]}; bins t = (a => b); ignore_bins s = (b => a);'
                          ' illegal_bins i = {a + 9} iff (x > 14 && y < 5); illegal_bins u = (a => a) iff (x > 14 && y < 5); }'
                          ' q: coverpoint y { bins e[2] = {[0:7]}; } c: cross p, q { bins m = binsof(p) intersect {a};'
                          ' bins n = c with (p > q); } d: cross p, q;', [(1, 5), (2, 3)]),
    'cross_retained': ('', 'p: coverpoint x { bins v[] = {[a:b]}; } q: coverpoint y { bins lo = {[0:a]}; }'
                       ' c: cross p, q { bins m = binsof(p) intersect {a}; option.cross_retain_auto_bins = 0; }'
                       ' d: cross p, q { ignore_bins m = binsof(p) intersect {a}; } f: cross p, en { bins e = f with (p > a); }',
                       [(3, 7), (2, 3)]),
    'overlap_not_asked': ('', 'coverpoint x { bins v = {[a:b]}; bins w = {[a:b]}; }', [(1, 3)]),
}

HEAD = """module top;
  bit [3:0] x; bit [2:0] y; bit en; bit signed [3:0] s;
  enum bit [1:0] {RED, GREEN, BLUE} e;
"""
SAMPLES = """    for (int i = 0; i < 16; ++i) begin
      x = 4'(i); y = 3'(i / 2); en = i[0]; s = 4'(i - 8); $cast(e, i % 3);
      repeat (i % 3) begin @SAMPLE@ end
    end
"""


ARRAYS = {"q": "int q[$]", "f": "bit [5:0] f[2]", "d": "logic [5:0] d[]"}


def same_design(declarations, body, instances, passed):
    lines = [HEAD + "  " + declarations]
    arrays = [v[2:] for v in instances]  # of q, f and d, if the design has them
    formals = ", ".join(["int a", "int b", *(ARRAYS.values() if arrays[0] else [])])
    if passed == "arguments":
        lines.append(f"  covergroup cg0({formals}); option.per_instance = 1; {body} endgroup")
        lines.append("  " + formals.replace(", ", "; ") + ";")
    else:
        for n, values in enumerate(instances):
            for name, array in zip("qfd", arrays[n]):
                declared = ARRAYS[name].replace(name, f"{name}{n}", 1)
                lines.append(f"  localparam {declared} = '{{{', '.join(map(str, array))}}};")
            text = re.sub(r"\b([ab])\b", lambda m: f"({values['ab'.index(m[1])]})", body)
            text = re.sub(r"\b([qfd])\b(?! =|\[?\] =)", rf"\g<1>{n}", text) if arrays[n] else text
            lines.append(f"  covergroup cg{n}; option.per_instance = 1; {text} endgroup")
    kind = (lambda n: "cg0") if passed == "arguments" else (lambda n: f"cg{n}")
    lines += [f"  {kind(n)} c{n};" for n in range(len(instances))]
    lines.append("  initial begin")
    for n, (a, b, *_) in enumerate(instances):
        if passed != "arguments":
            lines.append(f"    c{n} = new;")
            continue
        values = [f"{name} = '{{{', '.join(map(str, array))}}};" for name, array in zip("qfd", arrays[n])]
        lines.append(f"    a = {a}; b = {b}; {' '.join(values)} c{n} = new(a, b{', q, f, d' * bool(values)});")
    lines.append(SAMPLES.replace("@SAMPLE@", " ".join(f"c{n}.sample();" for n in range(len(instances)))))
    lines += [f'    $display("%0.4f", c{n}.get_inst_coverage());' for n in range(len(instances))]
    lines += ["  end", "endmodule", ""]
    return "\n".join(lines)


def check_same(exe, work, name, case):
    declarations, body, instances = case
    seen = {}
    for passed in ("constants", "arguments"):
        source = work / f"{name}_{passed}.sv"
        source.write_text(same_design(declarations, body, instances, passed))
        saved = work / f"{name}_{passed}.sir"
        saved.write_text(run(exe, work, "--dump-sir=1", source.name).stdout)
        found = []
        for args in (["--tier=vm", source.name], ["--tier=native", source.name],
                     ["--load-sir=" + saved.name]):
            result = run(exe, work, f"--coverage={name}.json", *args)
            # A range of constants whose ends are reversed has a warning.
            assert "warning" not in result.stderr.replace("warning: reversed range", ""), \
                (name, passed, result.stderr)
            types, points = rows(work / f"{name}.json")
            found.append((result.stdout, [t[1:] for t in types], points))
        assert found[0] == found[1] == found[2], (name, passed)
        seen[passed] = found[0]
    assert len(seen["constants"][1]) == len(instances) and seen["constants"][2], name
    assert seen["constants"] == seen["arguments"], (name, [
        (p, q) for p, q in zip(seen["constants"][2], seen["arguments"][2]) if p != q][:3], [
        s[:2] for s in seen.values()])


SIZE = "error: the size of an array of coverage bins is not a positive number (19.5.1)"
# A design of `module top`, the exit code, the output and the diagnostics. @ in
# the design stands before the column of a warning, but for that of an event.
MARK = r"@(?!\()"
RUNS = {
    # Each construction evaluates each actual once and in its order.
    'evaluated_once': ("""
  int calls;
  function int next(string which); $display("%s %0d", which, calls); return ++calls; endfunction
  covergroup cg(int p, int q, int r);
    coverpoint x { bins v[] = {[p:r]}; bins w = {q}; }
    coverpoint x + q;
  endgroup
  cg c;
  initial begin
    repeat (2) c = new(next("p"), next("q"), next("r"));
    x = 4; c.sample();
    $display("%0.2f", c.x.get_inst_coverage());
  end""", 0, "p 0\nq 1\nr 2\np 3\nq 4\nr 5\n25.00\n", []),
    # The values are those of the construction.
    'kept': ("""
  int k = 3;
  covergroup cg(int p); coverpoint x { bins v = {p}; } endgroup
  cg c;
  initial begin
    c = new(k); k = 5;
    x = 5; c.sample(); $display("%0d", c.get_inst_coverage());
    x = 3; c.sample(); $display("%0d", c.get_inst_coverage());
  end""", 0, "0\n100\n", []),
    # An array of handles, each instance with bins of its own; the coverage of
    # the type has the bins of all by their names (19.11.3).
    'array': ("""
  covergroup cg(int p); type_option.merge_instances = 1;
    option.get_inst_coverage = 1; coverpoint x { bins v[] = {[0:p]}; } endgroup
  cg c[4];
  initial begin
    foreach (c[i]) c[i] = new(i);
    x = 0; c[3].sample();
    x = 1; c[1].sample();
    foreach (c[i]) $display("%0.2f", c[i].get_inst_coverage());
    $display("%0.2f", cg::get_coverage());
  end""", 0, "0.00\n50.00\n0.00\n25.00\n50.00\n", []),
    'object_constants': ("""
  class fifo;
    const int depth;
    const bit [3:0] low;
    int level;
    covergroup cg; coverpoint level { bins empty = {0}; bins some[] = {[1:depth - 1]};
      bins full = {depth}; illegal_bins over = {[depth + 1:$]}; ignore_bins l = {low}; } endgroup
    function new(int d, int l); depth = d; low = 4'(l); cg = new; endfunction
    function void put(); level++; cg.sample(); endfunction
  endclass
  fifo f, g;
  initial begin
    f = new(4, 1); g = new(2, 0);
    repeat (2) begin f.put(); g.put(); end
    $display("%0.2f %0.2f", f.cg.get_inst_coverage(), g.cg.get_inst_coverage());
    g.put();
    $display("not reached");
  end""", 2, "25.00 100.00\n", ["error: illegal coverage bin 'over' matched"]),
    'inherited': ("""
  class base;
    const int n; bit [3:0] v;
    covergroup cg; coverpoint v { bins b[] = {[0:n]}; } endgroup
    function new(int k); n = k; cg = new; endfunction
  endclass
  class derived extends base;
    covergroup extends cg; w: coverpoint v { bins d[] = {[n:$]}; } endgroup
    function new(int k); super.new(k); cg = new; endfunction
  endclass
  derived d;
  int k = 13;
  initial begin
    d = new(k); d.v = 2; d.cg.sample();
    $display("%0.2f %0.2f", d.cg.v.get_inst_coverage(), d.cg.w.get_inst_coverage());
  end""", 0, "7.14 0.00\n", []),
    # A cross of the base keeps the point that the derived covergroup overrides,
    # without its errors (19.4.1).
    'overridden': ("""
  class base;
    const int n; bit [3:0] v; bit w;
    covergroup cg; a: coverpoint v { bins b[] = {[0:n]}; illegal_bins z = {n}; illegal_bins d = default;
      illegal_bins t = (n => 9); }
      b: coverpoint w; c: cross a, b; endgroup
    function new(int k); n = k; cg = new; endfunction
  endclass
  class derived extends base;
    covergroup extends cg; a: coverpoint v { bins e = {[n:$]}; } endgroup
    function new(int k); super.new(k); cg = new; endfunction
  endclass
  derived d;
  int k = 4;
  initial begin
    d = new(k); d.v = 4; d.cg.sample(); d.v = 9; d.cg.sample(); d.v = 1; d.cg.sample();
    $display("%0.2f %0.2f", d.cg.a.get_inst_coverage(), d.cg.c.get_inst_coverage());
  end""", 0, "100.00 12.50\n", []),
    'overridden_clause': ("""
  class base;
    const int n; bit [3:0] v; bit w;
    covergroup cg; a: coverpoint v { bins b[] = {[0:n]}; }
      b: coverpoint w; c: cross a, b { bins m = c with (a > n - 2) iff (w); bins k = binsof(a) intersect {[0:n - 3]}; }
      d: cross b, a { bins m = binsof(a) with (a == b); } endgroup
    function new(int k); n = k; cg = new; endfunction
  endclass
  class derived extends base;
    covergroup extends cg; a: coverpoint v { bins e = {[n:$]}; } endgroup
    function new(int k); super.new(k); cg = new; endfunction
  endclass
  derived d;
  int k = 4;
  initial begin
    d = new(k); d.v = 4; d.w = 1; d.cg.sample(); d.v = 1; d.cg.sample();
    $display("%0.2f %0.2f %0.2f", d.cg.a.get_inst_coverage(), d.cg.c.get_inst_coverage(), d.cg.d.get_inst_coverage());
  end""", 0, "100.00 50.00 22.22\n", []),
    # The construction has the elements of its time; an array of another object
    # or a later change makes no difference.
    'arrays': ("""
  int calls;
  function int next(int n); ++calls; return n; endfunction
  covergroup cg(int q[$], int f[2]); coverpoint x { bins v[] = q; bins w = f; } endgroup
  cg c, d;
  int q[$] = '{1, 2};
  initial begin
    c = new(q, '{next(4), next(5)}); q.push_back(3); d = new(q, '{4, 5}); q = {};
    x = 5; c.sample(); d.sample();
    $display("%0d %0.2f %0.2f", calls, c.get_inst_coverage(), d.get_inst_coverage());
    c = new({}, '{0, 0}); x = 0; c.sample(); $display("%0.2f", c.get_inst_coverage());
  end""", 0, "2 33.33 25.00\n100.00\n", []),
    # Constructions of one place whose arrays are not the same.
    'arrays_of_one_place': ("""
  covergroup cg(int q[$], int r[$], logic [3:0] p[]);
    coverpoint x { bins v = q; bins w = r; wildcard bins u = p; }
  endgroup
  cg c;
  task automatic one(int q[$], int r[$], logic [3:0] p[], bit [3:0] value);
    c = new(q, r, p); x = value; c.sample(); $write(" %0.2f", c.get_inst_coverage());
  endtask
  initial begin
    one('{1, 2}, {}, '{7}, 2); one('{1}, '{2}, '{7}, 2); one('{1}, '{3}, '{7}, 2); one('{1, 3}, {}, '{7}, 2);
    $display;
    one('{1}, '{1}, '{4'b1000}, 8); one('{1}, '{1}, '{4'b1010}, 8); one('{1}, '{1}, '{4'b10x0}, 8);
    one('{1}, '{1}, '{4'b10z0}, 10);
    $display;
  end""", 0, " 50.00 33.33 0.00 0.00\n 33.33 0.00 33.33 33.33\n", []),
    # Two arrays that hold the same values together, divided in two ways.
    'arrays_divided': ("""
  covergroup cg(int q[$], int r[$]);
    coverpoint x { bins v = q; bins w = r; }
  endgroup
  cg c, d;
  initial begin
    c = new('{1, 2}, '{3}); d = new('{1}, '{2, 3});
    x = 2; c.sample(); d.sample();
    x = 3; c.sample(); d.sample();
    $display("%0.2f %0.2f", c.get_inst_coverage(), d.get_inst_coverage());
  end""", 0, "100.00 50.00\n", []),
    # The formals have their own types: an array of a bound loses elements, and
    # a dynamic array takes a queue.
    'arrays_of_other_types': ("""
  covergroup cg(int q[$:1], int d[], byte n); coverpoint x { bins v[] = q; bins w[] = d; bins u = {n}; } endgroup
  cg c;
  int q[$] = '{3, 4, 5}, big = 259;
  initial begin
    c = new(@q, q, big);
    foreach (q[i]) begin x = q[i]; c.sample(); end
    $display("%0d %0d", c.get_inst_coverage(), $size(q));
  end""", 0, "100 3\n", ["warning: queue operation exceeds its declared bound"]),
    'array_of_an_object': ("""
  class choice;
    const int values[$];
    covergroup cg; coverpoint x { bins v[] = values; } endgroup
    function new(int n);
      int q[$];
      for (int i = 0; i < n; ++i) q.push_back(i * 2);
      values = q; cg = new;
    endfunction
  endclass
  choice a, b;
  int k = 2;
  initial begin
    a = new(k); b = new(k + 2); x = 2; a.cg.sample(); b.cg.sample();
    $display("%0.2f %0.2f", a.cg.get_inst_coverage(), b.cg.get_inst_coverage());
  end""", 0, "50.00 25.00\n", []),
    # An array that no bin reads: the instance has nothing of it.
    'array_not_read': ("""
  covergroup cg(int f[2], int p); coverpoint x { bins v = {p}; } endgroup
  covergroup constant(int f[2], int p); coverpoint x { bins v = {p}; } endgroup
  cg c; constant k = new('{1, 2}, 3);
  int f[2], p = 3;
  initial begin
    c = new(f, p); x = 3; c.sample(); k.sample();
    $display("%0d %0d", c.get_inst_coverage(), k.get_inst_coverage());
  end""", 0, "100 100\n", []),
    # A clause that calls a method of the object, which reads its constants.
    'with_method': ("""
  class limits;
    const int top;
    covergroup cg;
      coverpoint x { bins v[] = {[0:15]} with (below(item));
        bins w = {[0:15]} with (item > top || item == $bits(top)); }
    endgroup
    function new(int n); top = n; cg = new; endfunction
    function bit below(int v); return v < top; endfunction
  endclass
  limits a, b;
  initial begin
    a = new(3); b = new(1); x = 0; a.cg.sample(); b.cg.sample(); x = 5; a.cg.sample();
    $display("%0.2f %0.2f", a.cg.get_inst_coverage(), b.cg.get_inst_coverage());
  end""", 0, "50.00 50.00\n", []),
    # The clause is asked about the values that take part; the construction
    # warns of the others.
    'with_warnings_once': ("""
  covergroup cg(int p, logic [3:0] u);
    coverpoint x { bins v[] = {@p, 2, @[14:p], 2, @u} with (item % 2 == 0); }
  endgroup
  cg c[2];
  logic [3:0] some = 4'b1x00;
  initial begin
    foreach (c[i]) c[i] = new(20 + i, some);
    x = 2; c[0].sample();
    $display("%0.2f", c[0].get_inst_coverage());
  end""", 0, "50.00\n", [
        "warning: a coverage bin value that the coverpoint type does not hold takes no part (19.5.7)",
        "warning: only the values of a coverage bin range that the coverpoint type holds take part "
        "(19.5.7)",
        "warning: a coverage bin value with x or z bits that its expression computes, without writing "
        "them, takes no part (19.5.7)"]),
    'with_many': ("""
  int k = 65535, z;
  covergroup cg(int p); coverpoint z { bins v[] = {[0:p]} with (item % 65535 == 0); } endgroup
  cg c;
  initial begin
    c = new(k); z = 65535; c.sample(); $display("%0d", c.get_inst_coverage()); c = new(k + 1); $display("not reached");
  end""", 2, "50\n", ["error: a with clause over more than 65536 values"]),
    'warnings_once': ("""
  covergroup cg(int p, logic [3:0] u);
    coverpoint x { bins v = {@p, 1}; bins r[] = {@[0:p]}; bins z = {@u, 2}; bins q = {@[u:3], 3}; }
  endgroup
  cg c[3];
  logic [3:0] some = 4'b1x00;
  initial begin
    foreach (c[i]) c[i] = new(20 + i, some);
    x = 2; c[0].sample();
    $display("%0.2f", c[0].get_inst_coverage());
  end""", 0, "10.53\n", [
        "warning: a coverage bin value that the coverpoint type does not hold takes no part (19.5.7)",
        "warning: only the values of a coverage bin range that the coverpoint type holds take part "
        "(19.5.7)",
        "warning: a coverage bin value with x or z bits that its expression computes, without writing "
        "them, takes no part (19.5.7)",
        "warning: only the values of a coverage bin range that the coverpoint type holds take part "
        "(19.5.7)"]),
    # In a wildcard bin the x bits of a value stand for any bit (19.5.4).
    'wildcard': ("""
  logic [5:0] wide = 6'b01x011;
  covergroup cg(logic [3:0] u, logic [5:0] v);
    coverpoint x { wildcard bins w[] = {u}; wildcard bins o = {@v}; }
  endgroup
  cg c;
  initial begin
    c = new(4'b1x0x, wide);
    x = 4'b1100; c.sample();
    $display("%0.2f", c.get_inst_coverage());
  end""", 0, "25.00\n", ["warning: wildcard bin values outside the coverpoint type"]),
    'overlap': ("""
  covergroup cg(int p);
    option.detect_overlap = 1; coverpoint @x { bins v = {[0:p]}; bins w[] = {2, 9}; }
  endgroup
  cg c, d;
  int k = 1;
  initial begin c = new(k); d = new(k + 1); d = new(k + 8); $display("done"); end""",
                0, "done\n", ["warning: coverpoint 'x' has overlapping bins (detect_overlap): "
                              "'v' and 'w[0]'"]),
    'illegal': ("""
  covergroup cg(int p);
    coverpoint x { bins v[] = {[0:15]}; illegal_bins z = {[p:$]} iff (en); illegal_bins d = default; }
  endgroup
  cg c;
  int k = 8;
  initial begin
    c = new(k); x = 9; c.sample(); $display("guarded");
    x = 7; en = 1; c.sample(); $display("below");
    x = 8; c.sample(); $display("not reached");
  end""", 2, "guarded\nbelow\n", ["error: illegal coverage bin 'z' matched"]),
    'illegal_transition': ("""
  covergroup cg(int p);
    coverpoint x { bins v[] = {[0:15]}; illegal_bins t = (p => [p + 1:$]) iff (en); }
  endgroup
  cg c;
  int k = 8;
  initial begin
    c = new(k); x = 8; c.sample(); x = 9; c.sample(); $display("guarded");
    en = 1; x = 7; c.sample(); x = 8; c.sample(); $display("the first item");
    x = 10; c.sample(); $display("not reached");
  end""", 2, "guarded\nthe first item\n", ["error: illegal coverage bin 't' matched"]),
    # The only value of the run in the covergroup is that of a repetition.
    'repetition_of_an_object': ("""
  class burst;
    const int beats;
    covergroup cg; coverpoint x { bins t = (1 [*beats] => 2); } endgroup
    function automatic int twice(int n); return 2 * n; endfunction
    covergroup two; coverpoint x { bins t = (1 [*1:twice(beats)] => 2); } endgroup
    function new(int n); beats = n; cg = new; two = new; endfunction
  endclass
  burst b, c;
  int k = 2, seen[4] = '{0, 1, 1, 2};
  initial begin
    b = new(k); c = new(k + 1);
    foreach (seen[i]) begin x = seen[i]; b.cg.sample(); c.cg.sample(); c.two.sample(); end
    $display("%0d %0d %0d", b.cg.get_inst_coverage(), c.cg.get_inst_coverage(), c.two.get_inst_coverage());
  end""", 0, "100 0 100\n", []),
    'transition_warnings': ("""
  covergroup cg(int p);
    coverpoint x { bins t = (1, @p => @[2:p]), (@p => 1); bins u[] = (@p => 1); }
  endgroup
  cg c;
  int k = 20;
  initial begin
    repeat (2) c = new(k);
    x = 1; c.sample(); x = 15; c.sample();
    $display("%0d", c.get_inst_coverage());
  end""", 0, "100\n", [
        "warning: a coverage bin value that the coverpoint type does not hold takes no part (19.5.7)",
        "warning: only the values of a coverage bin range that the coverpoint type holds take part "
        "(19.5.7)",
        "warning: a coverage bin value that the coverpoint type does not hold takes no part (19.5.7)",
        "warning: a coverage bin value that the coverpoint type does not hold takes no part (19.5.7)"]),
    'transitions_many': ("""
  int k = 4;
  covergroup cg(int p); coverpoint x { bins t[] = ([0:15] [*p]); } endgroup
  cg c;
  initial begin
    c = new(k); $display("held"); c = new(k + 1); $display("not reached");
  end""", 2, "held\n", ["error: an array of more than 65536 coverage bins"]),
    'transition_length_0': ("""
  int k = 2;
  covergroup cg(int p); coverpoint x { bins t = (3 [*p]); } endgroup
  cg c;
  initial begin
    c = new(k); $display("held"); c = new(k - 1); $display("not reached");
  end""", 2, "held\n", ["error: a coverage transition of length 0 (19.5.2)"]),
    'transition_states': ("""
  bit [31:0] z; int k = 5;
  covergroup cg(int p); coverpoint z {
    wildcard bins t = (32'b?0 => p); ignore_bins i = (p => p); } endgroup
  cg c;
  initial begin c = new(k); $display("not reached"); end""", 2, "", [
      "error: a transition bin whose exclusions take more than 1048576 states to check, or that reads "
      "wildcard values of a coverpoint wider than 16 bits"]),
    'illegal_default': ("""
  covergroup cg(int p); coverpoint x { bins v = {[0:p]}; illegal_bins d = default; } endgroup
  cg c;
  int k = 8;
  initial begin c = new(k); x = 8; c.sample(); $display("held"); x = 9; c.sample(); end""", 2, "held\n", ["error: illegal coverage bin 'd' matched"]),
}
for case, value in (('zero', '0'), ('negative', '-4'), ('unknown', "'x")):
    RUNS['size_' + case] = (f"""
  integer k = {value};
  covergroup cg(integer p); coverpoint x {{ bins v[p] = {{[0:3]}}; }} endgroup
  cg c;
  initial begin $display("start"); c = new(k); $display("not reached"); end""", 2, "start\n", [SIZE])
for case, low, high in (('zero', '0', '3'), ('negative', '-1', '3'), ('reversed', '3', '2'),
                        ('large', '1', '65537'), ('unknown', "'x", '3')):
    RUNS['repetition_' + case] = (f"""
  integer k = {low}, l = {high};
  covergroup cg(integer p, integer q); coverpoint x {{ bins t = (0 => 1 [*p:q]); }} endgroup
  cg c;
  initial begin $display("start"); c = new(k, l); $display("not reached"); end""", 2, "start\n", [
        "error: a repetition of a coverage transition is not 1 to 65536 or is reversed (19.5.2)"])
RUNS |= {
    'size_of_defaults': ("""
  int k = 0;
  covergroup cg(int p); coverpoint x { bins v = {1}; bins d[p] = default; } endgroup
  cg c;
  initial begin c = new(k); $display("not reached"); end""", 2, "", [SIZE]),
    # More bins than values: each value has one (19.5.1).
    'size_large': ("""
  longint k = 64'h1_0000_0000;
  covergroup cg(longint p); coverpoint x { bins v[p] = {[0:3]}; } endgroup
  cg c;
  initial begin c = new(k); x = 1; c.sample(); $display("%0d", c.get_inst_coverage()); end""",
                   0, "25\n", []),
    'size_of_more_than_64_bits': ("""
  int k = 1;
  covergroup cg(int p); coverpoint x { bins v[{p, 64'd0}] = {[0:3]}; } endgroup
  cg c;
  initial begin c = new(k); x = 1; c.sample(); $display("%0d", c.get_inst_coverage()); end""",
                                  0, "25\n", []),
    'many': ("""
  int k = 65535, z;
  covergroup cg(int p); coverpoint z { bins v[] = {[0:p]}; } endgroup
  cg c;
  initial begin
    c = new(k); $display("held"); c = new(k + 1); $display("not reached");
  end""", 2, "held\n", ["error: an array of more than 65536 coverage bins"]),
    # The clauses and set expressions of crosses read constants of an object
    # and call its methods.
    # Only the cross reads the object, and the kernel watches the event.
    'object_cross_event': ("""
  bit clk;
  class pair;
    const int n;
    covergroup cg @(posedge clk); a: coverpoint x; b: coverpoint en;
      c: cross a, b { bins low = binsof(a) intersect {[0:n]}; ignore_bins rest = !binsof(a) intersect {[0:n]}; }
    endgroup
    function new(int k); n = k; cg = new; endfunction
  endclass
  pair p, q;
  int k = 2;
  initial begin
    p = new(k); q = new(7); x = 5; en = 1; #1 clk = 1; #1;
    $display("%0.2f %0.2f", p.cg.c.get_inst_coverage(), q.cg.c.get_inst_coverage());
    clk = 0; x = 1; #1 clk = 1; #1;
    $display("%0.2f %0.2f", p.cg.c.get_inst_coverage(), q.cg.c.get_inst_coverage());
  end""", 0, "0.00 100.00\n100.00 100.00\n", []),
    'object_crosses': ("""
  class box;
    const int k; const int q[$]; const bit [5:0] z[$];
    bit [3:0] u; bit [1:0] w;
    covergroup cg; p: coverpoint u { bins v[] = {[0:k]}; } r: coverpoint w;
      c: cross p, r { bins m = c with (p > q.size()); bins n = binsof(r) intersect {q[0]} && (c with (below(p)));
        bins s = '{'{q[1], q[0]}, '{k, 3}}; bins t = CrossQueueType'(z); } endgroup
    function bit below(int v); return v < k; endfunction
    function new(int n, int a[$]); k = n; q = a; z = '{6'b0010_01, 6'b0000_11}; cg = new; endfunction
  endclass
  box b, d;
  initial begin
    b = new(3, '{1, 2}); d = new(1, '{0});
    for (int i = 0; i < 8; ++i) begin
      b.u = 4'(i); b.w = 2'(i); d.u = 4'(i); d.w = 2'(i / 2); b.cg.sample(); d.cg.sample();
    end
    $display("%0.3f %0.3f", b.cg.c.get_inst_coverage(), d.cg.c.get_inst_coverage());
  end""", 0, "41.667 37.500\n", []),
    'cross_matches': ("""
  int k = 1;
  covergroup cg(int p); a: coverpoint x; b: coverpoint en;
    c: cross a, b { bins v = c with (a > p) matches p; } endgroup
  cg c;
  initial begin c = new(k); $display("held"); c = new(k - 1); $display("not reached"); end""", 2, "held\n",
                      ["error: a matches count is not a positive number (19.6.1.2)"]),
    'cross_matches_unknown': ("""
  int k = -1; logic [1:0] u = 2'b01;
  covergroup cg(int p, logic [1:0] n); a: coverpoint x; b: coverpoint en;
    c: cross a, b { bins v = c with (a > p); bins w = '{'{1, 1}} matches n; } endgroup
  cg c;
  initial begin c = new(k, u); $display("held"); u[1] = 1'bx; c = new(k, u); end""", 2, "held\n",
                              ["error: a matches count is not a positive number (19.6.1.2)"]),
    'inner_cross_matches': ("""
  int k = 1;
  covergroup cg(int p); a: coverpoint x; b: coverpoint en;
    c: cross a, b { bins v = (c with (a > 1) matches p) with (b); } endgroup
  cg c;
  initial begin c = new(k); $display("held"); c = new(k - 1); $display("not reached"); end""", 2, "held\n",
                            ["error: a matches count is not a positive number (19.6.1.2)"]),
    'cross_bin_tuples': ("""
  int k = 1023; int z;
  covergroup cg(int p); a: coverpoint z { bins v[] = {[0:p]}; } b: coverpoint z { bins v[] = {[0:1023]}; }
    c: cross a, b { bins v = binsof(a) intersect {p}; } endgroup
  cg c;
  initial begin c = new(k); $display("held"); c = new(k + 1); $display("not reached"); end""", 2, "held\n",
                         ["error: a cross with bins of its own over more than 1048576 bin tuples"]),
    'cross_bin_tuples_of_a_clause': ("""
  int k = 1024; int z;
  covergroup cg(int p); a: coverpoint z { bins v[] = {[0:p]}; } b: coverpoint z { bins v[] = {[0:1023]}; }
    c: cross a, b { bins v = binsof(a) intersect {p} with (b < p); } endgroup
  cg c;
  initial begin c = new(k); $display("not reached"); end""", 2, "",
                                     ["error: a cross with bins of its own over more than 1048576 bin tuples"]),
    'cross_values': ("""
  int k = 1048575; int z;
  covergroup cg(int p); a: coverpoint z { bins v = {[0:p]}; } b: coverpoint en;
    c: cross a, b { bins v = binsof(b) intersect {0}; bins w = binsof(b) intersect {1} with (a == 7 || p < 0); } endgroup
  cg c;
  initial begin
    c = new(k); z = 5; en = 1; c.sample(); $display("%0.2f", c.c.get_inst_coverage());
    c = new(k + 1); $display("not reached");
  end""", 2, "50.00\n", ["error: a with clause over more than 1048576 values"]),
    'cross_value_tuples': ("""
  int k = 1023; int z;
  covergroup cg(int p); a: coverpoint z { bins v = {[0:p]}; } b: coverpoint z { bins v = {[0:1023]}; }
    c: cross a, b { bins v = c with (a < 0 && b < 0); } endgroup
  cg c;
  initial begin c = new(k); $display("held"); c = new(k + 1); $display("not reached"); end""", 2, "held\n",
                           ["error: with clauses of a cross over more than 1048576 value tuples"]),
    'cross_set_elements': ("""
  bit [4:0] q[$];
  covergroup cg(bit [4:0] q[$]); a: coverpoint x; b: coverpoint en; c: cross a, b { bins v = CrossQueueType'(q); } endgroup
  cg c;
  initial begin
    q = '{5'd7}; repeat (20) q = {q, q}; q[9] = 5'd6; c = new(q); x = 3; en = 1; c.sample();
    $display("%0.3f", c.c.get_inst_coverage()); q.push_back(5'd5); c = new(q); $display("not reached");
  end""", 2, "3.226\n", ["error: a cross bin set expression of more than 1048576 tuples"]),
    'large_cross': ("""
  int k = 65535, z;
  covergroup cg(int p);
    a: coverpoint z { bins v[] = {[0:p]}; } b: coverpoint z { bins v[] = {[0:p]}; } cross a, b;
  endgroup
  cg c;
  initial begin c = new(k); $display("not reached"); end""", 2, "",
                    ["error: a covergroup of more than 4294967295 bins"]),
}


def check_run(exe, work, name, case):
    body, code, output, messages = case
    source = work / f"{name}.sv"
    text = f"module top;\n  bit [3:0] x; bit en;{body}\nendmodule\n"
    places = []
    for number, line in enumerate(text.splitlines(), 1):
        while mark := re.search(MARK, line):
            places.append(f"{number}:{mark.start() + 1}: ")
            line = line[:mark.start()] + line[mark.end():]
    source.write_text(re.sub(MARK, "", text))
    saved = work / f"{name}.sir"
    saved.write_text(run(exe, work, "--dump-sir=1", source.name).stdout)
    for args in (["--tier=vm", source.name], ["--tier=native", source.name],
                 ["--load-sir=" + saved.name]):
        result = run(exe, work, f"--coverage={name}.json", *args, code=code)
        assert result.stdout == output, (name, args, result.stdout, result.stderr)
        if not code:
            # Each instance has a number of its own, also when one statement
            # constructs instances with different bins.
            instances = json.loads((work / f"{name}.json").read_text())["instances"]
            assert len({tuple(i["id"]) for i in instances}) == len(instances) > 0, (name, instances)
        lines = [s for s in result.stderr.splitlines() if "warning: " in s or "error: " in s]
        if code:
            assert len(lines) == 1 and messages[0] in lines[0], (name, lines)
            assert re.match(rf"{name}\.sv:\d+: error: ", lines[0]), (name, lines)
            continue
        # The order is that of the declarations of a point.
        assert lines == [f"{name}.sv:{p}{m}" for p, m in zip(places, messages)] and \
            len(places) == len(messages), (name, lines, places)


# The bins of a coverpoint of `x`, the marker @ before the diagnostic, and
# what is unsupported.
NEEDS = "a covergroup argument that its bins or options read without a constant actual"
REJECTED = [
    ("real", "bins v = {@p};", "a bin of a real coverpoint that reads values of the run"),
    ("bit [3:0]", "bins v = {@[p +/- 1]};", "a tolerance range that reads values of the run"),
    ("bit [3:0]", "ignore_bins v = {p} iff (@en);", "an ignore bin with iff"),
]


def check_rejected(exe, work):
    for decl, bins, message in REJECTED:
        line = f"  {decl} x; covergroup cg(int p); coverpoint x {{ {bins} }} endgroup"
        source = work / "rejected.sv"
        source.write_text("module top; bit en; int k;\n" + line.replace("@", "") +
                          "\n  cg c; initial c = new(k);\nendmodule\n")
        lines = [s for s in run(exe, work, source.name, code=2).stderr.splitlines() if "error: " in s]
        assert lines == [f"rejected.sv:2:{line.index('@') + 1}: error: unsupported: {message} "
                         "(not implemented yet)"], (bins, lines)
    # The value tuples of a cross with a real or a wide point.
    for decl, message in (("real", "a cross bin over the values of a real coverpoint that reads values of the run"),
                          ("bit [64:0]", "a cross bin over the values of a coverpoint wider than 64 bits")):
        for select in ("c with (b > p)", "'{'{0, p}}"):
            source = work / "rejected.sv"
            line = f"  a: coverpoint w {{ bins v = {{1}}; }} b: coverpoint x; c: cross a, b {{ bins w = @{select}; }}"
            source.write_text(f"module top; {decl} w; bit [3:0] x; int k; covergroup cg(int p);\n" +
                              line.replace("@", "") + "\n  endgroup cg g; initial g = new(k);\nendmodule\n")
            lines = [s for s in run(exe, work, source.name, code=2).stderr.splitlines() if "error: " in s]
            # The wide point has a diagnostic of its own.
            assert lines[decl != "real":] == [f"rejected.sv:2:{line.index('@') + 1}: error: unsupported: "
                                              f"{message} (not implemented yet)"], (decl, select, lines)


SAVED = """module top; bit [3:0] x; int k = 2;
  covergroup cg(int p); coverpoint x { bins v[p] = {[0:p], 3}; bins d = default; } endgroup
  cg c; initial begin c = new(k); x = 3; c.sample(); end
endmodule
"""
GROUP = "invalid coverage bin group"
# A text of the constructor's record, the constants after it by their places
# with what stands there instead, (value, type) or a number, and the message.
# After `declared bins`: 0 the type, 1 the options, 2 and 3 the counts of
# named constants and of declarations; of v: 4 to 6 its place, 7 its guard, 8
# its form, 9 the count of its values, 10 to 12 the place of the range, 13 its
# lower bound, 14 and 15 the value 3, 16 whether it has a with clause.
SAVED_REJECTED = [
    ("declared bins", {1: 4}, GROUP), ("declared bins", {2: 1}, GROUP),
    ("declared bins", {3: 0}, GROUP), ("declared bins", {3: 900}, GROUP),
    ("declared bins", {5: 0}, GROUP), ("declared bins", {6: 0}, GROUP),
    ("declared bins", {8: 3}, GROUP), ("declared bins", {9: 5}, GROUP),
    ("declared bins", {4: 9}, "source file out of range"),
    ("declared bins", {10: 9}, "source file out of range"),
    ("declared bins", {0: (0, "U2", 8)}, "coverage bin groups need one point type"),
    ("declared bins", {0: ("0,0", "U2", 65)}, "declared coverage bins need a point type of 1 to 64 bits"),
    ("declared bins", {13: (0, "Real", 64)}, "a value of declared coverage bins must be integral"),
    ("declared bins", {16: 1}, GROUP), ("declared bins", {16: 2}, GROUP),
    ("x", {3: 1}, "declared coverage bins must be all the bins of the item"),
]

SAVED_TRANSITIONS = """module top; bit [3:0] x; int k = 2;
  covergroup cg(int p); coverpoint x { bins t = (p => 3 [*p:3]); illegal_bins i = (2 => p); } endgroup
  cg c; initial begin c = new(k); x = 3; c.sample(); end
endmodule
"""
# Of t, 4 to 6 its place, 7 its guard, 8 its form, 9 and 10 the counts of its
# alternatives and items; of the first item 11 its kind, 12 and 13 its
# repetition, 14 the count and 15 to 17 the place of its values; of the
# second 18 its kind, 19 its largest repetition, 20 the count of its values
# and 21 and 22 the value 3. Of i, 23 to 25 its place, 26 its guard, 27 its
# form, 28 and 29 the counts, and 30 the kind of its first item.
SAVED_TRANSITIONS_REJECTED = [
    ("declared bins", {8: 2}, GROUP), ("declared bins", {9: 0}, GROUP), ("declared bins", {10: 0}, GROUP),
    ("declared bins", {9: 900}, GROUP), ("declared bins", {10: 900}, GROUP),
    ("declared bins", {11: 3}, GROUP), ("declared bins", {8: 1, 11: 1}, GROUP),
    ("declared bins", {14: 900}, GROUP), ("declared bins", {27: 1}, GROUP), ("declared bins", {30: 1}, GROUP),
    ("declared bins", {15: 9}, "source file out of range"),
    ("declared bins", {13: (0, "Real", 64)}, "a repetition of declared coverage bins must be integral"),
    ("declared bins", {12: (0, "Real", 64)}, "a repetition of declared coverage bins must be integral"),
    ("declared bins", {21: (0, "U2", 8), 22: (0, "U2", 8)}, "coverage bin groups need one point type"),
]
SAVED_ARRAYS = """module top; bit [3:0] x; int k[$] = '{1, 2}; string s[$] = '{"a"}, t[$];
  int n[int] = '{1: 2}, m[int], f[$][2] = '{'{1, 2}}, g[$][2];
  covergroup cg(int q[$]); coverpoint x { bins v = q; } endgroup
  cg c; initial begin t = s; m = n; g = f; c = new(k); x = 1; c.sample(); end
endmodule
"""
SAVED_WITH = """module top; bit [3:0] x; int k = 2; bit f[$][1] = '{'{1}}, g[$][1]; int n[$] = '{1}, m[$];
  covergroup cg(int p); coverpoint x { bins v[] = {[0:p]} with (item != 1); } endgroup
  cg c; initial begin g = f; m = n; c = new(k); x = 2; c.sample(); end
endmodule
"""
# As in SAVED, with a clause at 14. After `$coverage.members`: 0 the type, 1
# the count of the values, 2 to 4 the place of the range and 5 its lower bound.
SAVED_WITH_REJECTED = [
    ("declared bins", {14: 0}, "coverage definition needs a group name and whole item records"),
    ("declared bins", {14: 2}, GROUP),
    ("declared bins", {13: (1, "U2", 32)}, "the with clause of a coverage bin has other values than the bin"),
    ("$coverage.members", {0: (0, "U2", 8)}, "coverage members are a queue of the type of the point"),
    ("$coverage.members", {0: ("0,0", "U2", 65)}, "declared coverage bins need a point type of 1 to 64 bits"),
    ("$coverage.members", {1: 0}, "coverage members need a point type and whole values"),
    ("$coverage.members", {1: 2}, "coverage members need a point type and whole values"),
    ("$coverage.members", {2: 9}, "source file out of range"),
    ("$coverage.members", {5: (0, "Real", 64)}, "a value of declared coverage bins must be integral"),
]
SAVED_CROSS = """module top; bit [3:0] x, y; int k = 2; bit f[$][1] = '{'{1}}, g[$][1]; int n[$] = '{1}, m[$];
  bit h[$] = '{1}, i[$]; bit [3:0] o[$] = '{1}, r[$];
  covergroup cg(int p); u: coverpoint x { bins v = {p}; bins w = {3}; } w: coverpoint y { bins a[] = {[0:3]}; }
    c: cross u, w { bins m = c with (u > w) matches p; bins n = binsof(u.v) && !binsof(w) intersect {[p:$]};
      bins s = '{'{p, 1}, '{3, 2}}; bins o = binsof(w) intersect {1}; } endgroup
  cg c; initial begin g = f; m = n; i = h; r = o; c = new(k); x = 3; y = 1; c.sample(); end
endmodule
"""
# After `declared cross`: 0 and 1 the types of the points, 2 the count of bins.
# Of m: 3 to 5 its place, 6 its guard, 7 the count of its steps; of the clause
# 8 the count of the points that it reads, 9 and 10 these, 11 whether it has a
# count. Of n: 12 to 16 as before, 17 to 19 the point, the declaration and
# whether it has a list, 20 to 22 the same for the other point, 23 the count
# and 24 to 26 the place of its values and 27 a bound. Of s: 28 to 32, 33 as
# 11 and 34 the count. Of o: 35 to 39, 40 its point, 41 the count of its
# ranges and 42 and 43 one of them. After `$coverage.tuples`: 0 the count of
# the points, 1 and 2 their types, 3 to 5 as 8 to 10, 6 the count of steps and
# 7 to 14 the fields of the first point, then those of its bins.
WHOLE = "coverage tuples need the points of a cross and whole selections"
WIDTH = "declared coverage bins need a point type of 1 to 64 bits"
SAVED_CROSS_REJECTED = [
    ("declared cross", {2: 0}, GROUP), ("declared cross", {2: 9000}, GROUP), ("declared cross", {3: 9}, "source file out of range"),
    ("declared cross", {4: 0}, GROUP), ("declared cross", {5: 0}, GROUP), ("declared cross", {7: 0}, GROUP),
    ("declared cross", {7: 9000}, GROUP), ("declared cross", {7: 1}, GROUP), ("declared cross", {8: 3}, GROUP),
    ("declared cross", {9: 1}, GROUP), ("declared cross", {9: 1, 10: 0}, GROUP), ("declared cross", {10: 2}, GROUP),
    ("declared cross", {11: 2}, GROUP), ("declared cross", {16: 3}, GROUP), ("declared cross", {17: 2}, GROUP),
    ("declared cross", {18: 2}, "declared cross bins name a declaration that a point lacks"),
    ("declared cross", {21: 0}, "declared cross bins name a declaration that a point lacks"),
    ("declared cross", {19: 2}, GROUP), ("declared cross", {24: 9}, "source file out of range"),
    ("declared cross", {27: (0, "Real", 64)}, "a value of declared coverage bins must be integral"),
    ("declared cross", {33: 2}, GROUP), ("declared cross", {40: 2}, GROUP), ("declared cross", {41: 9000}, GROUP),
    ("declared cross", {34: (0, "Real", 64)}, "a matches count of declared cross bins must be integral"),
    ("declared cross", {43: 0}, GROUP), ("declared cross", {43: 4}, "declared cross bins name bins that a point lacks"),
    ("declared cross", {40: 0}, "declared cross bins name bins that a point lacks"),
    ("declared cross", {1: ("0,0", "U2", 65)}, WIDTH), ("declared cross", {0: (0, "Real", 64)}, WIDTH),
    ("declared cross", {1: (0, "U4", 5)}, "the value tuples of declared cross bins need arrays of the types of the points"),
    ("$coverage.tuples", {0: 1}, WHOLE), ("$coverage.tuples", {0: 65}, WHOLE), ("$coverage.tuples", {3: 3}, WHOLE),
    ("$coverage.tuples", {4: 1}, WHOLE), ("$coverage.tuples", {5: 2}, WHOLE), ("$coverage.tuples", {6: 0}, WHOLE),
    ("$coverage.tuples", {1: ("0,0", "U2", 65)}, WIDTH), ("$coverage.tuples", {2: (0, "Real", 64)}, WIDTH),
    ("$coverage.tuples", {7: 9}, "invalid coverage item location or threshold"),
    ("$coverage.tuples", {11: 0}, "invalid coverage item location or threshold"),
    ("$coverage.tuples", {13: 0, 14: 1}, "coverage tuples are of coverpoints"),
    ("$coverage.tuples", {14: 1}, "coverage tuples are of coverpoints"),
    ("$coverage.tuples", {10: 1}, "declared coverage bins must be all the bins of the item"),
]
# A design, its rejected places, and texts of its record with others in their
# place and whether the verifier accepts them; the first of its groups, if it
# is not the bins of a point.
SAVED_DESIGNS = [
    (SAVED, SAVED_REJECTED, [
        ("bins", "binz", False), ("bins", "ignore_bins", False), ("bins", "transitions", False),
        ("range", "pattern", False), ("range", "bounds", False), ("default", "default sequence", True),
        ("v", "", False)]),
    (SAVED_TRANSITIONS, SAVED_TRANSITIONS_REJECTED, [
        ("transitions", "bins", False), ("transitions", "default", False), ("value", "range", False),
        ("illegal transitions", "ignored transitions", True)]),
    (SAVED_ARRAYS, [("declared bins", {10: 9}, "source file out of range")], [
        ("elements", "pattern elements", True), ("elements", "value", "a value of declared coverage bins must be integral"),
        ("elements", "element", False)]),
    (SAVED_WITH, SAVED_WITH_REJECTED, [("bins", "transitions", False)]),
    (SAVED_CROSS, SAVED_CROSS_REJECTED, [
        ("cross bin", "illegal cross", True), ("cross bin", "bins", False), ("all", "not", False),
        ("not", "all", False), ("not", "and", False), ("and", "or", True), ("with", "values", False), ("m", "", False),
        ("values", "with", False), ("ordinals", "bins", False)], "declared cross"),
]


def check_operands_of_cross(dump, group, rejected):
    """The bits of a clause and the values of a set expression have a type."""
    def types_before(end):
        return {m[3]: (m[1], m[2]) for m in re.finditer(
            r"type=type\{kind=(\w+);width=\d+;detail=(\w+);[^}]*\};result=(\d+);", dump[:end])}

    types = types_before(group)
    const, temp = r"const\{id=\d+;\},", r"temp\{id=(\d+);\}"
    bits = "the with clause of declared cross bins needs an array of bits"
    fields = "the value tuples of declared cross bins need arrays of the types of the points"
    # A cast gives the queues the types of the points; that of `$coverage.tuples` has 64 bits.
    for pattern, message in ((rf'"with";\}},(?:{const}){{4}}temp\{{id=\d+;\}},{temp}', bits),
                             (rf'"values";\}},(?:{const}){{2}}{temp}', fields),
                             (rf'"values";\}},(?:{const}){{2}}temp\{{id=\d+;\}},{temp}', fields)):
        found = re.compile(pattern).search(dump, group)
        other = {of: t for t, of in types.items() if of != types[found[1]]}
        assert [kind for kind, _ in other].count("Queue") >= 3 and len(other) > 4, other
        for t in other.values():
            rejected(dump[:found.start(1)] + t + dump[found.end(1):], message)
        # Another array of the type has not as many elements.
        short = next(t for t, of in types.items() if of == types[found[1]] and t != found[1])
        rejected(dump[:found.start(1)] + short + dump[found.end(1):],
                 "the with clause of a cross bin has other value tuples than the cross" if message is bits else
                 "the value tuples of a cross bin lack a value")
    # Each step has the sets that it takes before it.
    steps = dump.index('text{text="bins";}', group)
    last = dump.index('text{text="and";},', steps)
    rejected(dump[:steps] + 'text{text="and";},' + dump[steps:last] + dump[last + len('text{text="and";},'):], GROUP)
    # A count is integral, and the tuples are a queue of 64 four-state bits.
    count = re.compile(rf'"with";\}},(?:{const}){{4}}{temp}').search(dump, group)
    queue = next(t for t, (kind, _) in types.items() if kind == "Queue")
    rejected(dump[:count.start(1)] + queue + dump[count.end(1):],
             "a matches count of declared cross bins must be integral")
    call = dump.index('text{text="$coverage.tuples";}')
    kind = [m for m in re.finditer(r"kind=Queue;width=\d+;detail=(\w+);", dump[:call])][-1]
    for detail in {d for k, d in types.values() if k == "Queue"} - {kind[1]}:
        rejected(dump[:kind.start(1)] + detail + dump[kind.end(1):], "coverage tuples are a queue of 64 four-state bits")
    # The record of each point follows, of two points at least.
    end = dump.index("];", call)
    operands = [m[0] for m in re.finditer(r"\w+\{[^{}]*\}", dump[call:end])]
    second = len(operands) - 1 - operands[::-1].index('text{text="w";}')  # The first is a bin of u.
    one = operands[6]
    for kept in (operands[:second],
                 [operands[0], one, operands[2], one, operands[5], *operands[7:second]]):
        rejected(dump[:call] + ",".join(kept) + dump[end:], WHOLE)


def check_saved(exe, work, design, places_rejected, texts, first="declared bins"):
    source = work / "saved.sv"
    source.write_text(design)
    dump = run(exe, work, "--dump-sir=1", source.name).stdout
    path = work / "saved.sir"
    path.write_text(dump)
    run(exe, work, "--load-sir=saved.sir")

    def rejected(text, message):
        path.write_text(text)
        result = subprocess.run([exe, "--load-sir=saved.sir"], cwd=work, capture_output=True, text=True,
                                timeout=60)
        assert result.returncode == 2 and message in result.stderr, (message, result.stderr[:900])

    table = dump.index("constants=[") + len("constants=[")
    end, depth = table, 1
    while depth:
        depth += {"[": 1, "]": -1}.get(dump[end], 0)
        end += 1
    count = dump.count("constant{type=", table, end)
    group = dump.index(f'text{{text="{first}";}}')
    for marker, places, message in places_rejected:
        text = dump
        name = f'text{{text="{marker}";}}'
        at = text.rindex(name, 0, group + len(name))
        tokens = [m.span() for m in re.finditer(r"const\{id=\d+;\}", text[at:text.index("];", at)])]
        new = []
        for place, value in sorted(places.items(), reverse=True):
            value, kind, width = value if isinstance(value, tuple) else (value, "U2", 32)
            a, b = (at + n for n in tokens[place])
            text = text[:a] + f"const{{id={count + len(new)};}}" + text[b:]
            new.append(f"constant{{type=type{{kind={kind};width={width};detail=none;object=none;"
                       f"readOnlyRef=false;}};aWords=[{value}];bWords=[];bytes=\"\";}}")
        rejected(text[:end - 1] + "," + ",".join(new) + text[end - 1:], message)
    for old, new, accepted in texts:
        at = dump.index(f'text{{text="{old}";}}', group)
        text = f'text{{text="{old}";}}'
        changed = dump[:at] + text.replace(old + '"', new + '"') + dump[at + len(text):]
        if accepted is True:
            path.write_text(changed)
            run(exe, work, "--load-sir=saved.sir")
        else:
            rejected(changed, GROUP if accepted is False else accepted)
    # Only a queue or a dynamic array of integral elements has `elements`.
    for found in re.finditer(r'text\{text="elements";\}(?:,const\{id=\d+;\}){3},temp\{id=(\d+);\}', dump):
        types = {m[3]: (m[1], m[2]) for m in re.finditer(
            r"type=type\{kind=(\w+);width=\d+;detail=(\w+);[^}]*\};result=(\d+);", dump[:found.start()])}
        other = {of: temp for temp, of in types.items() if of != types[found[1]]}
        kinds = [kind for kind, _ in other]
        assert kinds.count("Queue") == 2 and {"Assoc", "U2"} <= set(kinds), other
        for temp in other.values():
            rejected(dump[:found.start(1)] + temp + dump[found.end(1):],
                     "the elements of declared coverage bins must be integral")


    if first == "declared cross":
        check_operands_of_cross(dump, group, rejected)
    # The kept values are an array of single bits.
    for found in re.finditer(r'text\{text="range";\}(?:,const\{id=\d+;\}){4},temp\{id=\d+;\},const\{id=\d+;\},'
                             r'temp\{id=(\d+);\}', dump[group:] if design == SAVED_WITH else ""):
        first, last = (group + n for n in found.span(1))
        types = {m[3]: (m[1], m[2]) for m in re.finditer(
            r"type=type\{kind=(\w+);width=\d+;detail=(\w+);[^}]*\};result=(\d+);", dump[:group])}
        other = {of: temp for temp, of in types.items() if of != types[found[1]]}
        assert [kind for kind, _ in other].count("Queue") == 3, other
        for temp in other.values():
            rejected(dump[:first] + temp + dump[last:],
                     "the with clause of declared coverage bins needs an array of bits")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True, type=Path)
    parser.add_argument("--only", help="run the cases whose names contain this")
    args = parser.parse_args()
    exe = args.kirimasim.resolve()
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        for name, case in SAME.items():
            if not args.only or args.only in name:
                check_same(exe, work, name, case)
        for name, case in RUNS.items():
            if not args.only or args.only in name:
                check_run(exe, work, name, case)
        if not args.only:
            check_rejected(exe, work)
            for design in SAVED_DESIGNS:
                check_saved(exe, work, *design)
    print(f"{len(SAME)} designs with constants and with arguments, {len(RUNS)} runs")


if __name__ == "__main__":
    main()
