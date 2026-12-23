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


def wide(fields, draws, count, valid="1'b1", before="", again=""):
    """A variable of more than eight bits: no value twice in `draws` calls, then, when that is the
    whole permutation, `again` for the next one."""
    return f"""class bag;
  {fields}
endclass
module top;
  bag q = new;
  bit ok = 1;
  task automatic period(bag o, int draws);
    bit seen[int];
    repeat (draws) begin
      if (!o.randomize() || !({valid.replace("q.", "o.")}) || seen.exists(int'(o.value))) ok = 0;
      seen[int'(o.value)] = 1;
    end
    if (seen.num() != draws) ok = 0;
  endtask
  initial begin
    {before}
    period(q, {draws});
    {f"period(q, {count});" if draws == count else ""}
    {again}
    $display("%0d", ok);
  end
endmodule
"""


# A copy goes on with its own history: together the calls before the copy and those of either object
# after it make one permutation (8.12).
COPIED = """begin
      static bag copy;
      static int half[$], rest[$], other[$];
      repeat (300) begin ok &= 1'(q.randomize()); half.push_back(int'(q.value)); end
      copy = new q;
      repeat (212) begin ok &= 1'(q.randomize()); rest.push_back(int'(q.value)); end
      repeat (212) begin ok &= 1'(copy.randomize()); other.push_back(int'(copy.value)); end
      rest.sort(); other.sort();
      if (rest != other) ok = 0;
      rest = {rest, half};
      rest = rest.unique();
      if (rest.size() != 512) ok = 0;
    end"""
# A call that fails keeps the value and the history (18.6.3).
FAILED = """begin
      static bit seen[int];
      repeat (512) begin
        automatic bit [8:0] held;
        ok &= 1'(q.randomize()); seen[int'(q.value)] = 1; held = q.value;
        if (q.randomize() with { value == 3; value == 4; } || q.value != held) ok = 0;
      end
      if (seen.num() != 512) ok = 0;
    end"""


def changed(width, relation, control, bits=2):
    # Reset both generators. Equal histories and constraints must produce
    # equal picks even when the variable has the same marginal domain.
    return f"""module top;
  class bag;
    randc bit [{bits - 1}:0] x;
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

    # More than eight bits: the history is made at the first draw.
    yield "bit_9", wide("randc bit [8:0] value;", 512, 512)
    yield "logic_12", wide("randc logic [11:0] value;", 4096, 4096, "!$isunknown(q.value)")
    yield "bit_16", wide("randc bit [15:0] value;", 5000, 65536)
    yield "wide_subset", wide("randc bit [15:0] value; int n = 40; constraint k {value inside {[1:n]};}",
                              40, 40, "q.value inside {[1:40]}")
    yield "wide_search", wide("randc bit [8:0] value; rand bit [31:0] x;"
                              " constraint k {x == value * 3 + 7; value % 9 == 1;}", 57, 57,
                              "q.value % 9 == 1 && q.x == q.value * 3 + 7")
    yield "wide_pair", wide("randc bit [8:0] value; randc bit [8:0] y; rand bit [31:0] x;"
                            " constraint k {x == value + y; value % 64 inside {3, 4};"
                            " y % 64 inside {3, 4}; x[0] == 0;}",
                            16, 16, "q.x == q.value + q.y && q.x[0] == 0 && q.y % 64 inside {3, 4}")
    yield "wide_copied", wide("randc bit [8:0] value;", 0, 1, again=COPIED)
    yield "wide_failed", wide("randc bit [8:0] value;", 0, 1, again=FAILED)
    yield "wide_relation_smt", changed(10, "!switched -> y == x; switched -> y == (x ^ 1);", switch, 10)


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
