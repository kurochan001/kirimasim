#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate cyclic-variable permutations and state-change cases (IEEE 1800-2023 18.4.2)."""
import argparse
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIX = "randc_permutation_"


def permutation(fields, count, index="q.value", valid="1'b1", pause=""):
    return f"""class bag;
  {fields}
endclass
module top;
  bag q = new;
  initial begin
    static bit ok = 1;
    bit [255:0] seen;
    repeat (3) begin
      seen = '0;
      repeat ({count}) begin
        if (!q.randomize() || $isunknown(q.value) || !({valid}) || seen[{index}]) ok = 0;
        seen[{index}] = 1;
        {pause}
      end
      if ($countones(seen) != {count}) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
"""


def changed(width, relation, control):
    # Reset both generators. Equal histories and constraints must produce
    # equal picks even when the variable has the same marginal domain.
    return f"""module top;
  class bag;
    randc bit [1:0] x;
    rand bit [{width - 1}:0] y, other;
    rand bit [2:0] spare;
    bit switched, limit_spare;
    constraint connected {{ {relation} }}
    constraint independent {{ limit_spare -> spare < 5; }}
  endclass
  initial begin
    static bit ok = 1;
    for (int seed = 0; seed < 16; seed++) begin
      automatic bag original = new;
      automatic bag tested, reference;
      original.srandom(seed + 10);
      if (!original.randomize()) ok = 0;
      tested = new original;
      {control}
      tested.srandom(seed);
      reference.srandom(seed);
      if (!tested.randomize() || !reference.randomize() || tested.x != reference.x) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
"""


def designs():
    for width in (1, 3, 8):
        for kind in ("bit", "logic"):
            yield f"{kind}_{width}", permutation(f"randc {kind} [{width - 1}:0] value;", 1 << width)
    yield "enum", permutation("typedef enum logic signed [2:0] {a=-3, b=1, c=3} sample; randc sample value;",
                              3, "$unsigned(q.value)", "q.value inside {q.a, q.b, q.c}")
    yield "paused", permutation("randc bit [2:0] value;", 8, pause="""if ($countones(seen) == 3) begin
          bit [2:0] before_pause;
          before_pause = q.value;
          q.value.rand_mode(0);
          if (!q.randomize() || q.value != before_pause) ok = 0;
          q.value.rand_mode(1);
        end""")
    yield "subset", permutation("randc bit [3:0] value; constraint within_set {value inside {2, 4, 9};}",
                                3, valid="q.value inside {2, 4, 9}")
    switch = "tested.switched = 1; reference = new; reference.switched = 1;"
    compare = "tested.limit_spare = 1; reference = new original;"
    for width, solver in ((2, "exact"), (32, "smt")):
        relation = "!switched -> y == x; switched -> y == (x ^ 1);"
        yield "relation_" + solver, changed(width, relation, switch)
        yield "disconnected_" + solver, changed(width, relation, compare)
    yield "different_operand", changed(2, "!switched -> x == y; switched -> x == other;", switch)
    yield "bound_value", changed(2, "x == (y ^ {1'b0, switched});", switch)


def files():
    result = {}
    for case, source in designs():
        name = PREFIX + case
        header = ["/*", f":name: {name}", f":description: Cyclic randomization {case.replace('_', ' ')}",
                  ":tags: proc class random", ":type: simulation", ":lrm: 1800-2023 18.4.2 18.6.3 8.12",
                  ":oracle: spec", ":spec_check: ai", f":fourstate: {'yes' if case.startswith(('logic', 'enum')) else 'no'}",
                  ":nondeterministic: no", ":generator: gen_randc_matrix.py@2", ":top_module: top",
                  f":expected_stdout: @{name}.expected", "*/"]
        body = [line.rstrip() for line in source.splitlines() if line.strip()]
        result[name + ".sv"] = "\n".join([*header, *body, ""])
        result[name + ".expected"] = "1\n"
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    check = parser.parse_args().check
    expected = files()
    stale = {p.name for p in OUT.glob(PREFIX + "*")} - expected.keys()
    for name, data in expected.items():
        path = OUT / name
        if not path.exists() or path.read_text() != data:
            if check:
                stale.add(name)
            else:
                path.write_text(data)
    for name in sorted(stale):
        if check:
            print("out of date:", name)
        else:
            (OUT / name).unlink()
    return int(check and bool(stale))


if __name__ == "__main__":
    raise SystemExit(main())
