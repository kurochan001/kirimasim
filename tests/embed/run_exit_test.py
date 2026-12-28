#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The exit test of embedding M1 (proposal 4, step 3).

Makes libraries from counter.sv and mix.sv with `kirimasim lib-create`,
once with --tier=vm and once with --tier=native, builds exit_host.c, which
loads both with dlopen and RTLD_LOCAL, and compares the host's lines with a
direct run of tb.sv on the same designs. The host also runs two instances on
two threads at once; under the build's ThreadSanitizer or AddressSanitizer,
so does the whole host.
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
    parser.add_argument("--host-link", default="", help="extra link flags for the C host")
    parser.add_argument("--include", required=True, help="the directory of svdpi.h")
    parser.add_argument("--flags", default="", help="the C++ flags of the build")
    args = parser.parse_args()
    sanitizers = [f for f in shlex.split(args.flags)
                  if f.startswith(("-fsanitize", "-fno-sanitize"))]
    failures = []
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        direct = run([args.kirimasim, str(HERE / "tb.sv"), str(HERE / "counter.sv"),
                      str(HERE / "mix.sv")], work, "the direct run")
        expected = [line for line in direct.stdout.splitlines() if line.startswith("k=")]
        if len(expected) != 40:
            failures.append(f"the direct run printed {len(expected)} lines, not 40")
        for tier in ("vm", "native"):
            libs = work / tier
            for design in ("counter", "mix"):
                run([args.kirimasim, "lib-create", f"--tier={tier}", f"--top={design}",
                     f"--out-dir={libs / design}", str(HERE / f"{design}.sv")], work,
                    f"lib-create --tier={tier} {design}")
            run([args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", *sanitizers,
                 f"-I{args.include}", f"-I{libs / 'counter'}", f"-I{libs / 'mix'}",
                 str(HERE / "exit_host.c"), "-o", str(libs / "host"),
                 *shlex.split(args.host_link),
                 *([] if platform.system() == "Darwin" else ["-ldl", "-lpthread"])],
                work, f"the host's build for --tier={tier}")
            host = run([str(libs / "host"), str(libs / "counter" / f"libcounter{SHARED}"),
                        str(libs / "mix" / f"libmix{SHARED}")], work, f"the host, --tier={tier}")
            lines = host.stdout.splitlines()
            if lines[:-2] != expected:
                for k, (got, want) in enumerate(zip(lines, expected)):
                    if got != want:
                        failures.append(f"--tier={tier}: first difference at line {k}:\n"
                                        f"  host   {got}\n  direct {want}")
                        break
                else:
                    failures.append(f"--tier={tier}: the host printed {len(lines) - 2} lines, "
                                    f"the direct run {len(expected)}")
            if lines[-2:] != ["ended 4", "threads same"]:
                failures.append(f"--tier={tier}: the host ended with {lines[-2:]}")
            if host.stderr:
                failures.append(f"--tier={tier}: the host wrote on stderr:\n{host.stderr}")
    for failure in failures:
        print(failure, file=sys.stderr)
    if failures:
        return 1
    print("the libraries of both tiers ran as the direct run did")
    return 0


if __name__ == "__main__":
    sys.exit(main())
