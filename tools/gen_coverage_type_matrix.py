#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate covergroup type queries with counted and weighted results."""
import argparse
from fractions import Fraction
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIX = "coverage_type_"


def example(name, option, weights, threshold, shared_site, *, merged=False, individual=False,
            type_weights=(1, 1, 1)):
    """Compute the oracle from the fixed stimulus and bin memberships."""
    typed = [f" type_option.weight = {w};" if merged and w != 1 else "" for w in type_weights]
    group = (f"    {option}\n" if option else "") + f"""    option.weight = 7;
    cp: coverpoint datum {{
      bins values[] = {{0, 1, 2}};
      option.weight = {weights[0]}; option.at_least = {threshold};{typed[0]}
    }}
    lanes: coverpoint lane {{option.weight = {weights[1]};{typed[1]}}}
    pairs: cross cp, lanes {{option.weight = {weights[2]};{typed[2]}}}
"""
    lines = ["module top;", "  bit [1:0] datum;", "  bit lane;",
             "  covergroup measured;", group + "  endgroup",
             "  covergroup independent;", group + "  endgroup",
             "  measured first, second, missing;", "  independent other;",
             "  int n, total;", "  real pct;"]
    if shared_site:
        lines.extend(["  function automatic measured make();",
                      "    measured instance_value; instance_value = new; return instance_value;",
                      "  endfunction"])
    lines.append("  initial begin")
    expected = []
    sizes = [3, 2, 6]
    states = {}

    def query(expr, instances, which=None):
        scores, covered, total = [], 0, 0
        merged_query = merged and (individual is False or "get_inst_coverage" not in expr)
        rows = [states[handle] for handle in instances]
        if rows and merged_query:
            # With merged instance queries, the receiver selects a declaration.
            handles = ["other"] if instances[0] == "other" else ["first", "second"]
            rows = [[[sum(states[h][i][b] for h in handles) for b in range(size)]
                     for i, size in enumerate(sizes)]]
        item_weights = type_weights if merged_query else weights
        for hits in rows:
            counts = [sum(n >= cutoff for n in row) for row, cutoff in zip(hits, [threshold, 1, 1])]
            if which is None:
                scores.append(sum(w * Fraction(n, d) for w, n, d in zip(item_weights, counts, sizes))
                              / sum(item_weights))
                covered += sum(counts)
                total += sum(sizes)
            else:
                scores.append(Fraction(counts[which], sizes[which]))
                covered += counts[which]
                total += sizes[which]
        score = 100 * sum(scores) / len(scores) if scores else 0
        lines.extend(["    n = -1; total = -1;",
                      f"    pct = {expr}(n, total);",
                      '    $display("%0d/%0d %.3f", n, total, pct);'])
        expected.append(f"{covered}/{total} {float(score):.3f}")

    query("measured::get_coverage", [])
    query("missing.cp.get_coverage", [], 0)
    for handle in ("first", "other", "second"):
        constructor = "make()" if shared_site and handle != "other" else "new"
        lines.append(f"    {handle} = {constructor};")
        states[handle] = [[0] * size for size in sizes]
    stimulus = [("first", 0, 1), ("first", 0, 1), ("first", 3, 0),
                ("second", 1, 0), ("second", 2, 0),
                ("other", 1, 1), ("other", 1, 1), ("other", 2, 1)]
    if merged:
        stimulus.extend([("second", 0, 1), ("first", 1, 0)])
    for handle, datum, lane in stimulus:
        lines.append(f"    datum = {datum}; lane = {lane}; {handle}.sample();")
        row = states[handle]
        row[1][lane] += 1
        if datum < 3:
            row[0][datum] += 1
            row[2][2 * datum + lane] += 1
    all_measured = ["first", "second"]
    for prefix, instances in [("first.", ["first"]), ("second.", ["second"]),
                              ("other.", ["other"])]:
        query(prefix + "get_inst_coverage", instances)
        query(prefix + "cp.get_inst_coverage", instances, 0)
    for prefix in ("measured::", "first.", "missing."):
        sep = "::" if prefix.endswith("::") else "."
        query(prefix + "get_coverage", all_measured)
        query(prefix + "cp" + sep + "get_coverage", all_measured, 0)
        query(prefix + "pairs" + sep + "get_coverage", all_measured, 2)
    query("independent::get_coverage", ["other"])
    query("other.pairs.get_coverage", ["other"], 2)
    lines.extend(["  end", "endmodule"])
    header = ["/*", f":name: {name}", ":description: Aggregate instance and type coverage counts",
              ":tags: proc coverage", ":type: simulation", ":lrm: 1800-2023 19.8 19.11.3",
              ":oracle: spec", ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
              ":generator: gen_coverage_type_matrix.py@1", ":top_module: top",
              f":expected_stdout: @{name}.expected", "*/"]
    return "\n".join(header + lines) + "\n", "\n".join(expected) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    files = {}
    for scope, options in [("default", ""), ("per_instance", "option.per_instance = 1;"),
                           ("unmerged", "option.per_instance = 0; type_option.merge_instances = 0;")]:
        for threshold, weights in [(1, (2, 0, 3)), (2, (3, 7, 2))]:
            for shared in (False, True):
                name = PREFIX + f"{scope}_at{threshold}_" + ("shared" if shared else "separate")
                source, results = example(name, options, weights, threshold, shared)
                files[name + ".sv"] = source
                files[name + ".expected"] = results
    for threshold in (1, 2, 3):
        for individual in (False, True):
            for shared in (False, True):
                name = PREFIX + f"merged_{threshold}_{'individual' if individual else 'type'}_" + (
                    "shared" if shared else "distinct")
                options = "type_option.merge_instances = 1;"
                if individual:
                    options += " option.get_inst_coverage = 1; option.per_instance = 1;"
                source, results = example(name, options, (2, 3, 1), threshold, shared,
                                          merged=True, individual=individual,
                                          type_weights=(1, 1, 1) if shared else (4, 1, 3))
                files[name + ".sv"] = source
                files[name + ".expected"] = results
    stale = {p.name for p in OUT.glob(PREFIX + "*")} - files.keys()
    for name, contents in files.items():
        dest = OUT / name
        if not dest.exists() or dest.read_text() != contents:
            if args.check:
                stale.add(name)
            else:
                dest.write_text(contents)
    for name in sorted(stale):
        if args.check:
            print("out of date:", name)
        else:
            (OUT / name).unlink()
    return int(args.check and bool(stale))


if __name__ == "__main__":
    raise SystemExit(main())
