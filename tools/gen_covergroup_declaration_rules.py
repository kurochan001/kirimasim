#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the illegal covergroup declarations of IEEE 1800-2023 19.3, 19.5 and 19.6.1.2.

A covergroup with arguments, or one of a class, lays out its bins only when
it is constructed, so its declaration is checked on its own. Each case puts
one illegal bin in a declaration that is constructed or not, with or without
arguments, in a module or a class: a covergroup expression that reads a ref
argument (19.3), a matches count of 0 (19.6.1.2), and transitions of unbounded
length where they must be bounded (19.5.2, 19.5.5, 19.5.6).
"""
import argparse
from itertools import product
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIX = "covergroup_rule_"

REF = "error: a covergroup expression that reads a ref argument (19.3)"
MATCHES = "error: a matches count must be a positive integer or $ (19.6.1.2)"
# slang reports these three itself (slang ee345d42), before kirimasim's own
# checks, which stay for what slang lets through.
REF_SIZE = ("error: bin count can only reference constants, instance constants, and "
            "non-ref covergroup arguments")
UNBOUNDED = ("error: transitions with nonconsecutive or goto repetition have unbounded "
             "length and cannot be used ")
IGNORED = UNBOUNDED + "in ignore_bins"
ILLEGAL = UNBOUNDED + "in illegal_bins"
ARRAY = UNBOUNDED + "with multiple bins ('[]')"

# Each rule: (where the bin goes, the bin with @ before the reported column,
# whether it reads the ref argument r, the message, why it is illegal).
RULES = {
    "ref_value": ("point", "bins b = {@r};", True, REF,
                  "a value of a bin reads the ref argument r"),
    "ref_range": ("point", "bins b = {[0:@r]};", True, REF,
                  "a bound of a range of a bin reads the ref argument r"),
    "ref_size": ("point", "bins b[@r] = {[0:3]};", True, REF_SIZE,
                 "the size of a bin array reads the ref argument r"),
    "ref_with": ("point", "bins b = {[0:3]} with (item < @r);", True, REF,
                 "the with clause of a bin reads the ref argument r"),
    "ref_transition": ("point", "bins b = (0 => @r);", True, REF,
                       "a transition of a bin reads the ref argument r"),
    "ref_intersect": ("cross", "bins c = binsof(p) intersect {@r};", True, REF,
                      "the intersect list of a cross bin reads the ref argument r"),
    "ref_cross_with": ("cross", "bins c = x with (p < @r);", True, REF,
                       "the with clause of a cross bin reads the ref argument r"),
    "matches_zero": ("cross", "bins c = x with (p > 0) matches @0;", False, MATCHES,
                     "a matches count is 0"),
    "ignore_unbounded": ("point", "ignore_bins t = (1@[=2]);", False, IGNORED,
                         "an ignored transition has a nonconsecutive repetition"),
    "illegal_unbounded": ("point", "illegal_bins t = (1@[->2]);", False, ILLEGAL,
                          "an illegal transition has a goto repetition"),
    "array_unbounded": ("point", "bins t[] = (1@[=2]);", False, ARRAY,
                        "a bin array of transitions has a nonconsecutive repetition"),
}
# Where the declaration is, whether it has arguments, and whether it is
# constructed.
CONTAINERS = {
    "module": ("module", True, False),
    "module_new": ("module", True, True),
    "class": ("class", True, False),
    "class_new": ("class", True, True),
    "class_plain": ("class", False, False),
}


def design(rule, container):
    place, bin_, reads_ref, _, _ = RULES[rule]
    scope, arguments, constructed = CONTAINERS[container]
    marked = bin_.replace("@", "")
    column = bin_.index("@")
    formal = "(ref bit [1:0] r)" if reads_ref else "(int k)" if arguments else ""
    point_bin = f"      {marked}\n" if place == "point" else ""
    cross_bin = f"      {marked}\n" if place == "cross" else ""
    group = (f"  covergroup cg{formal};\n"
             f"    p: coverpoint a {{\n{point_bin}"
             "      bins rest = default;\n    }\n"
             "    q: coverpoint a[0];\n"
             f"    x: cross p, q {{\n{cross_bin}    }}\n"
             "  endgroup\n")
    actual = "(a)" if reads_ref else "(1)" if arguments else ""
    if scope == "module":
        lines = ["module top;", "  bit [1:0] a;"] + group.rstrip("\n").split("\n")
        if constructed:
            lines.append(f"  cg g = new{actual};")
        lines.append("endmodule")
    else:
        # An embedded covergroup is itself the variable of its class (19.4).
        lines = ["module top;", "  class box;", "    bit [1:0] a;"]
        lines += ["  " + line for line in group.rstrip("\n").split("\n")]
        if constructed:
            lines.append(f"    function new(); cg = new{actual}; endfunction")
        lines += ["  endclass", "endmodule"]
    row = next(i for i, line in enumerate(lines) if line.strip() == marked)
    col = lines[row].index(marked) + column + 1
    return "\n".join(lines) + "\n", row, col


def files():
    result = {}
    for rule, container in product(RULES, CONTAINERS):
        if RULES[rule][2] and not CONTAINERS[container][1]:
            continue  # a ref argument needs arguments
        name = f"{PREFIX}{rule}_{container}"
        body, row, col = design(rule, container)
        header = ["/*", f":name: {name}",
                  f":description: illegal: {RULES[rule][4]}, in a covergroup of a "
                  f"{CONTAINERS[container][0]}"
                  f"{' that is constructed' if CONTAINERS[container][2] else ''}",
                  ":tags: illegal coverage", ":type: elaboration",
                  ":lrm: 1800-2023 19.3 19.5 19.6.1.2", ":oracle: spec", ":spec_check: ai",
                  ":fourstate: no", ":nondeterministic: no",
                  ":generator: gen_covergroup_declaration_rules.py@2",
                  f":should_fail_because: {RULES[rule][4]}"]
        comment = ("// Generated by tools/gen_covergroup_declaration_rules.py; change the "
                   "generator, not this file.")
        # The header, its last item, its closing line and the comment come
        # before the design.
        line = len(header) + 4 + row
        header.append(f":expected_error: {line}:{col}: {RULES[rule][3]}")
        result[name + ".sv"] = "\n".join(header) + "\n*/\n" + comment + "\n" + body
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
