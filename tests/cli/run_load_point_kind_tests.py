#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The kinds of nets (IEEE 1800-2023 23.3.3.7), the drivers on both sides of a port (23.3.3.1) and
the reach of a force (10.6.2, SCHEDULER_SPEC 14.4) through ports of whole nets, ports of parts and
ports that may take delays (--vpi-delays, $sdf_annotate; 32.4.4).

A net goes through ports to one of another kind, over: the direction and the number of ports,
whether the last port or the first takes a bit of a vector, the kind of the innermost net, a driver
inside, and the net that is forced, if any. Each design has every forced net of one choice of the
others. Three rules hold for all of them:

- with no delay written, --vpi-delays changes no value;
- before it runs, a force statement changes no value;
- a bit that goes through a port of a part has the values of a net that goes through whole.

Only the charge of a trireg does not show before a port of a part that a force keeps apart, a port
of a part with drivers on both sides passes a force on as a switch does (SIR_SPEC 3.5), and a z that
is forced before a port of a part gives way there to the pull or supply of a net further in."""
import argparse
import concurrent.futures
from pathlib import Path
import subprocess
import tempfile

PULLS = ("tri0", "tri1", "supply0", "supply1")
KINDS = ("wire", "tri0", "tri1", "supply0", "supply1", "wand", "wor", "triand", "trior", "trireg")
# The level, from the innermost, whose port takes a bit of the vector before it.
SELECTS = ("none", "inner", "outer")
DRIVERS = {"none": "", "z": "  assign p = 1'bz;\n", "value": "  assign (pull1, pull0) p = 1'b1;\n"}
PAIRS = (("z", "z"), ("0", "z"), ("1", "1"), ("0", "1"))


def design(direction, levels, select, kind, driver):
    text = [f"module last({direction} {kind} p);\n{DRIVERS[driver]}endmodule\n"]
    chosen = {"none": levels, "inner": 0, "outer": levels - 1}[select]
    child, widths = "last", [1]
    for level in range(levels):
        # The net that this level's module has as its port; the top is the last level.
        widths.append(2 if level >= chosen else 1)
        port = f"{direction} wire {'[1:0] ' if widths[-1] == 2 else ''}p"
        actual = "p[0]" if widths[-1] != widths[-2] else "p"
        if level < levels - 1:
            text.append(f"module m{level}({port});\n  {child} l({actual});\nendmodule\n")
            child = f"m{level}"
    width = widths[-1]
    actual = "w[0]" if widths[-1] != widths[-2] else "w"
    nets = ["w", *("u" + ".l" * k + ".p" for k in range(levels))]
    bits = list(reversed(widths))
    show = f"""$display("%m %3t {' '.join('%b' for _ in nets)}", $time, {', '.join(nets)});"""
    each = [f"a = {{{width}{{1'b{a}}}}}; b = {{{width}{{1'b{b}}}}}; #1 {show}" for a, b in PAIRS]
    for number, forced in enumerate([None, *nets]):
        body = [*each]
        if forced is not None:
            for value in "10z":
                body += [f"force {forced} = {{{bits[number - 1]}{{1'b{value}}}}};", *each]
            body += [f"release {forced};", *each]
        text.append(f"module f{number};\n  reg [{width - 1}:0] a = 0, b = 0;\n"
                    f"  wire [{width - 1}:0] w;\n  {child} u({actual});\n"
                    "  assign w = a;\n  assign w = b;\n  initial begin\n    "
                    + "\n    ".join(body) + "\n  end\nendmodule\n")
    text.append("module top;\n" + "".join(f"  f{n} f{n}();\n" for n in range(len(nets) + 1))
                + "endmodule\n")
    return "".join(text), (len(nets) + 1) * 4 + len(nets) * 16


def check(exe, root, tier, case):
    """What is wrong, and the lines without the option, each with the bit that all nets have."""
    text, lines = design(*case)
    name = "_".join(map(str, case))
    source = root / f"{name}.sv"
    source.write_text(text)
    outputs = []
    for option in ([], ["--vpi-delays"]):
        p = subprocess.run([exe, f"--tier={tier}", "--top=top", *option, str(source)], cwd=root,
                           capture_output=True, text=True, timeout=300, check=False)
        if p.returncode != 0 or p.stdout.count("\n") != lines:
            return f"{name} {option}: exit code {p.returncode}\n{p.stderr[-600:]}", []
        outputs.append(sorted(p.stdout.splitlines()))
        before = {}
        for line in outputs[-1]:
            module, time, values = line.split(maxsplit=2)
            if int(time) <= len(PAIRS):
                before.setdefault(module, []).append(values)
        if len(set(map(tuple, before.values()))) != 1 and not charge(case):
            return f"{name} {option}: a force statement changes values before it runs\n{before}", []
    wrong = [f"  {a} | {b}" for a, b in zip(*outputs) if a != b]
    split = [line.split() for line in outputs[0]]
    kept = [" ".join([*words[:2], *(value[-1] for value in words[2:])]) for words in split]
    return (f"{name}: {len(wrong)} lines\n" + "\n".join(wrong[:4]) if wrong else ""), kept


def forced_at(time):
    return len(PAIRS) < time <= 4 * len(PAIRS)


def like_whole(case, lines):
    """What a net that goes through whole shows, as the bits of `case` have it."""
    result = []
    for line in lines:
        module, time, *values = line.split()
        if (case[2] == "outer" and case[3] in PULLS and module == "top.f1"
                and 3 * len(PAIRS) < int(time) <= 4 * len(PAIRS)):
            values[1:] = [values[-1]] * (len(values) - 1)
        result.append(" ".join([module, time, *values]))
    return result


def charge(case):
    _, _, select, kind, _ = case
    return select != "none" and kind == "trireg"


def extra_drivers(exe, root, tier, only):
    # 23.3.3.1: only another driver on w makes the force reach back
    # through the output port. Either end of a switch can drive w,
    # but the control input of a conditional switch only reads w.
    drivers = {
        "none": "wire w;",
        "initializer": "wire w = 1'b1;",
        "assign": "wire w; assign w = 1'b1;",
        "gate": "wire w; buf (w, 1'b1);",
        "switch_left": "wire w, a = 1'b1; tran (w, a);",
        "switch_right": "wire w, a = 1'b1; tran (a, w);",
        "alias": "wire w, a = 1'b1; alias w = a;",
        "inout": "wire w; other v(w);",
        "path": "wire w;",
        "part": "input wire w;",
    }
    for gate in ("tranif0", "tranif1", "rtranif0", "rtranif1"):
        drivers[f"control_{gate}"] = f"wire w, a = 1'b1, b; {gate} (a, b, w);"
    for name, decl in drivers.items():
        if only not in "extra_driver_" + name:
            continue
        part = name == "part"
        path = name == "path"
        body = ("buf (p, i); specify (i => p) = 1; endspecify" if path else "assign p = 1'b0;")
        source = root / f"extra_driver_{name}.sv"
        source.write_text(f"""module source(input wire i, output wire p);
  {body}
