# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""How the tests of this directory build their testbench with Verilator.

With Clang on Linux a library of a build with sanitizers leaves the runtimes
to the program that loads it. Without the runtime of ASan that program does
not start; without the one of UBSan it runs until the library has an error to
report, and then ends with an undefined symbol in place of the report. So the
host links the runtimes of the build, with the build's compiler, since the
runtimes of two compilers do not mix. Verilator's own code is not compiled
with the sanitizers: it is not what these tests check.
"""

import shlex

FLAGS = ["--binary", "--timing", "--build-jobs", "1", "-Wno-lint", "-Wno-style",
         "--top-module", "tb"]


def add_arguments(parser):
    parser.add_argument("--cxx", help="the C++ compiler of the build, for Verilator's host in a"
                                      " build with sanitizers")
    parser.add_argument("--flags", default="", help="the C++ flags of the build")


def options(args):
    """The options of Verilator for H: in a build without sanitizers only FLAGS."""
    sanitizers = [f for f in shlex.split(args.flags)
                  if f.startswith(("-fsanitize", "-fno-sanitize"))]
    if not sanitizers:
        return FLAGS
    if not args.cxx:
        raise SystemExit("--flags with sanitizers needs --cxx")
    # Verilator was configured for a compiler of its own, so the standard that
    # --timing needs (coroutines) is given here.
    return [*FLAGS, "-MAKEFLAGS", f"CXX={args.cxx}", "-MAKEFLAGS", f"LINK={args.cxx}",
            "-CFLAGS", "-std=gnu++20", "-LDFLAGS", " ".join(sanitizers)]
