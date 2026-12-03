#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the numeric associative-array dimension queries of IEEE 1800-2023 20.7."""

import argparse
import itertools
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SUITE = ROOT / "tests" / "suite" / "containers"
PREFIX = "assoc_query_bounds_"

# Width, signedness and order of insertion. The 70-bit examples make the
# order of the complete keys differ from the order of their low 32 bits.
KEYS = {"s1": (1, True, [0, -1]), "enum": (4, False, [12, 3, 14]),
        "packed": (8, True, [7, -42, -3]), "u4": (4, False, [7, 3, 14]), "s8": (8, True, [5, -3, -37]),
        "u70": (70, False, [(1 << 66) + 3, 7, (1 << 65) + 19]),
        "s70": (70, True, [5, -(1 << 65) + 17, -11])}
PLACES = ("module", "package", "object", "automatic", "struct_element", "selected")


def key_literal(value, width):
    return f"{'-' if value < 0 else ''}{width}'d{abs(value)}"


def integer_literal(value):
    # Each comparison explicitly converts the query result to integer.
    return f"32'h{value & 0xffffffff:08x}"


def design(label, place):
    width, signed, inserted = KEYS[label]
    key_type = f"logic {'signed ' if signed else ''}[{width - 1}:0]"
    typedef = ""
    if label == "enum":
        typedef = "typedef enum logic [3:0] { E_SMALL=3, E_MID=12, E_LARGE=14 } key_t;\n"
        key_type = "bounds_types::key_t"
    elif label == "packed":
        typedef = "typedef struct packed signed { logic [3:0] upper, lower; } key_t;\n"
        key_type = "bounds_types::key_t"
    if typedef:
        typedef = "package bounds_types;\n  " + typedef + "endpackage\n"
    decl = f"int values[{key_type}];"
    name = PREFIX + label + "_" + place
    table = {"package": "scope_pkg::values", "object": "holder.values",
             "selected": "rows[which]"}.get(place, "values")
    declaration = {"module": decl, "package": "", "automatic": "",
                   "object": f"class storage; {decl} endclass storage holder = new;",
                   "struct_element": f"typedef struct {{int a; bit b;}} entry_t; entry_t values[{key_type}];",
                   "selected": f"typedef int row_t[{key_type}]; row_t rows[2]; int which = 1;"}[place]
    prefix = typedef + (f"package scope_pkg; {decl} endpackage\n" if place == "package" else "")
    lines = ["/*", f":name: {name}", f":description: numeric associative bounds for {label} keys in {place}",
             ":tags: arrays associative", ":type: simulation", ":lrm: 1800-2023 7.8.4 20.7",
             ":oracle: spec", ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
             ":issue: 151", ":generator: gen_associative_query_matrix.py@1", ":top_module: top",
             f":expected_stdout: @{name}.expected", "*/", prefix + "module top;"]
    if declaration:
        lines.append("  " + declaration)
    lines.append("  task automatic run();" if place == "automatic" else "  initial begin")
    if place == "automatic":
        lines.append("    " + decl)
    lines += ["    int dim, count;", "    integer lowest, highest;", "    dim = 1;",
              f"    for (int stage = 0; stage < {len(inserted) + 3}; stage++) begin",
              "      case (stage)"]
    keys = []
    actions = [""] + [("insert", value) for value in inserted] + [("erase", min(inserted)), "clear"]
    for stage, action in enumerate(actions):
        change = ""
        if isinstance(action, tuple):
            verb, value = action
            index = key_literal(value, width)
            if label == "enum":
                index = f"{key_type}'({index})"
            if verb == "insert":
                field = ".a" if place == "struct_element" else ""
                change = f"{table}[{index}]{field} = 42;"
                keys.append(value)
            else:
                change = f"{table}.delete({index});"
                keys.remove(value)
        elif action == "clear":
            change = f"{table}.delete();"
            keys.clear()
        lo = integer_literal(min(keys)) if keys else "'x"
        hi = integer_literal(max(keys)) if keys else "'x"
        lines += [f"        {stage}: begin", *([f"          {change}"] if change else []),
                  f"          count = {len(keys)}; lowest = {lo}; highest = {hi};", "        end"]
    lines.append("      endcase")
    maximum = (1 << (width - int(signed))) - 1
    for dimension, spelling in (("", "implicit"), (", 1", "literal"), (", dim", "variable")):
        for query, expected in (("left", "0"), ("right", integer_literal(maximum)),
                                ("low", "lowest"), ("high", "highest"),
                                ("size", "count"), ("increment", "-1")):
            call = f"${query}({table}{dimension})"
            check = f"integer'({call}) !== {expected}"
            if query in ("low", "high"):
                # Check an empty bound at its own width before conversion.
                check = f"count == 0 ? {call} !== 'x : {check}"
            lines.append(f'      if ({check}) $fatal(1, "{spelling} {query} stage %0d", stage);')
    lines.append("    end")
    lines.append('    $display("bounds passed");')
    lines.extend(["  endtask", "  initial run();"] if place == "automatic" else ["  end"])
    return "\n".join(lines + ["endmodule", ""])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    stale = []
    for key, place in itertools.product(KEYS, PLACES):
        name = PREFIX + key + "_" + place
        for suffix, text in ((".sv", design(key, place)), (".expected", "bounds passed\n")):
            path = SUITE / (name + suffix)
            if not path.exists() or path.read_text() != text:
                stale.append(path)
                if not args.check:
                    path.write_text(text)
    if args.check:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}")
    wanted = {PREFIX + key + "_" + place for key, place in itertools.product(KEYS, PLACES)}
    orphaned = [p for p in SUITE.glob(PREFIX + "*") if p.stem not in wanted]
    for path in orphaned:
        if args.check:
            print(f"obsolete: {path.relative_to(ROOT)}")
        else:
            path.unlink()
    return args.check and bool(stale or orphaned)


if __name__ == "__main__":
    raise SystemExit(main())
