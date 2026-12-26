#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""cbValueChange on named events (IEEE 1800-2023 38.36.1, 15.5): it is called at
each trigger of the event that the variable holds at that time, without a value.

The matrix is where the variable is, how the callback is placed (on an argument
of a call, by name, or on the whole array), and how the event is triggered. Both
tiers run it, from the source and from the saved SIR."""
import argparse
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from run_vpi_tests import ROOT, build_plugin

# Where the variable is: how the source names it, how VPI does, and of an element the
# array around it, with the index that the callback on the whole array gives.
PLACES = {
    "module": ("ev", "top.ev"),
    "generate": ("g.ev", "top.g.ev"),
    "interface": ("u.ev", "top.u.ev"),
    "package": ("pack::ev", "pack::ev"),
    "submodule": ("s.ev", "top.s.ev"),
    "element": ("arr[2]", "top.arr[2]", "arr", 2),
    "row": ("two[1][0]", "top.two[1][0]", "two", 0),
    "property": ("h.ev", "top.h>ev"),
    "property_element": ("h.list[1]", "top.h>list[1]"),
    "property_array": ("h.list[1]", "top.h>list"),
    "static_property": ("holder::shared", "pack::holder::shared"),
}
DESIGN = """`timescale 1ns/1ns
package pack;
  event ev;
  class holder;
    event ev, list[2];
    static event shared;
  endclass
endpackage
interface bus;
  event ev;
endinterface
module sub;
  event ev;
endmodule
module top;
  import pack::holder;
  event ev, kept, never, arr[3:1], two[1:0][2];
  if (1) begin : g
    event ev;
  end
  bus u();
  sub s();
  holder h = new;
  task automatic through(event e);
    -> e;
  endtask
  initial begin
    #1 kept = @;
    $watch($);
    #1 -> @;
    #1 ->> @;
    ->> #2 @;
    #3 through(@);
    #1 -> kept;
    #1 -> never;
    #1 @ = never;
    -> kept;
    -> @;
    #1 -> never;
    #1 @ = null;
    -> @;
    #1 @ = kept;
    -> @;
    -> @;
    #1 $unwatch;
    -> @;
  end
endmodule
"""
TIMES = (2, 3, 5, 6, 7, 9, 10, 12, 12)
# One that triggers another event from its call, and the order of the callbacks and of the
# processes that wait.
ORDER = """`timescale 1ns/1ns
module top;
  event ev, other;
  always @(ev) $display("%0t woken", $time);
  always @(other) $display("%0t other", $time);
  initial begin
    #1 $again(ev, other);
    $watch(other, ev);
    #1 -> ev;
    #1 $unwatch;
    -> ev;
    #1 $unwatch;
    -> other;
  end
endmodule
"""
ORDER_LINES = [
    "2 again no value",
    "2 after the trigger",
    "2 argument 1 no value",
    "2 argument 0 no value",
    "2 woken",
    "2 other",
    "3 argument 1 no value",
    "3 woken",
    "4 other",
]


def cases():
    for place, (source, path, *whole) in PLACES.items():
        ways = {"name": (f'"{path}"', path + " index 1" * path.endswith(">list"))}
        if ">" not in path and not whole and place != "static_property":
            ways["argument"] = (source, "argument 0")
        if whole:
            ways["array"] = (whole[0], f"argument 0 index {whole[1]}")
        for way, (argument, label) in ways.items():
            text = DESIGN.replace("$watch($)", f"$watch({argument})").replace("@", source)
            yield f"{place}_{way}", text, [f"{time} {label} no value" for time in TIMES]
    yield "order", ORDER, ORDER_LINES


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    with tempfile.TemporaryDirectory(prefix="vpi events ") as tmp:
        root = Path(tmp)
        plugin = root / "events.vpi"
        build_plugin(args.cc, ROOT / "tests/probes/vpi/event_callback.c", plugin)

        def run(*options):
            ran = subprocess.run([exe, "--vpi=" + str(plugin), *map(str, options)],
                                 cwd=root, capture_output=True, text=True, timeout=120)
            return ran.returncode, ran.stdout.splitlines(), ran.stderr

        def check(case):
            name, text, wanted = case
            source = root / f"{name}.sv"
            source.write_text(text)
            code, dump, error = run("--dump-sir=1", source)
            encoded = [line for line in dump if line.startswith("sir 1 ")]
            if code != 0 or len(encoded) != 1:
                return [(name, "dump", code, error[-300:])]
            saved = root / f"{name}.sir"
            saved.write_text(encoded[0] + "\n")
            failed = []
            for tier in ("vm", "native"):
                for model in (source, f"--load-sir={saved}"):
                    code, got, error = run(f"--tier={tier}", model)
                    if code != 0 or got != wanted:
                        failed.append((name, tier, code, got, wanted, error[-300:]))
            return failed

        items = list(cases())
        with ThreadPoolExecutor(args.jobs) as pool:
            failed = [row for rows in pool.map(check, items) for row in rows]
    for row in failed:
        print(row)
    print(f"vpi event callbacks: {len(items)} designs, {len(failed)} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
