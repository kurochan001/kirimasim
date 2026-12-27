#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the matrix of block events and strobed samples of covergroups.

IEEE 1800-2023 19.3 and 19.7.1. Each sample prints the value that it takes,
so that a design shows when a covergroup samples, how often and in what order.

Block events: the kind of the body x begin, end or both x where the
declarations stand x the way in which control leaves the body. The body runs
twice: the first time it leaves early, by that way, after it has set `seen` to
2, and the second time it runs to its end and sets it to 3.

Strobe: the clocking event x its container x with or without `iff`.
"""
import argparse
from itertools import product
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIX = "covergroup_event_"

EVENTS = {"begin": ("begin",), "end": ("end",), "both": ("begin", "end")}
# The ways to leave each kind of body before its end.
BODIES = {
    "block": ("break", "continue", "return", "disable"),
    "task": ("return", "disable"),
    "automatic_task": ("return", "disable"),
    "function": ("return", "return_inner"),
    "fork_join": ("disable",),
    "fork_join_any": ("disable",),
    "fork_join_none": (),
}


def indent(text, by):
    return "\n".join(" " * by + line if line else line for line in text.splitlines())


def body(kind, way):
    """The declarations and the call of a body named `job`."""
    if kind == "block":
        leave = {"break": "break;", "continue": "continue;", "return": "return;",
                 "disable": "disable job;"}[way]
        block = ("begin : job\n  int start;\n  start = seen;\n  seen = 2;\n"
                 f"  if (early) {leave}\n  seen = start + 2;\nend")
        if way in ("break", "continue"):
            block = f"repeat (1) {block}"
        return f"task run(bit early);\n{indent(block, 2)}\nendtask\n", "run"
    if kind in ("task", "automatic_task"):
        life = "automatic " if kind == "automatic_task" else ""
        leave = "return;" if way == "return" else "disable job;"
        return (f"task {life}job(bit early);\n  int start;\n  start = seen;\n  seen = 2;\n"
                f"  if (early) {leave}\n  #1 seen = start + 2;\nendtask\n"), "job"
    if kind == "function":
        leave = ("return 0;" if way == "return"
                 else "begin : inner\n    for (int i = 0; i < 2; i++) return i;\n  end")
        return ("function int job(bit early);\n  int start;\n  start = seen;\n  seen = 2;\n"
                f"  if (early) {leave}\n  seen = start + 2;\n  return 1;\nendfunction\n"), "job"
    join = kind.removeprefix("fork_")
    leave = "    if (early) disable job;\n" if way else ""
    if join == "join":
        first, second = "  begin\n    #1 seen = 2;\n" + leave + "  end\n", "  #2 seen = 3;\n"
    else:
        first, second = "  begin\n    #1 seen = 2;\n" + leave + "    seen = 3;\n  end\n", "  #4;\n"
    return f"task run(bit early);\n  fork : job\n{indent(first + second, 2)}\n  {join}\nendtask\n", "run"


def samples(kind, way, parts):
    """What the two runs sample: `seen` is 1 before each of them."""
    text = []
    for early in (True, False):
        early = early and way is not None
        got = ["1"] if "begin" in parts else []
        if "end" in parts and not (early and way == "disable"):
            # The parent of a join_none goes on before a branch runs.
            got.append("1" if kind == "fork_join_none" else "2" if early else "3")
        text.append(" ".join([str(early * 1), *got]))
    return text


def block_design(scope, kind, way, event):
    declarations, call = body(kind, way)
    route = {"block": "run.job"}.get(kind, "run.job" if kind.startswith("fork") else "job")
    names = " or ".join(f"{part} {route}" for part in EVENTS[event])
    common = "int seen;\n"
    note = ("function int note(int value);\n  $write(\" %0d\", value);\n  return value;\n"
            "endfunction\n")
    group = (f"covergroup watch @@({names});\n  point: coverpoint note(seen) "
             "{ bins values[] = {[0:3]}; }\nendgroup\n")
    runs = ("seen = 1;\n$write(\"1\");\nCALL1\n#5 $write(\"\\n0\");\nseen = 1;\nCALL0\n"
            "#5 $write(\"\\n\");\n")
    if way is None:
        runs = runs.replace("$write(\"1\");", "$write(\"0\");")
    lines = samples(kind, way, EVENTS[event])

    def calls(first="", second=""):
        """The stimulus with its two calls, through these receivers."""
        wrap = "void'({}{}({}));" if kind == "function" else "{}{}({});"
        return (runs.replace("CALL1", wrap.format(first, call, 1))
                .replace("CALL0", wrap.format(second, call, 0)))

    if scope == "class":
        # The calls of another object do not count.
        text = ("class box;\n" + indent(common + note + group + declarations, 2) +
                "\n  function new;\n    watch = new;\n  endfunction\nendclass\n"
                "module top;\n  box own = new, other = new;\n  initial begin\n" +
                indent(calls("own.", "own.").replace("seen", "own.seen"), 4) +
                "\n  end\nendmodule\n")
        return text, lines
    if scope == "outside":
        # A covergroup of the module names the method: every object counts.
        group = group.replace(f" {route}", f" box::{route}").replace("note(seen)", "note(box::seen)")
        text = ("class box;\n  static " + common + indent(declarations, 2) + "\nendclass\n"
                "module top;\n" + indent(note + group, 2) +
                "\n  watch group = new;\n  box one = new, two = new;\n  initial begin\n" +
                indent(calls("one.", "two.").replace("seen", "box::seen"), 4) +
                "\n  end\nendmodule\n")
        return text, lines
    inner = (indent(common + note + declarations + group, 2) +
             "\n  watch group = new;\n  initial begin\n" + indent(calls(), 4) +
             "\n  end\n")
    if scope == "interface":
        return f"interface bus;\n{inner}endinterface\nmodule top;\n  bus b();\nendmodule\n", lines
    return f"module top;\n{inner}endmodule\n", lines


def strobe_design(scope, trigger, guarded):
    guard = " iff (gate)" if guarded else ""
    event = {"posedge": f"@(posedge clk{guard})", "change": f"@(clk{guard})",
             "named": f"@(hit{guard})"}[trigger]
    declarations = f"""bit clk, gate;
