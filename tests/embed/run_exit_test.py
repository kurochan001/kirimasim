#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The exit test of embedding M1 (proposal 4, step 3).

Makes libraries from counter.sv and mix.sv with `kirimasim lib-create`,
builds exit_host.c, which loads both with dlopen and RTLD_LOCAL, and
compares the host's lines with a direct run of tb.sv on the same designs.
The host also runs two instances on two threads at once; under the build's
ThreadSanitizer or AddressSanitizer, so does the whole host.
"""

import argparse
from pathlib import Path
import platform
import shlex
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
SHARED = ".dylib" if platform.system() == "Darwin" else ".so"


def run(command, cwd, what):
    done = subprocess.run(command, cwd=cwd, capture_output=True, text=True, timeout=600)
    if done.returncode != 0:
        print(f"{what} failed with exit {done.returncode}:\n{done.stdout}{done.stderr}",
              file=sys.stderr)
        sys.exit(1)
    return done


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--cc", required=True)
    parser.add_argument("--include", required=True, help="the directory of svdpi.h")
    parser.add_argument("--flags", default="", help="the C++ flags of the build")
    args = parser.parse_args()
    sanitizers = [f for f in shlex.split(args.flags)
                  if f.startswith(("-fsanitize", "-fno-sanitize"))]
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        for design in ("counter", "mix"):
            run([args.kirimasim, "lib-create", f"--top={design}", f"--out-dir={work / design}",
                 str(HERE / f"{design}.sv")], work, f"lib-create {design}")
        run([args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", *sanitizers,
             f"-I{args.include}", f"-I{work / 'counter'}", f"-I{work / 'mix'}",
             str(HERE / "exit_host.c"), "-o", str(work / "host"),
             *([] if platform.system() == "Darwin" else ["-ldl", "-lpthread"])],
            work, "the host's build")
        host = run([str(work / "host"), str(work / "counter" / f"libcounter{SHARED}"),
                    str(work / "mix" / f"libmix{SHARED}")], work, "the host")
        direct = run([args.kirimasim, str(HERE / "tb.sv"), str(HERE / "counter.sv"),
                      str(HERE / "mix.sv")], work, "the direct run")
    expected = [line for line in direct.stdout.splitlines() if line.startswith("k=")]
    lines = host.stdout.splitlines()
    failures = []
    if len(expected) != 40:
        failures.append(f"the direct run printed {len(expected)} lines, not 40")
    if lines[:-2] != expected:
        for k, (got, want) in enumerate(zip(lines, expected)):
            if got != want:
                failures.append(f"first difference at line {k}:\n  host   {got}\n  direct {want}")
                break
        else:
            failures.append(f"the host printed {len(lines) - 2} lines, the direct run "
                            f"{len(expected)}")
    if lines[-2:] != ["ended 4", "threads same"]:
        failures.append(f"the host ended with {lines[-2:]}")
    if host.stderr:
        failures.append(f"the host wrote on stderr:\n{host.stderr}")
    for failure in failures:
        print(failure, file=sys.stderr)
    if failures:
        return 1
    print("the libraries ran as the direct run did")
    return 0


if __name__ == "__main__":
    sys.exit(main())
