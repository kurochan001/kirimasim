#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The names of a library (LIB_EXPORT_SPEC.md 4, rule 8; SIR_SPEC.md 5.14).

A generated design prints its names in every place (a module's initial and
always, a task, a function, a named block, a fork branch, a generate block,
a method of a class declared in the module, a child instance) by every way
(%m in $display, in $sformatf and in a format given at run time, a severity
task, $stacktrace, a unique case violation, $urandom, whose seed is the
instance's name, and a run-time error of the VM that ends the model). A C
host creates one library, made with --tier=vm and with --tier=native, with
each root (a path of two levels, of four through generate blocks, and one
whose instance has an escaped name holding a %), and drives it as a
testbench does. Its lines must be those of a direct run of that testbench,
which has the design at that path. The order of lines is not compared: the
names are.
"""

import argparse
import platform
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path

SHARED = ".dylib" if platform.system() == "Darwin" else ".so"


def ways(tag):
    """Every way of printing a name, as statements, tagged."""
    return [
        f'$display("{tag} A %m");',
        f's = $sformatf("{tag} B %m"); $display("%s", s);',
        f'f = "{tag} C %m"; s = $sformatf(f); $display("%s", s);',
        f'$info("{tag} D");',
        "$stacktrace;",
        f'unique case (step) 4\'hf: $display("{tag} never"); endcase',
    ]


def body(tag):
    return ["begin", "string f, s;", *ways(tag), "end"]


DESIGN = [
    "`timescale 1ns / 1ns",
    "module names_leaf;",
    '  initial $display("leaf %m %0d", $urandom);',
    "endmodule",
    "module names_dut(input logic [3:0] step, output logic [3:0] seen);",
    "  names_leaf leaf();",
    "  class probe;",
    "    int x;",
    "    function void show(logic [3:0] step);",
    *("      " + line for line in body("method")),
    "    endfunction",
    "  endclass",
    "  task automatic work(logic [3:0] step);",
    *("    " + line for line in body("task")),
    "  endtask",
    "  function automatic void calc(logic [3:0] step);",
    *("    " + line for line in body("function")),
    "  endfunction",
    "  if (1) begin : gen",
    "    initial",
    *("      " + line for line in body("generate")),
    "  end",
    "  initial begin",
    '    $display("dut %0d", $urandom);',
    *("    " + line for line in body("initial")),
    "    work(step);",
    "    calc(step);",
    "    begin : named",
    *("      " + line for line in body("named")),
    "    end",
    "    fork",
    "      begin : branch",
    *("        " + line for line in body("fork")),
    "      end",
    "    join",
    "  end",
    "  probe p = new;",
    "  probe none;",
    "  always @(step) begin",
    "    seen = step;",
    "    if (step == 1) begin",
    *("      " + line for line in body("always")),
    "      p.show(step);",
    "    end",
    "    if (step == 2) none.x = 1;  // a run-time error that ends the model",
    "  end",
    "endmodule",
    "",
]

# Each root and the testbench that has the design there.
ROOTS = {
    "tb.u": ["names_dut u(.step(step), .seen(seen));"],
    "tb.a.b.u": ["if (1) begin : a", "  if (1) begin : b",
                 "    names_dut u(.step(step), .seen(seen));", "  end", "end"],
    "tb.\\u%d ": ["names_dut \\u%d  (.step(step), .seen(seen));"],
}


def testbench(lines):
    return "\n".join(["`timescale 1ns / 1ns", "module tb;", "  logic [3:0] step;",
                      "  wire [3:0] seen;", *("  " + line for line in lines),
                      "  initial begin step = 1; #10 step = 2; end", "endmodule", ""])


HOST = r"""
#define _POSIX_C_SOURCE 200809L
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include "names_dut.h"

typedef void* (*create_fn)(const char*);
typedef int (*eval_fn)(void*, long long, const svLogicVecVal*, svLogicVecVal*, svBitVecVal*,
                       svBitVecVal*);
typedef void (*end_fn)(void*);

static void* entry(void* h, const char* name) {
    void* found = dlsym(h, name);
    if (!found) fprintf(stderr, "no %s\n", name);
    return found;
}

/* usage: host <library> <root> */
int main(int argc, char** argv) {
    if (argc != 3) return 2;
    void* h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!h) return 1;
    create_fn create;
    eval_fn eval;
    end_fn finish, destroy;
    void* c = entry(h, "km_names_dut_create");
    void* e = entry(h, "km_names_dut_eval");
    void* f = entry(h, "km_names_dut_finish");
    void* d = entry(h, "km_names_dut_destroy");
    if (!c || !e || !f || !d) return 1;
    memcpy(&create, &c, sizeof c);
    memcpy(&eval, &e, sizeof e);
    memcpy(&finish, &f, sizeof f);
    memcpy(&destroy, &d, sizeof d);
    void* m = create(argv[2]);
    if (!m) return 1;
    svLogicVecVal seen = {0, 0};
    svBitVecVal now = 0, after = 0;
    const svLogicVecVal one = {1, 0}, two = {2, 0};
    int state = eval(m, 0, &one, &seen, &now, &after);
    if (state == KM_RUNNING) state = eval(m, 10, &two, &seen, &now, &after);
    finish(m);
    destroy(m);
    fflush(stdout);
    fprintf(stderr, "state %d\n", state);
    return 0;
}
"""


def lines(text):
    """The lines that name the design's things: not kirimasim's own."""
    return sorted(line for line in text.splitlines() if not line.startswith("kirimasim: "))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--cc", required=True)
    parser.add_argument("--host-link", default="", help="extra link flags for the C host")
    parser.add_argument("--include", required=True, help="the directory of svdpi.h")
    parser.add_argument("--flags", default="", help="the C++ flags of the build")
    args = parser.parse_args()
    sanitizers = [f for f in shlex.split(args.flags)
                  if f.startswith(("-fsanitize", "-fno-sanitize"))]
    failures = []

    def run(command, cwd, what, codes=(0,)):
        done = subprocess.run([str(c) for c in command], cwd=cwd, capture_output=True,
                              text=True, timeout=600)
        if done.returncode not in codes:
            sys.exit(f"{what} failed with exit {done.returncode}:\n{done.stdout}{done.stderr}")
        return done

    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        (work / "names_dut.sv").write_text("\n".join(DESIGN))
        (work / "host.c").write_text(HOST)
        direct = {}
        for root, instance in ROOTS.items():
            (work / "tb.sv").write_text(testbench(instance))
            # The run-time error ends the run with exit 2.
            done = run([args.kirimasim, "tb.sv", "names_dut.sv"], work, f"the run at {root}",
                       codes=(2,))
            direct[root] = (lines(done.stdout), lines(done.stderr))
            for name in ("A", "B", "C"):
                if f"named {name} {root}.named" not in done.stdout:
                    failures.append(f"the direct run at {root} printed no {name}:\n"
                                    f"{done.stdout}")
        for tier in ("vm", "native"):
            out = work / tier
            run([args.kirimasim, "lib-create", f"--tier={tier}", "--top=names_dut",
                 f"--out-dir={out}", "names_dut.sv"], work, f"lib-create --tier={tier}")
            run([args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", *sanitizers,
                 f"-I{args.include}", f"-I{out}", "host.c", "-o", out / "host",
                 *shlex.split(args.host_link),
                 *([] if platform.system() == "Darwin" else ["-ldl"])], work,
                f"the host's build for --tier={tier}")
            for root in ROOTS:
                done = run([out / "host", out / f"libnames_dut{SHARED}", root], work,
                           f"the host, --tier={tier}, at {root}")
                errors = lines(done.stderr)
                if "state 3" not in errors:
                    failures.append(f"--tier={tier} at {root}: the model did not end with "
                                    f"its error: {errors}")
                errors = [line for line in errors if line != "state 3"]
                for stream, got, want in (("stdout", lines(done.stdout), direct[root][0]),
                                          ("stderr", errors, direct[root][1])):
                    if got != want:
                        extra = sorted(set(got) - set(want))
                        missing = sorted(set(want) - set(got))
                        failures.append(f"--tier={tier} at {root}, {stream}:\n"
                                        f"  only in the library: {extra}\n"
                                        f"  only in the direct run: {missing}")
    for failure in failures:
        print(failure, file=sys.stderr)
    if failures:
        return 1
    print(f"names: {len(ROOTS)} roots on two tiers as in direct runs")
    return 0


if __name__ == "__main__":
    sys.exit(main())
