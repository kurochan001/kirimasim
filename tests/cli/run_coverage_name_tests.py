#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The names of bins in the coverage file, in saved SIR and in merged types.

Each bin of a coverage file has its name (IEEE 1800-2023 19.5.1 to 19.5.3 and
19.6; ASSERTION_COVERAGE_SPEC.md, "Functional file layout and instance
identity"). Merging the instances of a type goes by them (19.11.3), whose
matrix is tools/gen_coverage_merge_matrix.py.
"""
import copy
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SAMPLE = "color_t c, bit [2:0] u, logic signed [3:0] s, real r, bit [63:0] w, longint l, byte b"


def numbered(name, values):
    return [f"{name}[{v}]" for v in values]


def wide(count, bits, signed=False):
    """The automatic bins of a variable of so many bits."""
    size = (1 << bits) // count
    low = -(1 << (bits - 1)) if signed else 0
    return [f"auto[{low + i * size}:{low + (i + 1) * size - 1}]" for i in range(count)]


# Label: the coverpoint or cross, and the names of its bins in order.
ITEMS = {
    # 19.5.1: single bins, open arrays, fixed arrays, default bins.
    "single": ("coverpoint u { bins low = {0}; bins high = {[1:7]}; }", ["low", "high"]),
    "open": ("coverpoint u { bins v[] = {[1:3], 6}; bins w[] = {5}; }",
             numbered("v", [1, 2, 3, 6]) + ["w[5]"]),
    "open_signed": ("coverpoint s { bins v[] = {[-2:1]}; }", numbered("v", range(-2, 2))),
    "open_unknown": ("coverpoint s { bins v[] = {1, 4'b1x0z}; }", ["v[1]", "v[4'sb1x0z]"]),
    "open_enumerated": ("coverpoint c { bins v[] = {[RED:BLUE]}; }",
                        ["v[RED]", "v[GREEN]", "v[BLUE]"]),
    "open_wildcard": ("coverpoint u { wildcard bins v[] = {3'b1?0}; }", numbered("v", [4, 6])),
    "open_wide": ("coverpoint w { bins v[] = {0, 64'h7fff_ffff_ffff_ffff, '1}; }",
                  ["v[0]", "v[9223372036854775807]", "v[18446744073709551615]"]),
    "open_least": ("coverpoint l { bins v[] = {-64'sh7fff_ffff_ffff_ffff - 1, "
                   "64'sh7fff_ffff_ffff_ffff}; }",
                   ["v[-9223372036854775808]", "v[9223372036854775807]"]),
    # The third bin of w has no value and is none.
    "fixed": ("coverpoint u { bins v[2] = {[1:5]}; bins w[3] = {[6:7]}; }",
              ["v[0]", "v[1]", "w[0]", "w[1]"]),
    "with_filter": ("coverpoint u { bins v[] = {[0:7]} with (item % 3 == 0); }",
                    numbered("v", [0, 3, 6])),
    "defaults": ("coverpoint u { bins one = {1}; bins rest = default; }", ["one", "rest"]),
    "default_array": ("coverpoint u { bins v[] = {[0:4]}; bins rest[] = default; }",
                      numbered("v", range(5)) + numbered("rest", [5, 6, 7])),
    "excluded": ("coverpoint u { bins v[] = {[0:7]}; ignore_bins a = {[2:3]}; "
                 "illegal_bins b = {7}; }",
                 numbered("v", [0, 1, 4, 5, 6])),
    # 19.5.2: transitions.
    "transition": ("coverpoint u { bins t = (0 => 1), (1 => 2); }", ["t"]),
    "transitions": ("coverpoint u { bins t[] = (0, 1 => 2 => 3[*2]); }",
                    ["t[0=>2=>3=>3]", "t[1=>2=>3=>3]"]),
    "transitions_enumerated": ("coverpoint c { bins t[] = (RED => GREEN, BLUE); }",
                               ["t[RED=>GREEN]", "t[RED=>BLUE]"]),
    "mixed": ("coverpoint u { bins t = (0 => 1); bins v[] = {[2:3]}; bins s = default sequence; }",
              ["v[2]", "v[3]", "t", "s"]),
    # 19.5.3: automatic bins.
    "automatic_values": ("coverpoint u;", numbered("auto", range(8))),
    "automatic_ranges": ("coverpoint u { option.auto_bin_max = 4; }", wide(4, 3)),
    "automatic_rest": ("coverpoint u { option.auto_bin_max = 3; }",
                       ["auto[0:1]", "auto[2:3]", "auto[4:7]"]),
    "automatic_ignored": ("coverpoint u { option.auto_bin_max = 4; ignore_bins i = {0, 2, 3}; }",
                          ["auto[0:1]", "auto[4:5]", "auto[6:7]"]),
    "automatic_signed": ("coverpoint b { option.auto_bin_max = 4; }", wide(4, 8, True)),
    "automatic_enumerated": ("coverpoint c;", ["auto[RED]", "auto[GREEN]", "auto[BLUE]"]),
    "automatic_wide": ("coverpoint w { option.auto_bin_max = 4; }", wide(4, 64)),
    "automatic_longint": ("coverpoint l { option.auto_bin_max = 2; }", wide(2, 64, True)),
    # Reals (19.5.1.1): an array of ranges of the interval that tolerates.
    "reals": ("coverpoint r { type_option.real_interval = 0.5; bins v[] = {[0.0:1.0], 7.5}; }",
              ["v[0.0:0.5)", "v[0.5:1.0]", "v[7.5]"]),
    # 19.6: crosses. A bin takes its tuples from the automatic ones.
    "cross_all": ("cross two, c;", [f"<{x},auto[{y}]>" for x in ("a", "b[2]", "b[3]")
                                for y in ("RED", "GREEN", "BLUE")]),
    "cross_own": ("cross two, c { bins mine = binsof(two.a); ignore_bins no = binsof(c) intersect "
                  "{BLUE} && binsof(two.b); }",
                  ["mine"] + [f"<b[{x}],auto[{y}]>" for x in (2, 3) for y in ("RED", "GREEN")]),
    # A bin of its own whose tuples are all excluded is no bin (19.6.2).
    "cross_empty": ("cross two, c { ignore_bins no = binsof(two.a); bins none = binsof(two.a); "
                    "bins some = binsof(two.b) && binsof(c) intersect {BLUE}; }",
                    ["some"] + [f"<b[{x}],auto[{y}]>" for x in (2, 3) for y in ("RED", "GREEN")]),
    "cross_three": ("cross two, half, c { ignore_bins no = binsof(c) intersect {[GREEN:BLUE]}; }",
                    [f"<{x},{y},auto[RED]>" for x in ("a", "b[2]", "b[3]")
                     for y in ("auto[0:3]", "auto[4:7]")]),
}
# What the crosses read.
POINTS = ("two: coverpoint u { bins a = {0}; bins b[] = {[2:3]}; }\n"
          "    half: coverpoint u { option.auto_bin_max = 2; }\n    c: coverpoint c;")
BODY = "\n".join(f"    {label}: {text}" for label, (text, _) in ITEMS.items())
DESIGN = f"""module top;
  typedef enum bit [1:0] {{RED, GREEN, BLUE}} color_t;
  covergroup cg with function sample({SAMPLE});
    {POINTS}
{BODY}
  endgroup
  cg g = new;
  initial g.sample(GREEN, 2, -1, 0.5, '1, -5, 100);
endmodule
"""
# Instances whose bins differ, merged by the names.
MERGED = """module top;
  covergroup cg(int hi) with function sample(bit [2:0] u);
    type_option.merge_instances = 1;
    x: coverpoint u { bins v[] = {[0:hi]}; bins last = {7}; }
  endgroup
  cg a = new(1), b = new(3);
  initial begin a.sample(0); a.sample(7); b.sample(1); b.sample(3); b.sample(7);
    $display("%.2f", cg::get_coverage()); end
endmodule
"""


def main():
    exe = str(Path(sys.argv[1]).resolve())
    runs = 0
    failures = []

    def expect(what, good, why=""):
        nonlocal runs
        runs += 1
        if not good:
            failures.append(f"{what}: {why}")

    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)

        def run(*args):
            return subprocess.run([exe, *args], cwd=work, capture_output=True, text=True,
                                  timeout=60)

        def save(name, text):
            (work / f"{name}.sv").write_text(text, encoding="utf-8")
            sir = run("--dump-sir=1", f"{name}.sv").stdout
            (work / f"{name}.sir").write_text(sir, encoding="utf-8")
            return sir

        def coverage(tier, *design):
            (work / "c.json").unlink(missing_ok=True)
            r = run(f"--tier={tier}", "--coverage=c.json", *design)
            file = work / "c.json"
            return r, json.loads(file.read_text(encoding="utf-8")) if file.exists() else None

        save("names", DESIGN)
        for tier in ("vm", "native"):
            for source in ("names.sv", "--load-sir=names.sir"):
                r, doc = coverage(tier, source)
                expect(f"{tier} {source}", r.returncode == 0 and doc, r.stderr[:300])
                names = {}
                for row in doc["points"] if doc else []:
                    names.setdefault(row["label"], []).append(row.get("name"))
                for label, (_, wanted) in ITEMS.items():
                    expect(f"{label} {tier} {source}", names.get(label) == wanted,
                           f"{names.get(label)}, not {wanted}")

        # The merging tool keeps the names, and takes no others for the same bin.
        file = work / "names.json"
        if coverage("vm", "names.sv")[1] is None:
            print("\n".join(failures))
            return True
        doc = json.loads((work / "c.json").read_text(encoding="utf-8"))
        other = copy.deepcopy(doc)
        other["points"][3]["name"] += "x"
        without = copy.deepcopy(doc)
        del without["points"][3]["name"]
        empty = copy.deepcopy(doc)
        empty["points"][3]["name"] = ""
        file.write_text(json.dumps(doc), encoding="utf-8")
        for what, second, code in (("the same", doc, 0), ("another name", other, 2),
                                   ("no name", without, 2), ("an empty name", empty, 2)):
            (work / "second.json").write_text(json.dumps(second), encoding="utf-8")
            r = subprocess.run([sys.executable, ROOT / "tools/merge_coverage.py", "-o", "out.json",
                                "names.json", "second.json"], cwd=work, capture_output=True,
                               text=True, timeout=60)
            expect(f"merging {what}", r.returncode == code, f"exit code {r.returncode}, {r.stderr}")
            if code == 0:
                out = json.loads((work / "out.json").read_text(encoding="utf-8"))
                expect("the names of a merged file",
                       [p.get("name") for p in out["points"]] == [p["name"] for p in doc["points"]])

        # Saved SIR: its names are read, and those that cannot be are refused.
        sir = save("merged", MERGED)
        group = re.compile(r'text\{text="bin names";\},(const\{id=\d+;\}),text\{text="v";\},'
                           r'(const\{id=\d+;\}),(const\{id=\d+;\}),(const\{id=\d+;\}),'
                           r'text\{text="last";\},(const\{id=\d+;\}),?')
        found = [m.groups() for m in group.finditer(sir)]
        expect("the names in SIR", len(found) == 2, f"{len(found)} groups")
        # Before the names there were none: only equal bins can be merged. Nor
        # can the bins of points with other labels, though their names agree.
        cannot = "invalid coverage definition"
        labels = iter(("x", "y"))
        forged = {
            "another label": (re.sub(r'text\{text="x";\}', lambda m: m[0].replace(
                '"x"', f'"{next(labels, "y")}"'), sir), 3, [], cannot),
        }
        forms = {
            "as saved": (lambda m: m[0], 0, ["80.00"], ""),
            "without names": (lambda m: "", 3, [], cannot),
        }
        if len(found) == 2:
            runs_, count, first, size, zero = found[0]
            whole = f'text{{text="bin names";}},{runs_},text{{text="v";}},{count},{first},{size},'
            last = f'text{{text="last";}},{zero},'
            bad = "coverage bin names must be those of all the bins"
            group_ = "invalid coverage bin group"
            # The runs of v have 2 names in the first instance and 4 in the other.
            fewer, more = count, found[1][1]
            forms |= {
                "a name less": (lambda m: m[0].replace(more, fewer), 2, [], bad),
                "a name more": (lambda m: m[0].replace(fewer, more) if m[2] == fewer else m[0], 2,
                                [], bad),
                "no runs": (lambda m: f'text{{text="bin names";}},{zero},', 2, [], group_),
                "an empty text": (lambda m: whole.replace('"v"', '""') + last, 2, [], group_),
                "numbers of no size": (lambda m: whole[:-len(size) - 1] + first + "," + last, 2,
                                       [], group_),
                "a count for the first number": (
                    lambda m: whole[:-len(first) - len(size) - 2] + f"{zero},{size}," + last,
                    2, [], group_),
                "names twice": (lambda m: m[0] + whole + last, 2, [], group_),
            }
        forged |= {what: (group.sub(edit, sir), *rest) for what, (edit, *rest) in forms.items()}
        for what, (forged_sir, code, wanted, text) in forged.items():
            (work / "forged.sir").write_text(forged_sir, encoding="utf-8")
            for tier in ("vm", "native"):
                r, doc = coverage(tier, "--load-sir=forged.sir")
                expect(f"SIR {what} {tier}", r.returncode == code and text in r.stderr and
                       r.stdout.splitlines() == wanted,
                       f"exit code {r.returncode}, {r.stdout.splitlines()}, {r.stderr[-200:]}")

    for failure in failures:
        print(failure)
    print(f"names of bins: {runs} runs, {len(failures)} failed")
    return bool(failures)


if __name__ == "__main__":
    sys.exit(main())
