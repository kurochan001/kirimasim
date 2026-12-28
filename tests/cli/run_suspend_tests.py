#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""--stop=suspend (IEEE 1800-2023 20.2; SCHEDULER_SPEC.md 16.2, CLI.md 2.2): $stop
suspends the run at the call until a command on the standard input goes on or ends it.

A matrix of the place of $stop by the commands, on both tiers and from saved SIR, with
two stops in each run; the order of the output and the commands; a design that reads
the same standard input; the prompt on a terminal; the wait and --max-wall-time; and what
a VPI application hears (38.36.3) and asks for meanwhile."""
import argparse
import concurrent.futures
import json
import os
from pathlib import Path
import pty
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]
SUSPEND = "--stop=suspend"
TIERS = {"vm": ["--tier=vm"], "native": ["--tier=native"]}
BODY = '$display("a%0d", $time); $stop({0}); $display("b%0d", $time);'
PLACES = {
    "initial": "initial begin #1; {s} #1; {s} end",
    "static_task": "task t; {s} endtask initial begin #1 t(); #1 t(); end",
    "automatic_task": "task automatic t; {s} endtask initial begin #1 t(); #1 t(); end",
    "waiting_task": "task automatic t; #1; {s} endtask initial begin t(); t(); end",
    "function": "function void f; {s} endfunction initial begin #1 f(); #1 f(); end",
    "method": "class c; task run; {s} endtask endclass c o = new;\n"
              "  initial begin #1 o.run(); #1 o.run(); end",
    "fork": "initial begin #1; fork begin {s} end join #1; fork begin {s} end join end",
    "generate": "if (1) begin : g initial begin #1; {s} #1; {s} end end",
    "clocked": "bit clk; always #1 clk = ~clk;\n"
               "  int n; always @(clk) if (n < 2) begin n++; {s} end else $finish(0);",
}
FIRST, SECOND = ["a1"], ["b1", "a2"]
# The commands: (the standard input, what the run prints between its first line and that of
# `final`, whether it ends by $stop, the lines that are no commands).
COMMANDS = {
    "continue": ("continue\ncontinue\n", [*SECOND, "b2"], False, 0),
    "short": ("c\n  c \t\r\n", [*SECOND, "b2"], False, 0),
    "blank_lines": ("\n\ncontinue\n \ncontinue\n", [*SECOND, "b2"], False, 0),
    "finish_first": ("finish\n", [], True, 0),
    "finish_second": ("continue\nf\n", SECOND, True, 0),
    "no_input": ("", [], True, 0),
    "input_ends": ("continue\n", SECOND, True, 0),
    "no_newline": ("continue\ncontinue", [*SECOND, "b2"], False, 0),
    "unknown": ("go\ncontinue\nCONTINUE\ncontinue now\ncontinue\n", [*SECOND, "b2"], False, 3),
}


def run(exe, words, cwd, text=""):
    return subprocess.run([exe, *words], cwd=cwd, input=text, capture_output=True, text=True,
                          timeout=120, check=False)


def design(place, level):
    text = PLACES[place].replace("{s}", BODY.format(level))
    return f'module top;\n  {text}\n  final $display("end");\nendmodule\n'


def place_case(exe, root, tier, place, command, level, saved):
    """What is wrong with one run, or an empty string."""
    name = f"{tier}_{place}_{command}_{level}{'_sir' if saved else ''}"
    work = root / name
    work.mkdir()
    (work / "t.sv").write_text(design(place, level))
    source = "t.sv"
    if saved:
        made = run(exe, ["--dump-sir=1", "t.sv"], work)
        if made.returncode != 0:
            return f"{name}: --dump-sir=1 ended with {made.returncode}\n{made.stderr}"
        (work / "t.sir").write_text(made.stdout)
        source = "--load-sir=t.sir"
    text, printed, stops, unknown = COMMANDS[command]
    p = run(exe, [*TIERS[tier], SUSPEND, "--stats=json", source], work, text)
    lines = p.stdout.splitlines()
    want = [*FIRST, *printed, "end"]
    reason = "stop" if stops else "finish" if place == "clocked" else "quiescent"
    calls = 2 if "a2" in printed else 1
    try:
        counts = json.loads(lines[-1])
    except (ValueError, IndexError):
        counts = {}
    problems = []
    if p.returncode != 0 or lines[:-1] != want:
        problems.append(f"exit code {p.returncode}, expected {want}")
    if counts.get("sim.end_reason") != reason:
        problems.append(f"the reason is {counts.get('sim.end_reason')}, not {reason}")
    if p.stderr.count("$stop at ") != (calls if level else 0):
        problems.append("the reports of the calls")
    if p.stderr.count("is no command of a suspended run") != unknown:
        problems.append("the reports of the unknown commands")
    if p.stderr.count("kirimasim: info: statistics ") != (1 if level == 2 else 0):
        problems.append("the statistics")
    if "kirimasim> " in p.stderr:
        problems.append("a prompt with no terminal")
    return f"{name}: {'; '.join(problems)}\n{p.stdout}{p.stderr}" if problems else ""


def matrix():
    for tier in TIERS:
        for place in PLACES:
            for command in COMMANDS:
                yield tier, place, command, 1, False
            yield tier, place, "continue", 1, True
        for level in (0, 2):
            for command in COMMANDS:
                yield tier, "initial", command, level, False


def output_comes_first(exe, root):
    """What the design has printed is there before the command is given, on standard output."""
    (root / "order.sv").write_text(design("initial", 0))
    p = subprocess.Popen([exe, SUSPEND, "order.sv"], cwd=root, stdin=subprocess.PIPE,
                         stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    seen = [p.stdout.readline()]
    p.stdin.write("continue\n")
    p.stdin.flush()
    seen += [p.stdout.readline(), p.stdout.readline()]
    p.stdin.write("finish\n")
    p.stdin.close()
    seen.append(p.stdout.read())
    p.wait(timeout=60)
    want = ["a1\n", "b1\n", "a2\n", "end\n"]
    return "" if seen == want else f"output before the command: {seen}"


def shared_input(exe, root):
    """The design's STDIN is the same stream: each takes its lines in turn (21.3.4)."""
    (root / "shared.sv").write_text('''module top;
  string s;
  initial begin
    void'($fgets(s, 32'h8000_0000)); $write("1 %s", s);
    $stop(0);
    void'($fgets(s, 32'h8000_0000)); $write("2 %s", s);
    $stop(0);
    $display("last");
  end
endmodule
''')
    p = run(exe, [SUSPEND, "shared.sv"], root, "one\ncontinue\ntwo\ncontinue\nthree\n")
    return "" if p.returncode == 0 and p.stdout == "1 one\n2 two\nlast\n" else \
        f"shared input: {p.returncode}\n{p.stdout}{p.stderr}"


