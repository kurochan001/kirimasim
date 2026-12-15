#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the matrix of the assertion control tasks (IEEE 1800-2023 20.11;
ASSERTION_COVERAGE_SPEC, "Assertion control"; P5.4 slice 3).

Each cell is one kind of site (a concurrent, immediate or deferred assertion
of each directive, or a unique, unique0 or priority construct) placed at four
places of a small hierarchy, under one scenario of control calls. The
expected counts of the actions that ran, and the violation reports, come from
the model below, written from 20.11: a site's state (on, pass actions for
nonvacuous and vacuous successes, fail action, locked), which sites a call
reaches (types, directives, levels and list as $dumpvars counts them), and
when a site reads its state (UNSPECIFIED_BEHAVIOR L8: a concurrent attempt
keeps the action controls its site had when it started, amended 2026-12-15,
#194). The cells go to
tests/suite/proc.
"""
import argparse
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "tests/suite/proc"
PREFIX = "assert_control_"
CYCLES = 12
A = [1, 0, 1, 1, 0, 0, 1, 0, 1, 1, 0, 1]
B = [1, 1, 0, 1, 1, 0, 1, 1, 1, 0, 1, 1]
# The places of the sites: the instance, its offset in time units after the
# clock edge (for the violation reports), and its depth.
PLACES = [("top.u1", 1), ("top.u1.w", 2), ("top.u2", 3), ("top.u2.w", 4)]

ON, PASS, VACUOUS, FAIL, LOCKED = 1, 2, 4, 8, 16

# kind: (assertion type, directive, the site's text, how it decides)
KINDS = {
    "concurrent_assert": (1, 1, "  s: assert property (@(posedge clk) b |=> a) hit(1); else hit(0);",
                          "next"),
    "concurrent_assume": (1, 4, "  s: assume property (@(posedge clk) b |=> a) hit(1); else hit(0);",
                          "next"),
    "concurrent_cover": (1, 2, "  s: cover property (@(posedge clk) a) hit(1);", "cover"),
    "immediate_assert": (2, 1, "  always @(posedge clk) begin\n    s: assert (a) hit(1); else hit(0);\n"
                               "  end", "now"),
    "immediate_assume": (2, 4, "  always @(posedge clk) begin\n    s: assume (a) hit(1); else hit(0);\n"
                               "  end", "now"),
    "immediate_cover": (2, 2, "  always @(posedge clk) begin\n    s: cover (a) hit(1);\n  end", "cover"),
    "deferred_assert": (4, 1, "  always @(posedge clk) begin\n    s: assert #0 (a) hit(1); else hit(0);\n"
                              "  end", "now"),
    # A final action runs in Postponed, where it may not write (16.4.2): it
    # displays instead, at a time of its own.
    "final_assert": (8, 1, "  always @(posedge clk) begin\n    #K;\n    s: assert final (a) "
                           "$display(\"%0t %m pass\", $time);\n      else $display(\"%0t %m fail\", "
                           "$time);\n  end", "final"),
    "unique_case": (32, 0, "  always @(posedge clk) begin\n    #K;\n    unique case (a)\n      1'b1: ;\n"
                           "    endcase\n  end", "violation"),
    "unique0_if": (64, 0, "  always @(posedge clk) begin\n    #K;\n    unique0 if (a) n++;\n"
                          "    else if (b) n++;\n  end", "violation"),
    "priority_case": (128, 0, "  always @(posedge clk) begin\n    #K;\n    priority case (a)\n"
                              "      1'b1: ;\n    endcase\n  end", "violation"),
}
VIOLATION = {"unique_case": ("unique case", "no item matches", lambda a, b: not a),
             "unique0_if": ("unique0 if", "more than one condition is true", lambda a, b: a and b),
             "priority_case": ("priority case", "no item matches", lambda a, b: not a)}


def scenarios(kind):
    """The calls of each scenario: (clock cycle before which it runs, text)."""
    t, d, _, _ = KINDS[kind]
    out = {
        "off_on": [(2, "$assertoff;"), (6, "$asserton;")],
        "kill_on": [(2, "$assertkill;"), (6, "$asserton;")],
        "scope_level1": [(2, "$assertoff(1, top.u1);"), (6, "$asserton;")],
        "scope_all_levels": [(2, "$assertoff(0, top.u1);")],
        "design_level2": [(2, "$assertoff(2);"), (7, "$asserton(3);")],
        "pass_off_on": [(2, "$assertpassoff;"), (6, "$assertpasson;")],
        "fail_off_on": [(2, "$assertfailoff;"), (6, "$assertfailon;")],
        "vacuous": [(2, "$assertvacuousoff;"), (5, "$assertpassoff;"), (8, "$assertnonvacuouson;")],
        "lock": [(2, "$assertcontrol(1, 255, 7, 0, top.u1);"), (3, "$assertcontrol(4);"),
                 (6, "$assertcontrol(2, 255, 7, 0, top.u1);"), (7, "$assertcontrol(4);"),
                 (9, "$assertcontrol(3);")],
        "type_mask": [(2, f"$assertcontrol(4, {t});"), (4, "$assertcontrol(3);"),
                      (6, f"$assertcontrol(4, {255 & ~t});")],
        "directive_mask": [(2, f"$assertcontrol(4, 255, {d or 1});"), (4, "$assertcontrol(3);"),
                           (6, f"$assertcontrol(4, 255, {7 & ~d if d else 6});")],
        "kill_scope": [(3, "$assertcontrol(5, 255, 7, 0, top.u2);"), (8, "$assertcontrol(3);")],
        "invalid": [(2, "$assertcontrol(12);"), (4, "$assertcontrol(4, 255, 7, -1);")],
    }
    if d:
        out["label"] = [(2, "$assertoff(0, top.u1.w.s);"), (5, "$assertoff(0, top.u2.s);"),
                        (8, "$asserton(0, top.u1.w.s);")]
    return out


def parse(call):
    """A call as the model reads it: (control, types, directives, levels, list) or None."""
    name, _, rest = call.rstrip(";").partition("(")
    args = [a.strip() for a in rest.rstrip(")").split(",")] if rest else []
    short = {"$asserton": (3, 15), "$assertoff": (4, 15), "$assertkill": (5, 15),
             "$assertpasson": (6, 31), "$assertpassoff": (7, 31), "$assertfailon": (8, 31),
             "$assertfailoff": (9, 31), "$assertnonvacuouson": (10, 31),
             "$assertvacuousoff": (11, 31)}
    if name in short:
        control, types = short[name]
        values = [control, types, 7, int(args[0]) if args else 0]
        targets = args[1:]
    else:
        defaults = [None, 255, 7, 0]
        values = [int(args[i]) if i < len(args) else defaults[i] for i in range(4)]
        targets = args[4:]
    if not 1 <= values[0] <= 11 or values[3] < 0:
        return None
    return (*values, targets)


def reaches(site_path, site_type, site_dir, call):
    _, types, directives, levels, targets = call
    if not site_type & types or (site_dir and not site_dir & directives):
        return False
    place = site_path.rsplit(".", 1)[0] if site_path.endswith(".s") else site_path

    def within(root):
        if place != root and not place.startswith(root + "."):
            return False
        level = 1 + place.count(".") - root.count(".")
        return levels == 0 or level <= levels
    if not targets:
        return within("top")
    return any(t == site_path or (not t.endswith(".s") and within(t)) for t in targets)


def apply(state, killed, call, site_dir):
    control = call[0]
    if control == 2:
        return state & ~LOCKED
    if state & LOCKED or (site_dir == 0 and control >= 6):
        return state
    if control == 5:
        killed[0] = True
    return {1: state | LOCKED, 3: state | ON, 4: state & ~ON, 5: state & ~ON,
            6: state | PASS | VACUOUS, 7: state & ~(PASS | VACUOUS), 8: state | FAIL,
            9: state & ~FAIL, 10: state | PASS, 11: state & ~VACUOUS}[control]


def model(kind, calls):
    """Per place: passes and fails that ran, and the cycles of the violation reports."""
    site_type, site_dir, _, how = KINDS[kind]
    result = {}
    for place, _ in PLACES:
        path = place + ".s" if site_dir else place
        state, passes, fails, reports = ON | PASS | VACUOUS | FAIL, 0, 0, []
        pending, started = False, 0
        for cycle in range(CYCLES):
            for at, text in calls:
                call = parse(text)
                if at == cycle and call and reaches(path, site_type, site_dir, call):
                    killed = [False]
                    state = apply(state, killed, call, site_dir)
                    pending = pending and not killed[0]
            a, b = A[cycle], B[cycle]
            if how == "next":
                if pending:
                    if a and started & PASS:
                        passes += 1
                    elif not a and started & FAIL:
                        fails += 1
                pending = False
                if state & ON:
                    if b:
                        pending, started = True, state
                    elif state & VACUOUS:
                        passes += 1
            elif how == "violation":
                if state & ON and VIOLATION[kind][2](a, b):
                    reports.append(cycle)
            elif how == "final":
                if state & ON and state & (PASS if a else FAIL):
                    reports.append((cycle, "pass" if a else "fail"))
            elif state & ON:
                if a and state & PASS:
                    passes += 1
                elif not a and how == "now" and state & FAIL:
                    fails += 1
        result[place] = (passes, fails, reports)
    return result


def design(name, kind, scenario, calls):
    _, _, site, how = KINDS[kind]
    header = ["/*", f":name: {name}",
              f":description: the assertion control tasks on a {kind.replace('_', ' ')} "
              f"({scenario.replace('_', ' ')})",
              ":tags: proc assert", ":type: simulation", ":lrm: 1800-2023 20.11 16.14.8 12.4.2",
              ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
              ":generator: gen_assertion_control_matrix.py@2", ":top_module: top",
              f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr", "*/"]
    unit = ["  int passes, fails, n;",
            "  function void hit(bit pass);", "    if (pass) passes++;", "    else fails++;",
            "  endfunction", site]
    body = ["module leaf #(int K = 0) (input bit clk, a, b);", *unit, "endmodule", "",
            "module mid #(int K = 0) (input bit clk, a, b);", *unit,
            "  leaf #(K + 1) w(clk, a, b);", "endmodule", "",
            "module top;", "  bit clk, a, b;", "  mid #(1) u1(clk, a, b);", "  mid #(3) u2(clk, a, b);",
            "  initial begin",
            f"    automatic bit [1:0] trace [{CYCLES}] = '{{"
            + ", ".join(f"2'b{x}{y}" for x, y in zip(A, B)) + "};",
            "    foreach (trace[i]) begin", "      {a, b} = trace[i];",
            "      #5 clk = 1;", "      #5 clk = 0;", "    end"]
    if how in ("next", "now", "cover"):
        for place, _ in PLACES:
            body.append(f'    $display("{place}.s %0d %0d", {place[4:]}.passes, {place[4:]}.fails);')
    body.append("  end")
    body.append("  initial begin")
    last = 0
    for at, text in calls:
        body.append(f"    #{10 * at + 2 - last} {text}")
        last = 10 * at + 2
    body += ["  end", "endmodule"]
    text = "\n".join(header + body) + "\n"
    return text, text.split("\n")


def expected(name, kind, calls, lines):
    result = model(kind, calls)
    _, _, _, how = KINDS[kind]
    if how == "final":
        shown = sorted((10 * cycle + 5 + offset, f"{10 * cycle + 5 + offset} {place}.s {what}")
                       for place, offset in PLACES for cycle, what in result[place][2])
        stdout = "".join(line + "\n" for _, line in shown)
    elif how == "violation":
        stdout = ""
    else:
        stdout = "".join(f"{place}.s {result[place][0]} {result[place][1]}\n"
                         for place, _ in PLACES)
    stderr = []
    for at, text in calls:
        if parse(text) is None:
            number = next(i for i, line in enumerate(lines, 1) if line.endswith(" " + text))
            column = lines[number - 1].index("$") + 1
            reason = ("control_type 12 is not a value of 1 to 11" if "(12)" in text else
                      "an argument is negative, too large or has x or z bits")
            stderr.append((10 * at + 2, f"{name}.sv:{number}:{column}: warning: $assertcontrol: "
                                        f"{reason}; the call has no effect"))
    if how == "violation":
        construct, content, _ = VIOLATION[kind]
        # The construct's line in leaf (written first) and in mid.
        leaf, mid = [i for i, line in enumerate(lines, 1)
                     if line.strip().startswith(construct.split()[0] + " ")]
        for place, offset in PLACES:
            number = leaf if place.endswith(".w") else mid
            for cycle in result[place][2]:
                time = 10 * cycle + 5 + offset
                stderr.append((time, f"{name}.sv:{number}: warning: {construct} violation: "
                                     f"{content} [{place} @ {time}ns]"))
    stderr.sort(key=lambda e: e[0])
    return stdout, "".join(line + "\n" for _, line in stderr)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    files = {}
    for kind in KINDS:
        for scenario, calls in scenarios(kind).items():
            name = f"{PREFIX}{kind}_{scenario}"
            text, lines = design(name, kind, scenario, calls)
            stdout, stderr = expected(name, kind, calls, lines)
            files[name + ".sv"] = text
            files[name + ".expected"] = stdout
            files[name + ".stderr"] = stderr
    stale = {f.name for f in OUT.glob(PREFIX + "*")} - files.keys()
    for name, text in files.items():
        path = OUT / name
        if not path.exists() or path.read_text() != text:
            if args.check:
                stale.add(name)
            else:
                path.write_text(text)
    for name in sorted(stale):
        if args.check:
            print("out of date:", name)
        elif (OUT / name).exists():
            (OUT / name).unlink()
    return int(args.check and bool(stale))


if __name__ == "__main__":
    raise SystemExit(main())
