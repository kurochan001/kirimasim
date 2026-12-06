#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Measures the libraries of `kirimasim lib-create` (embedding M1, step 4):
the size of the libraries, the time of lib-create, the time of
km_<name>_create, and the cost of a call against the number of calls at one
time, with --tier=vm and --tier=native.

The designs are tests/embed/counter.sv and tests/embed/mix.sv. A C host
(C11) loads a library with dlopen and times, with CLOCK_MONOTONIC:
- km_<name>_create and km_<name>_destroy in a row, --creates times;
- for the counter, --steps times of the host, each with --calls k calls:
  the first moves the clock, every one drives a new value of `step`, so that
  each call settles a change (the number of calls per time is the k of the
  record).
Every time is the median of --runs runs. The record holds the machine's
CPU, cores, memory, OS and load average, and no host name or user name
(PERFORMANCE.md 5.3).

  tools/embed_measure.py --kirimasim build/release/src/driver/kirimasim \\
      --cc cc --include src/kernel/include --out embed-measure.json
"""

from __future__ import annotations

import argparse
import json
import platform
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bench import machine, text_of  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
SHARED = ".dylib" if platform.system() == "Darwin" else ".so"
DESIGNS = ("counter", "mix")
CALLS = (1, 2, 4)

CREATE_HOST = r"""
#define _POSIX_C_SOURCE 200809L
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    void* h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!h) return 1;
    char symbol[64];
    void* (*create)(const char*);
    void (*destroy)(void*);
    snprintf(symbol, sizeof symbol, "km_%s_create", argv[2]);
    void* c = dlsym(h, symbol);
    snprintf(symbol, sizeof symbol, "km_%s_destroy", argv[2]);
    void* d = dlsym(h, symbol);
    if (!c || !d) return 1;
    memcpy(&create, &c, sizeof c);
    memcpy(&destroy, &d, sizeof d);
    const int count = atoi(argv[3]);
    const double start = now();
    for (int i = 0; i < count; ++i) {
        void* m = create("tb.u");
        if (!m) return 1;
        destroy(m);
    }
    printf("%.9f\n", (now() - start) / count);
    return 0;
}
"""

CALL_HOST = r"""
#define _POSIX_C_SOURCE 200809L
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "counter.h"

typedef int (*eval_fn)(void*, long long, svLogic, svLogic, const svLogicVecVal*, svLogicVecVal*,
                       svLogic*, svBitVecVal*, svBitVecVal*);

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    void* h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!h) return 1;
    void* (*create)(const char*);
    eval_fn eval;
    void* c = dlsym(h, "km_counter_create");
    void* e = dlsym(h, "km_counter_eval");
    if (!c || !e) return 1;
    memcpy(&create, &c, sizeof c);
    memcpy(&eval, &e, sizeof e);
    const long steps = atol(argv[2]);
    const int calls = atoi(argv[3]);
    void* m = create("tb.u");
    if (!m) return 1;
    svLogicVecVal count = {0, 0};
    svLogic odd = 0;
    uint32_t x = 1, sum = 0;
    const double start = now();
    for (long k = 0; k < steps; ++k) {
        for (int j = 0; j < calls; ++j) {
            x = x * 1103515245u + 12345u;
            svLogicVecVal step = {x >> 24, 0};
            svBitVecVal changed = 0, after = 0;
            if (eval(m, 10LL * k, (svLogic)(k % 2), (svLogic)(k < 2), &step, &count, &odd,
                     &changed, &after) != KM_RUNNING)
                return 1;
        }
        sum += count.aval;
    }
    const double seconds = now() - start;
    printf("%.12f %u\n", seconds / ((double)steps * calls), sum);
    return 0;
}
"""


def run(cmd: list[str], cwd: Path) -> subprocess.CompletedProcess:
    done = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=1800)
    if done.returncode != 0:
        sys.exit(f"{' '.join(cmd[:3])} failed with exit {done.returncode}:\n"
                 f"{done.stdout}{done.stderr}")
    return done


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--cc", default="cc")
    parser.add_argument("--include", required=True, help="the directory of svdpi.h")
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--creates", type=int, default=200)
    parser.add_argument("--steps", type=int, default=200000)
    parser.add_argument("--out", required=True, help="the JSON record to write")
    args = parser.parse_args()
    # The steps run in a temporary directory: paths are made absolute.
    args.kirimasim = str(Path(args.kirimasim).resolve()) if "/" in args.kirimasim \
        else args.kirimasim
    args.include = str(Path(args.include).resolve())
    system = [] if platform.system() == "Darwin" else ["-ldl"]
    record = {"machine": machine(), "cc": text_of([args.cc, "--version"]),
              "kirimasim": text_of([args.kirimasim, "--version"]),
              "runs": args.runs, "creates": args.creates, "steps": args.steps,
              "libraries": [], "calls": []}
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        (work / "create.c").write_text(CREATE_HOST)
        (work / "call.c").write_text(CALL_HOST)
        run([args.cc, "-std=c11", "-O2", "create.c", "-o", "create", *system], work)
        for tier in ("vm", "native"):
            for design in DESIGNS:
                out = work / tier / design
                times = []
                for _ in range(args.runs):
                    start = time.monotonic()
                    run([args.kirimasim, "lib-create", f"--tier={tier}", f"--top={design}",
                         f"--out-dir={out}", str(ROOT / "tests/embed" / f"{design}.sv")], work)
                    times.append(time.monotonic() - start)
                shared = out / f"lib{design}{SHARED}"
                creates = [float(run([str(work / "create"), str(shared), design,
                                      str(args.creates)], work).stdout)
                           for _ in range(args.runs)]
                record["libraries"].append({
                    "design": design, "tier": tier,
                    "shared_bytes": shared.stat().st_size,
                    "static_bytes": (out / f"lib{design}.a").stat().st_size,
                    "lib_create_seconds": statistics.median(times),
                    "create_seconds": statistics.median(creates)})
            run([args.cc, "-std=c11", "-O2", f"-I{args.include}", f"-I{work / tier / 'counter'}",
                 "call.c", "-o", f"call_{tier}", *system], work)
            for calls in CALLS:
                samples = [run([str(work / f"call_{tier}"),
                                str(work / tier / "counter" / f"libcounter{SHARED}"),
                                str(args.steps), str(calls)], work).stdout.split()
                           for _ in range(args.runs)]
                if len({s[1] for s in samples}) != 1:
                    sys.exit(f"--tier={tier}, {calls} calls: the runs disagree")
                record["calls"].append({
                    "tier": tier, "calls_per_time": calls,
                    "seconds_per_call": statistics.median(float(s[0]) for s in samples),
                    "check": samples[0][1]})
    record["machine"]["load_average_after"] = machine()["load_average"]
    Path(args.out).write_text(json.dumps(record, indent=2) + "\n")
    for lib in record["libraries"]:
        print(f"{lib['design']:8} --tier={lib['tier']:6} shared {lib['shared_bytes']:>9} B  "
              f"static {lib['static_bytes']:>9} B  lib-create {lib['lib_create_seconds']:.2f} s  "
              f"create {lib['create_seconds'] * 1e6:.0f} us")
    for c in record["calls"]:
        print(f"counter  --tier={c['tier']:6} {c['calls_per_time']} calls per time: "
              f"{c['seconds_per_call'] * 1e9:.0f} ns per call")
    return 0


if __name__ == "__main__":
    sys.exit(main())