endmodule
module other(inout wire a);
  assign a = 1'b1;
endmodule
module sink{'(w)' if part else ''};
  {decl}
  logic d = 0;
  source u(d, w);
  initial begin
    #3 $display("%b%b", w, u.p);
    force w = 1'b1;
    #3 $display("%b%b", w, u.p);
    release w;
    #3 $display("%b%b", w, u.p);
  end
endmodule
module top;
  wire [1:0] pair = 2'b01;
  sink s({'pair[0]' if part else ''});
endmodule
""")
        reads = name == "none" or name.startswith("control_")
        want = "00\n10\n00\n" if reads else "xx\n11\nxx\n"
        # An output with a module path stays one net with w (SIR_SPEC 3.5).
        if path:
            want = "00\n11\n00\n"
        for option in ([], ["--vpi-delays"]):
            done = subprocess.run([exe, f"--tier={tier}", "--top=top", *option, str(source)],
                                  cwd=root, capture_output=True, text=True, timeout=300)
            assert done.returncode == 0 and done.stdout == want, (name, option, done)
        yield name


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--kirimasim", required=True)
    ap.add_argument("--tier", default="vm")
    ap.add_argument("--only", default="")
    ap.add_argument("--jobs", type=int, default=4)
    args = ap.parse_args()
    exe = str(Path(args.kirimasim).resolve())
    cases = [(direction, levels, select, kind, driver)
             for direction in ("input", "output") for levels in (1, 2, 3) for select in SELECTS
             for kind in KINDS for driver in DRIVERS
             if (levels > 1 or select != "outer") and (driver == "none" or levels == 2)
             and (levels < 3 or direction == "input")]
    cases = [c for c in cases if args.only in "_".join(map(str, c))]
    with tempfile.TemporaryDirectory() as tmp:
        extra = list(extra_drivers(exe, Path(tmp).resolve(), args.tier, args.only))
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            results = dict(zip(cases, pool.map(
                lambda c: check(exe, Path(tmp).resolve(), args.tier, c), cases)))
    failures = [text for text, _ in results.values() if text]
    for case, (_, lines) in results.items():
        direction, levels, select, kind, driver = case
        whole = like_whole(
            case, results.get((direction, levels, "none", kind, driver), ("", []))[1])
        if select == "none" or charge(case) or not whole or not lines:
            continue
        both = driver != "none" or direction == "output"
        wrong = [f"  {a} | {b}" for a, b in zip(whole, lines) if a != b
                 and not (both and forced_at(int(a.split()[1])))]
        if wrong:
            failures.append(f"{'_'.join(map(str, case))}: {len(wrong)} lines unlike whole nets\n"
                            + "\n".join(wrong[:4]))
    print("\n".join(failures[:20]))
    print(f"load points and kinds: {len(cases) + len(extra)} designs, {len(failures)} failures")
    return bool(failures) or not (cases or extra)


if __name__ == "__main__":
    raise SystemExit(main())