event hit;
int seen;
function int note(int value);
  $write(" %0d", value);
  return value;
endfunction
covergroup watch {event};
  type_option.strobe = 1;
  point: coverpoint note(seen) {{ bins values[] = {{[0:9]}}; }}
endgroup
"""
    fire = {"posedge": "clk = 1; clk = 0;", "change": "clk = !clk;", "named": "-> hit;"}[trigger]
    group = "measure" if scope != "class" else "watch"
    # Two events in one time step take one sample, of the last value. The gate
    # is read at the event; sample() is not delayed.
    runs = f"""gate = 1;
seen = 1; {fire} seen = 2; #0 {fire} seen = 3;
#1 $write("\\n");
seen = 4; {fire} gate = 0; seen = 5;
#1 $write("\\n");
seen = 6; {fire} gate = 1; seen = 7;
#1 $write("\\n");
seen = 8; {group}.sample(); seen = 9;
#1 $write("\\n");
"""
    lines = [" 3", " 5", "" if guarded else " 7", " 8"]
    if scope == "class":
        text = ("class box;\n" + indent(declarations, 2) +
                "\n  function new;\n    watch = new;\n  endfunction\n  task run;\n" +
                indent(runs, 4) + "\n  endtask\nendclass\nmodule top;\n  box own = new;\n"
                "  initial own.run();\nendmodule\n")
        return text, lines
    inner = (indent(declarations, 2) + "\n  watch measure = new;\n  initial begin\n" +
             indent(runs, 4) + "\n  end\n")
    if scope == "interface":
        return f"interface bus;\n{inner}endinterface\nmodule top;\n  bus b();\nendmodule\n", lines
    return f"module top;\n{inner}endmodule\n", lines


def files():
    result = {}

    def add(name, about, clause, design):
        text, lines = design
        name = PREFIX + name
        header = ["/*", f":name: {name}", f":description: {about}", ":tags: proc coverage",
                  ":type: simulation", f":lrm: {clause}", ":oracle: spec", ":spec_check: ai",
                  ":fourstate: no", ":nondeterministic: no",
                  ":generator: gen_covergroup_event_matrix.py@1", ":top_module: top",
                  f":expected_stdout: @{name}.expected", "*/"]
        result[name + ".sv"] = "\n".join(header) + "\n" + text
        result[name + ".expected"] = "\n".join(lines) + "\n"

    for kind, ways in BODIES.items():
        for way, event, scope in product(ways or (None,), EVENTS,
                                         ("module", "interface", "class", "outside")):
            method = kind in ("task", "automatic_task", "function")
            if scope in ("class", "outside") and (not method or way == "disable"):
                continue  # only a method is named there, and nothing disables it
            if scope in ("class", "outside") and kind == "automatic_task":
                continue  # a method is always automatic
            label = f"{scope}_{kind}_{way or 'runs'}_{event}"
            add(label, f"samples at the {' and '.join(EVENTS[event])} of a {kind.replace('_', ' ')} ({scope})",
                "1800-2023 19.3", block_design(scope, kind, way, event))
    for scope, trigger, guarded in product(("module", "interface", "class"),
                                           ("posedge", "change", "named"), (False, True)):
        add(f"strobe_{scope}_{trigger}_{'iff' if guarded else 'plain'}",
            f"a strobed covergroup in a {scope} samples once in a time step",
            "1800-2023 19.3 19.7.1", strobe_design(scope, trigger, guarded))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--out", type=Path, default=OUT)
    arguments = parser.parse_args()
    expected = files()
    stale = {p.name for p in arguments.out.glob(PREFIX + "*")} - expected.keys()
    for name, data in expected.items():
        path = arguments.out / name
        if not path.exists() or path.read_text() != data:
            if arguments.check:
                stale.add(name)
            else:
                path.write_text(data)
    for name in sorted(stale):
        if arguments.check:
            print("out of date:", name)
        else:
            (arguments.out / name).unlink()
    return int(arguments.check and bool(stale))


if __name__ == "__main__":
    raise SystemExit(main())