def prompt(exe, root):
    """On a terminal each command is asked for."""
    (root / "prompt.sv").write_text(design("initial", 1))
    ours, theirs = pty.openpty()
    p = subprocess.Popen([exe, SUSPEND, "prompt.sv"], cwd=root, stdin=theirs,
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    os.close(theirs)
    os.write(ours, b"what\ncontinue\ncontinue\n")
    out, err = p.communicate(timeout=60)
    os.close(ours)
    good = p.returncode == 0 and out == "a1\nb1\na2\nb2\nend\n" and err.count("kirimasim> ") == 3
    return "" if good else f"prompt: {p.returncode}\n{out}{err}"


def wall_time(exe, root):
    """The wait is no part of --max-wall-time."""
    (root / "wall.sv").write_text('module top; initial begin $stop(0); #1; '
                                  'for (int i = 0; i < 20; i++) #1; $display("done"); end endmodule\n')
    p = subprocess.Popen([exe, SUSPEND, "--max-wall-time=2", "wall.sv"], cwd=root,
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                         text=True)
    time.sleep(4)
    out, err = p.communicate("continue\n", timeout=60)
    return "" if p.returncode == 0 and out == "done\n" else f"wall time: {p.returncode}\n{out}{err}"


def refused(exe, root):
    (root / "race.sv").write_text(design("initial", 0))
    p = run(exe, [SUSPEND, "--race-check=2", "race.sv"], root)
    good = p.returncode == 2 and not p.stdout and "--stop=suspend requires a single simulation" in p.stderr
    return "" if good else f"race exploration: {p.returncode}\n{p.stdout}{p.stderr}"


# (the plusargs, the commands, the output, the reason for the end)
HEARD = [
    ([], "continue\ncontinue\n", "s\nenter at 1\nexit at 1\nt\nenter at 2\nexit at 2\nasked 1\nu\n",
     "quiescent"),
    ([], "continue\nfinish\n", "s\nenter at 1\nexit at 1\nt\nenter at 2\nexit at 2\nasked 1\n", "stop"),
    ([], "finish\n", "s\nenter at 1\nexit at 1\n", "stop"),
    (["+stop_in_enter"], "continue\ncontinue\n",
     "s\nenter at 1\nexit at 1\nt\nenter at 2\nexit at 2\nasked 1\nu\n", "quiescent"),
    (["+finish_in_enter"], "continue\ncontinue\n", "s\nenter at 1\nexit at 1\n", "finish"),
    (["+finish_in_exit"], "continue\ncontinue\n", "s\nenter at 1\nexit at 1\n", "finish"),
    (["+finish_in_exit"], "finish\n", "s\nenter at 1\nexit at 1\n", "finish"),
]


def application(exe, root, plugin, case, stop):
    """What the application hears; with another --stop it hears nothing."""
    plus, text, want, reason = case
    if stop != "suspend":
        want = {"finish": "s\n", "ignore": "s\nt\nasked 1\nu\n"}[stop]
        reason = {"finish": "stop", "ignore": "quiescent"}[stop]
    p = run(exe, [f"--stop={stop}", f"--vpi={plugin}", "--stats=json", *plus, "heard.sv"], root, text)
    body, _, last = p.stdout.rstrip("\n").rpartition("\n")
    good = p.returncode == 0 and body + "\n" == want and \
        json.loads(last or "{}").get("sim.end_reason") == reason
    return "" if good else f"application {stop} {plus} {text!r}: {p.returncode}\n{p.stdout}{p.stderr}"


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--kirimasim", required=True)
    ap.add_argument("--cc", required=True)
    ap.add_argument("--jobs", type=int, default=4)
    args = ap.parse_args()
    exe = str(Path(args.kirimasim).resolve())
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        plugin = root / "interactive.so"
        shared = ["-bundle", "-undefined", "dynamic_lookup"] if sys.platform == "darwin" else ["-shared", "-fPIC"]
        subprocess.run([args.cc, *shared, "-Wall", "-Werror", f"-I{ROOT / 'src/kernel/include'}",
                        str(ROOT / "tests/probes/vpi/interactive.c"), "-o", str(plugin)], check=True)
        (root / "heard.sv").write_text('module top; initial begin #1 $display("s"); $stop(0); '
                                       '#1 $display("t"); $ask_stop; $display("u"); end endmodule\n')
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            work = [pool.submit(place_case, exe, root, *case) for case in matrix()]
            work += [pool.submit(check, exe, root) for check in
                     (output_comes_first, shared_input, prompt, wall_time, refused)]
            work += [pool.submit(application, exe, root, plugin, case, "suspend") for case in HEARD]
            work += [pool.submit(application, exe, root, plugin, HEARD[0], stop)
                     for stop in ("finish", "ignore")]
            failures = [wrong for w in work if (wrong := w.result())]
    print(f"suspend: {len(work)} runs, {len(failures)} failures")
    print("\n".join(failures[:20]))
    return bool(failures)


if __name__ == "__main__":
    raise SystemExit(main())
